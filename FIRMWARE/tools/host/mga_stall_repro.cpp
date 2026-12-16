// MSXPLAYer Game Cartridge Adapter (MGA) が USB の受信を止める現象の再現プログラム。
//
// スロットの電源は入れず (SPON を送らない)、カートリッジのバスに触らないスクリプト (NOP の並びと End) を
// BRCV と BSCR の束で流し続け、MGA が止まるまでの時間を測る。止まった後は、開き直さずに待って戻るか、
// 開き直した後に BRCV の本体の残りを待っているか (HVER に答えず、LF を送ると BRCV の OK が返るか) を見る。
// Windows の API だけを使う。手順と結果は同じディレクトリの README.md
//
// 組み方 (Visual Studio の開発者コマンドプロンプト):
//   cl /std:c++17 /EHsc /O2 /utf-8 mga_stall_repro.cpp setupapi.lib advapi32.lib
// 使い方:
//   mga_stall_repro <COMx> [inflight 1-8 (既定 8)] [seconds (既定 60)]

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <setupapi.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwctype>
#include <deque>
#include <string>
#include <thread>
#include <vector>

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

namespace {

constexpr int         kRegions    = 8;       // FitomHwIF のプラグインと同じ: 0000h から 2KB おきに 8 つ
constexpr unsigned    kRegionSize = 0x800;
constexpr DWORD       kWriteTimeoutMs = 5000;
constexpr auto        kResponseTimeout = 3s;

double secondsSince(Clock::time_point t) { return std::chrono::duration<double>(Clock::now() - t).count(); }
double msSince(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

// ─── MGA のポートか (VID:PID = 0B49:26D2) ──────────────────────────────────────

// GUID_DEVINTERFACE_COMPORT。ntddser.h は windows.h のマクロを定義し直して警告が出るので、値だけを写した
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

// ─── シリアルポート ──────────────────────────────────────────────────────────

class Port {
public:
    ~Port() { close(); }

    bool open(const std::string& name)
    {
        const std::string path = "\\\\.\\" + name;
        h_ = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h_ == INVALID_HANDLE_VALUE) return false;
        DCB dcb{};
        dcb.DCBlength = sizeof(dcb);
        GetCommState(h_, &dcb);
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
        SetCommState(h_, &dcb);
        PurgeComm(h_, PURGE_RXCLEAR | PURGE_TXCLEAR);
        readMs_ = 0;
        return true;
    }

    void close()
    {
        if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
        h_ = INVALID_HANDLE_VALUE;
    }

    // 書き切れば true。失敗か時間切れ (書けたバイト数が足りない) なら false で、err に GetLastError の値
    bool write(const void* data, DWORD len, DWORD& err)
    {
        setTimeouts(readMs_ == 0 ? 1 : readMs_);
        DWORD n = 0;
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

    // 1 バイトでも届けばすぐ戻り、何も届かなければ timeoutMs で 0 を返す
    std::size_t read(void* buf, DWORD len, DWORD timeoutMs)
    {
        setTimeouts(std::max<DWORD>(1, timeoutMs));
        DWORD n = 0;
        if (!ReadFile(h_, buf, len, &n, nullptr)) return 0;
        return n;
    }

private:
    void setTimeouts(DWORD readMs)
    {
        if (readMs == readMs_) return;
        COMMTIMEOUTS t{};
        t.ReadIntervalTimeout = MAXDWORD;
        t.ReadTotalTimeoutMultiplier = MAXDWORD;
        t.ReadTotalTimeoutConstant = readMs;
        t.WriteTotalTimeoutMultiplier = 0;
        t.WriteTotalTimeoutConstant = kWriteTimeoutMs;
        SetCommTimeouts(h_, &t);
        readMs_ = readMs;
    }

    HANDLE h_ = INVALID_HANDLE_VALUE;
    DWORD  readMs_ = 0;
};

bool isTerminator(const std::string& l)
{
    return l == "OK" || l == "FAIL" || l == "Bad Parameter" || l == "Unknow Error" || l.rfind("Unknown command:", 0) == 0 ||
           l.rfind("Buffer full!", 0) == 0;
}

// 行を集める。untilTerminator なら終端の行で止まる
std::vector<std::string> readLines(Port& port, std::string& rx, std::chrono::milliseconds timeout, bool untilTerminator)
{
    std::vector<std::string> lines;
    const auto deadline = Clock::now() + timeout;
    char buf[1024];
    while (Clock::now() < deadline) {
        const std::size_t n = port.read(buf, sizeof(buf), 20);
        rx.append(buf, n);
        std::size_t lf;
        while ((lf = rx.find('\n')) != std::string::npos) {
            std::string l = rx.substr(0, lf);
            rx.erase(0, lf + 1);
            if (!l.empty() && l.back() == '\r') l.pop_back();
            lines.push_back(l);
            if (untilTerminator && isTerminator(l)) return lines;
        }
    }
    return lines;
}

std::string joined(const std::vector<std::string>& lines)
{
    std::string s;
    for (const auto& l : lines) s += (s.empty() ? "" : " / ") + l;
    return s.empty() ? "(nothing)" : s;
}

// コマンドを 1 行送り、終端の行まで読む。答えた (終端の行が来た) かを返す
bool ask(Port& port, const char* cmd, std::chrono::milliseconds timeout)
{
    const std::string s = std::string(cmd) + "\r\n";
    DWORD err = 0;
    const auto t = Clock::now();
    if (!port.write(s.data(), static_cast<DWORD>(s.size()), err)) {
        std::printf("  %s: write failed after %.0f ms (error %lu)\n", cmd, msSince(t), err);
        return false;
    }
    std::string rx;
    const auto lines = readLines(port, rx, timeout, true);
    const bool answered = !lines.empty() && isTerminator(lines.back());
    std::printf("  %s -> %s%s\n", cmd, joined(lines).c_str(), answered ? "" : "   [no answer]");
    return answered;
}

// 擬似乱数 (xorshift32)。処理系によらず同じ並びになるよう、標準ライブラリの分布は使わない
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
        std::printf("usage: mga_stall_repro <COMx> [inflight 1-8 (default 8)] [seconds (default 60)]\n");
        return 2;
    }
    const std::string name = argv[1];
    const int inflight = argc > 2 ? std::atoi(argv[2]) : 8;
    const double seconds = argc > 3 ? std::atof(argv[3]) : 60.0;
    if (inflight < 1 || inflight > kRegions || seconds <= 0) {
        std::printf("inflight must be 1-8 and seconds > 0\n");
        return 2;
    }
    // MGA 以外のポートには何も送らない
    if (!isMgaPort(name)) {
        std::printf("%s is not an MGA (USB VID:PID 0B49:26D2); nothing sent\n", name.c_str());
        return 2;
    }

