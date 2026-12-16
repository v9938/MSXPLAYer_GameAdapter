// Comparison diagnostic for mga_stall_repro.cpp, not a root-cause proof.
// Synchronous reads belong exclusively to Receiver; writes belong to main.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <setupapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

namespace {
constexpr int kRegions = 8;
constexpr unsigned kRegionSize = 0x800;
constexpr DWORD kWriteTimeoutMs = 5000;
constexpr DWORD kReadTimeoutMs = 20;
constexpr auto kResponseTimeout = 3s;

double secondsSince(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }
double msSince(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

constexpr GUID kComPortInterface = {0x86E0D1E0, 0x8089, 0x11D0, {0x9C, 0xE4, 0x08, 0x00, 0x3E, 0x30, 0x1F, 0x73}};

bool isMgaPort(const std::string& port)
{
    std::wstring want(port.begin(), port.end());
    std::transform(want.begin(), want.end(), want.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towupper(c)); });
    bool found = false;
    HDEVINFO set = SetupDiGetClassDevsW(&kComPortInterface, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return false;
    SP_DEVINFO_DATA info{};
    info.cbSize = sizeof(info);
    for (DWORD i = 0; !found && SetupDiEnumDeviceInfo(set, i, &info); ++i) {
        DWORD size = 0;
        SetupDiGetDeviceRegistryPropertyW(set, &info, SPDRP_HARDWAREID, nullptr, nullptr, 0, &size);
        if (size == 0) continue;
        std::wstring ids(size / sizeof(wchar_t) + 2, L'\0');
        if (!SetupDiGetDeviceRegistryPropertyW(set, &info, SPDRP_HARDWAREID, nullptr,
                                               reinterpret_cast<BYTE*>(ids.data()), size, nullptr))
            continue;
        bool mga = false;
        for (const wchar_t* p = ids.c_str(); *p != L'\0'; p += wcslen(p) + 1) {
            std::wstring id(p);
            std::transform(id.begin(), id.end(), id.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towupper(c)); });
            if (id.find(L"VID_0B49&PID_26D2") != std::wstring::npos) mga = true;
        }
        if (!mga) continue;
        HKEY key = SetupDiOpenDevRegKey(set, &info, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
        if (key == INVALID_HANDLE_VALUE) continue;
        wchar_t name[64] = {};
        DWORD nameSize = sizeof(name) - sizeof(wchar_t);
        DWORD type = 0;
        if (RegQueryValueExW(key, L"PortName", nullptr, &type, reinterpret_cast<BYTE*>(name), &nameSize) == ERROR_SUCCESS &&
            type == REG_SZ) {
            std::wstring n(name);
            std::transform(n.begin(), n.end(), n.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towupper(c)); });
            found = (n == want);
        }
        RegCloseKey(key);
    }
    SetupDiDestroyDeviceInfoList(set);
    return found;
}

class Receiver;
class Port {
public:
    ~Port() { if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_); }

    bool open(const std::string& name)
    {
        const std::string path = "\\\\.\\" + name;
        h_ = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h_ == INVALID_HANDLE_VALUE) return false;
        DCB dcb{};
        dcb.DCBlength = sizeof(dcb);
        if (!GetCommState(h_, &dcb)) return false;
        dcb.BaudRate = CBR_115200;
        dcb.ByteSize = 8;
        dcb.Parity = NOPARITY;
        dcb.StopBits = ONESTOPBIT;
        dcb.fBinary = TRUE;
        dcb.fParity = FALSE;
        dcb.fOutxCtsFlow = FALSE;
        dcb.fOutxDsrFlow = FALSE;
        dcb.fDtrControl = DTR_CONTROL_ENABLE;
        dcb.fRtsControl = RTS_CONTROL_ENABLE;
        dcb.fDsrSensitivity = FALSE;
        dcb.fOutX = FALSE;
        dcb.fInX = FALSE;
        dcb.fErrorChar = FALSE;
        dcb.fNull = FALSE;
        dcb.fAbortOnError = FALSE;
        if (!SetCommState(h_, &dcb)) return false;
        if (!PurgeComm(h_, PURGE_RXCLEAR | PURGE_TXCLEAR)) return false;
        COMMTIMEOUTS t{};
        t.ReadIntervalTimeout = MAXDWORD;
        t.ReadTotalTimeoutMultiplier = MAXDWORD;
        t.ReadTotalTimeoutConstant = kReadTimeoutMs;
        t.WriteTotalTimeoutMultiplier = 0;
        t.WriteTotalTimeoutConstant = kWriteTimeoutMs;
        return SetCommTimeouts(h_, &t) != FALSE;
    }

    bool write(const void* data, DWORD len, DWORD& n, DWORD& err)
    {
        n = 0;
        err = 0;
        if (!WriteFile(h_, data, len, &n, nullptr)) {
            err = GetLastError();
            return false;
        }
        if (n != len) {
            err = ERROR_TIMEOUT;
            return false;
        }
        return true;
    }