    Port port;
    if (!port.open(name)) {
        std::printf("cannot open %s (error %lu)\n", name.c_str(), GetLastError());
        return 2;
    }
    std::string rx;
    (void)readLines(port, rx, 500ms, false);
    std::printf("[1] check that the MGA answers\n");
    if (!ask(port, "HVER", 2000ms)) {
        std::printf("the MGA does not answer before the test; nothing else sent\n");
        return 3;
    }

    std::printf("[2] stream NOP scripts with BRCV/BSCR: up to %d in flight, %.0f s, slot power off\n", inflight, seconds);
    struct Expect { bool bscr; int region; };
    std::deque<Expect> expect;
    bool busy[kRegions] = {};
    int outstanding = 0;
    std::size_t packets = 0, bytes = 0;
    std::string lastHeader;
    std::string stall;
    double stallBegan = 0;  // 書き込みの失敗ならその書き込みを始めた時刻、応答が来ないなら最後に応答が届いた時刻
    const auto t0 = Clock::now();
    auto lastProgress = t0;
    auto nextReport = t0 + 10s;
    rx.clear();

    while (stall.empty()) {
        const bool timeLeft = secondsSince(t0) < seconds;
        if (!timeLeft && outstanding == 0) break;
        if (Clock::now() >= nextReport) {
            std::printf("  %.0f s: %zu packets, %zu bytes\n", secondsSince(t0), packets, bytes);
            nextReport += 10s;
        }
        if (timeLeft && outstanding < inflight) {
            int r = 0;
            while (r < kRegions && busy[r]) ++r;
            if (r < kRegions) {
                // 本体: NOP (00 00 00 00) を並べ、最後を End (FF 00 00 00) にする。16〜2048 バイト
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
                const auto tw = Clock::now();
                if (!port.write(pkt.data(), static_cast<DWORD>(pkt.size()), err)) {
                    stallBegan = std::chrono::duration<double>(tw - t0).count();
                    char msg[160];
                    std::snprintf(msg, sizeof(msg), "WriteFile failed after %.0f ms (error %lu) while sending %s",
                                  msSince(tw), err, lastHeader.c_str());
                    stall = msg;
                    break;
                }
                busy[r] = true;
                expect.push_back({false, r});
                expect.push_back({true, r});
                ++outstanding;
                ++packets;
                bytes += pkt.size();
                continue;
            }
        }
        char buf[1024];
        const std::size_t n = port.read(buf, sizeof(buf), 1);
        if (n > 0) {
            lastProgress = Clock::now();
            rx.append(buf, n);
            std::size_t lf;
            while (stall.empty() && (lf = rx.find('\n')) != std::string::npos) {
                std::string l = rx.substr(0, lf);
                rx.erase(0, lf + 1);
                if (!l.empty() && l.back() == '\r') l.pop_back();
                if (!isTerminator(l)) continue;
                if (l != "OK" || expect.empty()) {
                    stallBegan = secondsSince(t0);
                    stall = "unexpected response: " + l;
                    break;
                }
                const Expect e = expect.front();
                expect.pop_front();
                if (e.bscr) {
                    busy[e.region] = false;
                    --outstanding;
                }
            }
        } else if (!expect.empty() && Clock::now() - lastProgress > kResponseTimeout) {
            stallBegan = std::chrono::duration<double>(lastProgress - t0).count();
            stall = "no response for 3 s with " + std::to_string(expect.size()) + " responses outstanding (last sent: " +
                    lastHeader + ")";
        }
        if (expect.empty()) lastProgress = Clock::now();
    }