private:
    friend class Receiver;
    HANDLE h_ = INVALID_HANDLE_VALUE;
};

bool isTerminator(const std::string& l)
{
    return l == "OK" || l == "FAIL" || l == "Bad Parameter" || l == "Unknow Error" || l.rfind("Unknown command:", 0) == 0 ||
           l.rfind("Buffer full!", 0) == 0;
}

class Receiver {
public:
    struct Stats {
        std::size_t calls = 0, bytes = 0, empty = 0, errors = 0, ok = 0, fail = 0;
        double readMs = 0, maxReadMs = 0;
        Clock::time_point lastByte{};
        DWORD error = 0;
    };
    struct Batch {
        std::string raw;
        std::deque<std::string> lines;
        Stats stats;
    };

    explicit Receiver(Port& port) : thread_([this, &port] { run(port); }) {}
    ~Receiver() { stop(); }

    void stop()
    {
        stopping_ = true;
        if (thread_.joinable()) {
            CancelSynchronousIo(thread_.native_handle());
            thread_.join();
        }
    }

    Batch take(std::chrono::milliseconds wait, bool untilTerminator = false)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        cv_.wait_for(lock, wait, [this] { return !raw_.empty() || !lines_.empty() || stats_.error != 0; });
        Batch b;
        b.raw.swap(raw_);
        while (!lines_.empty()) {
            b.lines.push_back(std::move(lines_.front()));
            lines_.pop_front();
            if (untilTerminator && isTerminator(b.lines.back())) break;
        }
        b.stats = stats_;
        return b;
    }

private:
    void run(Port& port)
    {
        std::string rx;
        while (!stopping_) {
            char buf[1024];
            DWORD n = 0;
            const auto t = Clock::now();
            const BOOL success = ReadFile(port.h_, buf, sizeof(buf), &n, nullptr);
            const DWORD err = success ? 0 : GetLastError();
            const auto received = Clock::now();
            const double elapsed = std::chrono::duration<double, std::milli>(received - t).count();
            {
                std::lock_guard<std::mutex> lock(mutex_);
                ++stats_.calls;
                stats_.readMs += elapsed;
                stats_.maxReadMs = std::max(stats_.maxReadMs, elapsed);
                stats_.bytes += n;
                if (success && n == 0) ++stats_.empty;
                if (err && !stopping_) { ++stats_.errors; stats_.error = err; }
                if (n) {
                    stats_.lastByte = received;
                    raw_.append(buf, n);
                    rx.append(buf, n);
                    std::size_t lf;
                    while ((lf = rx.find('\n')) != std::string::npos) {
                        std::string l = rx.substr(0, lf);
                        rx.erase(0, lf + 1);
                        if (!l.empty() && l.back() == '\r') l.pop_back();
                        if (l == "OK") ++stats_.ok;
                        if (l == "FAIL") ++stats_.fail;
                        lines_.push_back(std::move(l));
                    }
                }
            }
            cv_.notify_one();
            if (!success) break;
        }
    }

    std::atomic<bool> stopping_{false};
    std::mutex mutex_;
    std::condition_variable cv_;
    std::string raw_;
    std::deque<std::string> lines_;
    Stats stats_;
    std::thread thread_;
};

bool ask(Port& port, Receiver& receiver, const char* cmd, std::chrono::milliseconds timeout)
{
    const std::string s = std::string(cmd) + "\r\n";
    DWORD err = 0, written = 0;
    const auto t = Clock::now();
    if (!port.write(s.data(), static_cast<DWORD>(s.size()), written, err)) {
        std::printf("  %s: write failed after %.0f ms (error %lu, written %lu/%zu)\n", cmd, msSince(t), err, written, s.size());
        return false;
    }
    const auto deadline = Clock::now() + timeout;
    std::string joined;
    bool answered = false;
    while (!answered && Clock::now() < deadline) {
        const auto b = receiver.take(20ms, true);
        for (const auto& l : b.lines) {
            joined += (joined.empty() ? "" : " / ") + l;
            answered = isTerminator(l);
        }
        if (b.stats.error) break;
    }
    std::printf("  %s -> %s%s\n", cmd, joined.empty() ? "(nothing)" : joined.c_str(), answered ? "" : "   [no answer]");
    return answered;
}

uint32_t g_rng = 1;
uint32_t nextRandom()
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return g_rng;
}
} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::printf("usage: mga_stall_repro_reader <COMx> [inflight 1-8 (default 8)] [seconds (default 60)]\n");
        return 2;
    }
    const std::string name = argv[1];
    const int inflight = argc > 2 ? std::atoi(argv[2]) : 8;
    const double seconds = argc > 3 ? std::atof(argv[3]) : 60.0;
    if (inflight < 1 || inflight > kRegions || seconds <= 0 || argc > 4) {
        std::printf("inflight must be 1-8 and seconds > 0; no post-test probe options\n");
        return 2;
    }
    if (!isMgaPort(name)) {
        std::printf("%s is not an MGA (USB VID:PID 0B49:26D2); nothing sent\n", name.c_str());
        return 2;
    }
    Port port;
    if (!port.open(name)) {
        std::printf("cannot open/configure %s (error %lu)\n", name.c_str(), GetLastError());
        return 2;
    }
    Receiver receiver(port);
    const auto settle = Clock::now() + 500ms;
    while (Clock::now() < settle) (void)receiver.take(20ms);
    std::printf("[1] check that the MGA answers (fixed read timeout %lu ms, write timeout %lu ms)\n",
                kReadTimeoutMs, kWriteTimeoutMs);
    if (!ask(port, receiver, "HVER", 2000ms)) {
        std::printf("the MGA does not answer before the test; nothing else sent; hold 10 s, no probes/reopen\n");
        std::fflush(stdout);
        std::this_thread::sleep_for(10s);
        return 3;
    }

    std::printf("[2] stream NOP scripts with BRCV/BSCR: up to %d in flight, %.0f s, slot power off\n", inflight, seconds);
    struct Expect { bool bscr; int region; };
    std::deque<Expect> expect;
    bool busy[kRegions] = {};
    int outstanding = 0, maxInflight = 0;
    std::size_t packets = 0, bytes = 0, actualBytes = 0, requestedBytes = 0, acceptedOK = 0;
    DWORD lastWriteLength = 0, lastWritten = 0;
    double maxWriteMs = 0;
    std::string lastHeader, stall;
    double stallBegan = 0;
    const auto baseline = receiver.take(0ms).stats;
    auto stats = baseline;
    const auto t0 = Clock::now();
    auto lastProgress = t0;
    auto nextReport = t0 + 10s;

    while (stall.empty()) {
        const bool timeLeft = secondsSince(t0) < seconds;
        if (!timeLeft && outstanding == 0) break;
        if (Clock::now() >= nextReport) {
            std::printf("  %.0f s: %zu packets, %zu bytes, %zu accepted OK, max inflight %d\n",
                        secondsSince(t0), packets, bytes, acceptedOK, maxInflight);
            nextReport += 10s;
        }
        if (timeLeft && outstanding < inflight) {
            int r = 0;
            while (r < kRegions && busy[r]) ++r;
            if (r < kRegions) {
                const std::size_t words = 4 + nextRandom() % 509;
                std::vector<uint8_t> body(words * 4, 0x00);
                body[body.size() - 4] = 0xFF;
                char head[32], tail[32];
                std::snprintf(head, sizeof(head), "BRCV,%X,%X\r\n", static_cast<unsigned>(r) * kRegionSize,
                              static_cast<unsigned>(body.size()));
                std::snprintf(tail, sizeof(tail), "BSCR,%X,1\r\n", static_cast<unsigned>(r) * kRegionSize);
                std::vector<uint8_t> pkt(head, head + std::strlen(head));
                pkt.insert(pkt.end(), body.begin(), body.end());
                pkt.insert(pkt.end(), tail, tail + std::strlen(tail));
                lastHeader = std::string(head, std::strlen(head) - 2) + " + " + std::to_string(body.size()) + " bytes + " +
                             std::string(tail, std::strlen(tail) - 2);
                DWORD err = 0;
                lastWriteLength = static_cast<DWORD>(pkt.size());
                requestedBytes += pkt.size();
                const auto tw = Clock::now();
                const bool success = port.write(pkt.data(), lastWriteLength, lastWritten, err);
                maxWriteMs = std::max(maxWriteMs, msSince(tw));
                actualBytes += lastWritten;
                if (!success) {
                    stallBegan = std::chrono::duration<double>(tw - t0).count();
                    char msg[256];
                    std::snprintf(msg, sizeof(msg), "WriteFile failed after %.0f ms (error %lu, written %lu/%lu) while sending %s",
                                  msSince(tw), err, lastWritten, lastWriteLength, lastHeader.c_str());
                    stall = msg;
                    break;
                }
                busy[r] = true;
                expect.push_back({false, r});
                expect.push_back({true, r});
                ++outstanding;
                maxInflight = std::max(maxInflight, outstanding);
                ++packets;
                bytes += pkt.size();
                continue;
            }
        }
        const auto batch = receiver.take(1ms);
        stats = batch.stats;
        if (!batch.raw.empty()) lastProgress = std::max(lastProgress, stats.lastByte);
        for (const auto& l : batch.lines) {
            if (!isTerminator(l)) continue;
            if (l != "OK" || expect.empty()) {
                stallBegan = secondsSince(t0);
                stall = "unexpected response: " + l;
                break;
            }
            ++acceptedOK;
            const Expect e = expect.front();
            expect.pop_front();
            if (e.bscr) {
                busy[e.region] = false;
                --outstanding;
            }
        }
        if (stall.empty() && stats.error) {
            stallBegan = secondsSince(t0);
            stall = "reader ReadFile failed (error " + std::to_string(stats.error) + ")";
        }
        if (stall.empty() && batch.raw.empty() && !expect.empty() && Clock::now() - lastProgress > kResponseTimeout) {
            stallBegan = std::chrono::duration<double>(lastProgress - t0).count();
            stall = "no response for 3 s with " + std::to_string(expect.size()) + " responses outstanding (last sent: " +
                    lastHeader + ")";
        }
        if (expect.empty()) lastProgress = Clock::now();
    }

    stats = receiver.take(0ms).stats;
    const double elapsed = secondsSince(t0);
    if (stall.empty()) {
        receiver.stop();
        stats = receiver.take(0ms).stats;
        std::printf("RESULT: no stall in %.1f s (%zu packets, %zu bytes)\n", elapsed, packets, bytes);
    } else {
        std::printf("RESULT: STALL beginning at %.1f s, detected at %.1f s, after %zu packets (%zu bytes): %s\n",
                    stallBegan, elapsed, packets, bytes, stall.c_str());
    }
    std::printf("  writes: requested=%zu actual=%zu last=%lu/%lu bytes, max_write_ms=%.3f\n",
                requestedBytes, actualBytes, lastWritten, lastWriteLength, maxWriteMs);
    std::printf("  responses: received_OK=%zu received_FAIL=%zu accepted_OK=%zu pending=%zu max_inflight=%d\n",
                stats.ok - baseline.ok, stats.fail - baseline.fail, acceptedOK, expect.size(), maxInflight);
    std::printf("  reader: calls=%zu bytes=%zu empty=%zu errors=%zu read_ms=%.3f max_read_ms=%.3f last_byte_s=%.3f\n",
                stats.calls - baseline.calls, stats.bytes - baseline.bytes, stats.empty - baseline.empty,
                stats.errors - baseline.errors, stats.readMs - baseline.readMs, stats.maxReadMs,
                stats.lastByte >= t0 ? std::chrono::duration<double>(stats.lastByte - t0).count() : -1.0);
    std::printf("  Comparison only: success does not establish the cause of the original stall.\n");
    if (stall.empty()) return 0;
    std::printf("[3] hold same handle 10 s; reader remains active, no writes/probes/reopen\n");
    std::fflush(stdout);
    std::this_thread::sleep_for(10s);
    receiver.stop();
    const auto held = receiver.take(0ms).stats;
    std::printf("  hold: bytes=%zu OK=%zu FAIL=%zu; exiting\n", held.bytes - stats.bytes, held.ok - stats.ok, held.fail - stats.fail);
    return 1;
}