    if (stall.empty()) {
        std::printf("RESULT: no stall in %.0f s (%zu packets, %zu bytes)\n", seconds, packets, bytes);
        return 0;
    }
    std::printf("RESULT: STALL beginning at %.1f s, after %zu packets (%zu bytes): %s\n", stallBegan, packets, bytes,
                stall.c_str());

    // Issue #15: optional diagnostic pause preserves the stalled USB handle for GDB.
    if (argc > 4 && std::strcmp(argv[4], "--hold-stall") == 0) {
        std::fflush(stdout);
        std::this_thread::sleep_for(120s);
        return 1;
    }

    // Issue #15: pause with the stalled handle open, then retry a write on the same handle.
    // Used to test whether flipping the device OUT data toggle (via the probe) restores the pipe.
    if (argc > 4 && std::strcmp(argv[4], "--hold-retry") == 0) {
        std::printf("HOLD_READY\n");
        std::fflush(stdout);
        std::this_thread::sleep_for(25s);
        std::printf("[R] same handle, retry after hold\n");
        std::string late;
        const auto pending = readLines(port, late, 1000ms, false);
        std::printf("  arrived during hold: %s\n", joined(pending).c_str());
        const std::vector<char> lf(64, '\n');
        DWORD err = 0;
        const bool wrote = port.write(lf.data(), static_cast<DWORD>(lf.size()), err);
        std::printf("  64-byte LF write on same handle: %s (error %lu)\n", wrote ? "ACCEPTED" : "FAILED", err);
        std::fflush(stdout);
        return wrote ? 4 : 1;
    }

    std::printf("[3] same handle, after waiting 10 s\n");
    std::this_thread::sleep_for(10s);
    std::string late;
    const auto pending = readLines(port, late, 1000ms, false);
    std::printf("  arrived meanwhile: %s\n", joined(pending).c_str());
    (void)ask(port, "HVER", 2000ms);

    std::printf("[4] close, wait 1 s, reopen\n");
    port.close();
    std::this_thread::sleep_for(1s);
    if (!port.open(name)) {
        std::printf("cannot reopen %s (error %lu)\n", name.c_str(), GetLastError());
        return 1;
    }
    rx.clear();
    const auto afterReopen = readLines(port, rx, 1000ms, false);
    std::printf("  arrived after reopening: %s\n", joined(afterReopen).c_str());
    if (ask(port, "HVER", 2000ms)) {
        std::printf("  the MGA answers after reopening\n");
        return 1;
    }

    // BRCV の本体を待っている間、LF は本体として数えられ、待ち終えた後は空行として捨てられる。どちらでもコマンドにならない
    std::printf("[5] the MGA does not answer: send LF in 64-byte chunks (up to 2304 bytes) until something comes back\n");
    const std::vector<char> lf(64, '\n');
    std::size_t sent = 0;
    std::string back;
    while (sent < 2304 && back.empty()) {
        DWORD err = 0;
        if (!port.write(lf.data(), static_cast<DWORD>(lf.size()), err)) {
            std::printf("  LF write failed (error %lu)\n", err);
            return 1;
        }
        sent += lf.size();
        char buf[256];
        const std::size_t n = port.read(buf, sizeof(buf), 30);
        back.append(buf, n);
    }
    if (back.empty()) {
        std::printf("  nothing came back after %zu LF bytes\n", sent);
        return 1;
    }
    auto more = readLines(port, back, 800ms, false);
    std::printf("  after %zu LF bytes the MGA sent: %s\n", sent, joined(more).c_str());
    (void)ask(port, "HVER", 2000ms);
    return 1;
}
