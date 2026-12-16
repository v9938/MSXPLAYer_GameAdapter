// Build only during authoring. No firmware changes or SRAM writeback.
// Serial DCB/timeout settings follow mga_stall_repro.cpp.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using Clock = std::chrono::steady_clock;
using Bytes = std::vector<unsigned char>;
constexpr size_t kExpected = 0x80 * 0x4000;
constexpr auto kTotal = std::chrono::seconds(90);
constexpr auto kSilent = std::chrono::seconds(5);

double elapsed(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

std::string escaped(const std::string& s) {
    std::ostringstream out;
    for (unsigned char c : s) {
        if (c == '\n') out << "\\n";
        else if (c == '\r') out << "\\r";
        else if (c >= 32 && c <= 126 && c != '\\') out << c;
        else out << "\\x" << std::hex << std::setw(2) << std::setfill('0') << unsigned(c);
    }
    return out.str();
}

class Log {
    std::ofstream file_;
    Clock::time_point start_ = Clock::now();
public:
    explicit Log(const std::string& path) : file_(path, std::ios::binary) {
        if (!file_) throw std::runtime_error("cannot create log: " + path);
    }
    void note(const std::string& s) {
        std::ostringstream line;
        line << std::fixed << std::setprecision(1) << elapsed(start_) << " ms " << s << '\n';
        std::cout << line.str();
        file_ << line.str();
        file_.flush();
        if (!file_) throw std::runtime_error("log write failed");
    }
};

class Win32Serial {
    HANDLE h_ = INVALID_HANDLE_VALUE;
public:
    DWORD errorFlags = 0;
    size_t errorEvents = 0;
    ~Win32Serial() { close(); }
    void close() {
        if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
        h_ = INVALID_HANDLE_VALUE;
    }
    bool isOpen() const { return h_ != INVALID_HANDLE_VALUE; }
    void open(const std::string& name) {
        close();
        errorFlags = 0; errorEvents = 0;
        h_ = CreateFileA(("\\\\.\\" + name).c_str(), GENERIC_READ | GENERIC_WRITE,
                         0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (!isOpen()) throw std::runtime_error("COM open error " + std::to_string(GetLastError()));
        DCB dcb{};
        dcb.DCBlength = sizeof(dcb);
        if (!GetCommState(h_, &dcb)) throw std::runtime_error("GetCommState failed");
        dcb.BaudRate = CBR_115200;
        dcb.ByteSize = 8; dcb.Parity = NOPARITY; dcb.StopBits = ONESTOPBIT;
        dcb.fBinary = TRUE; dcb.fParity = FALSE;
        dcb.fOutxCtsFlow = FALSE; dcb.fOutxDsrFlow = FALSE;
        dcb.fDtrControl = DTR_CONTROL_ENABLE; dcb.fRtsControl = RTS_CONTROL_ENABLE;
        dcb.fDsrSensitivity = FALSE; dcb.fOutX = FALSE; dcb.fInX = FALSE;
        dcb.fErrorChar = FALSE; dcb.fNull = FALSE; dcb.fAbortOnError = FALSE;
        if (!SetCommState(h_, &dcb)) throw std::runtime_error("SetCommState failed");
        COMMTIMEOUTS t{};
        t.ReadIntervalTimeout = MAXDWORD;
        t.ReadTotalTimeoutMultiplier = MAXDWORD;
        t.ReadTotalTimeoutConstant = 20;
        t.WriteTotalTimeoutConstant = 5000;
        if (!SetCommTimeouts(h_, &t)) throw std::runtime_error("SetCommTimeouts failed");
        // Do not purge RX: record startup bytes, and never silently discard a tail.
    }
    void sampleErrors() {
        DWORD flags = 0;
        COMSTAT state{};
        if (!ClearCommError(h_, &flags, &state))
            throw std::runtime_error("ClearCommError error " + std::to_string(GetLastError()));
        if (flags) { errorFlags |= flags; ++errorEvents; }
    }
    DWORD read(void* buffer, DWORD length) {
        DWORD count = 0;
        if (!ReadFile(h_, buffer, length, &count, nullptr))
            throw std::runtime_error("ReadFile error " + std::to_string(GetLastError()));
        sampleErrors();
        return count;
    }
    void send(const std::string& command, Log& log) {
        log.note("TX " + command + " [CRLF]");
        const std::string wire = command + "\r\n";
        DWORD n = 0;
        if (!WriteFile(h_, wire.data(), static_cast<DWORD>(wire.size()), &n, nullptr))
            throw std::runtime_error("WriteFile error " + std::to_string(GetLastError()));
        if (n != wire.size()) throw std::runtime_error("short command write: " + std::to_string(n));
    }
};

std::string command(Win32Serial& serial, Log& log, const std::string& cmd) {
    serial.send(cmd, log);
    std::string raw, line;
    const auto deadline = Clock::now() + kSilent;
    // Single-byte text reads cannot consume bytes belonging to a following response.
    while (Clock::now() < deadline && raw.size() < 65536) {
        char c;
        if (!serial.read(&c, 1)) continue;
        raw += c;
        if (c != '\n') { if (c != '\r') line += c; continue; }
        if (line == "OK") { log.note("RX " + escaped(raw)); return raw; }
        if (line == "FAIL" || line == "Bad Parameter" || line == "Unknow Error" ||
            line.rfind("Unknown command:", 0) == 0 || line.rfind("Buffer full!", 0) == 0) {
            log.note("RX " + escaped(raw));
            throw std::runtime_error(cmd + " rejected");
        }
        line.clear();
    }
    log.note("RX incomplete " + escaped(raw));
    throw std::runtime_error(cmd + " response timeout/size limit");
}

std::string sha256(const Bytes& data) {
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    Bytes object;
    auto check = [](NTSTATUS status) {
        if (status < 0) throw std::runtime_error("BCrypt status " + std::to_string(status));
    };
    try {
        check(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0));
        DWORD size = 0, got = 0;
        check(BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&size), sizeof(size), &got, 0));
        object.resize(size);
        Bytes digest(32);
        check(BCryptCreateHash(alg, &hash, object.data(), size, nullptr, 0, 0));
        if (!data.empty()) check(BCryptHashData(hash, const_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()), 0));
        check(BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0));
        BCryptDestroyHash(hash); hash = nullptr;
        BCryptCloseAlgorithmProvider(alg, 0); alg = nullptr;
        std::ostringstream out;
        for (auto b : digest) out << std::hex << std::setw(2) << std::setfill('0') << unsigned(b);
        return out.str();
    } catch (...) {
        if (hash) BCryptDestroyHash(hash);
        if (alg) BCryptCloseAlgorithmProvider(alg, 0);
        throw;
    }
}

struct Pass {
    Bytes payload;
    std::string hinf, hver, tail, failure, cleanup, hash;
    double payloadMs = 0, totalMs = 0;
    bool attempted = false, exact = false, trailingOK = false, cleanupOK = false;
    DWORD errorFlags = 0;
    size_t errorEvents = 0;
};

void transfer(Win32Serial& serial, Log& log, Pass& pass) {
    pass.payload.reserve(kExpected);
    pass.attempted = true;
    const auto start = Clock::now();
    auto last = start;
    const auto deadline = start + kTotal;
    try {
        serial.send("RMRD,0,80", log);
        while (pass.payload.size() < kExpected) {
            const auto now = Clock::now();
            if (now >= deadline) throw std::runtime_error("RMRD overall 90 s timeout");
            if (now - last >= kSilent) throw std::runtime_error("RMRD silence 5 s timeout");
            unsigned char buf[65536];
            const DWORD want = static_cast<DWORD>(std::min(sizeof(buf), kExpected - pass.payload.size()));
            const DWORD n = serial.read(buf, want);
            if (n) { pass.payload.insert(pass.payload.end(), buf, buf + n); last = Clock::now(); }
        }
        pass.exact = true;
        pass.payloadMs = elapsed(start);
        // Binary is never searched for OK; only parse text AFTER the exact 2 MiB.
        std::string line;
        while (Clock::now() < deadline && Clock::now() - last < kSilent && pass.tail.size() < 4096) {
            char c;
            if (!serial.read(&c, 1)) continue;
            last = Clock::now();
            pass.tail += c;
            if (c != '\n') { if (c != '\r') line += c; continue; }
            if (line == "OK") { pass.trailingOK = true; break; }
            if (!line.empty()) throw std::runtime_error("unexpected trailing line: " + escaped(line));
            line.clear();
        }
        if (!pass.trailingOK) throw std::runtime_error("trailing OK missing (90 s total / 5 s silence / 4096-byte limit)");
        // A quiet check captures extras rather than assigning them to SPOFF.
        const auto quietEnd = std::min(deadline, Clock::now() + std::chrono::milliseconds(200));
        std::string extra;
        while (Clock::now() < quietEnd && extra.size() < 4096) {
            char buf[256];
            const DWORD n = serial.read(buf, sizeof(buf));
            extra.append(buf, n);
        }
        if (!extra.empty()) {
            pass.tail += extra;
            throw std::runtime_error("extra RX after trailing OK: " + escaped(extra));
        }
    } catch (const std::exception& e) { pass.failure = e.what(); }
    if (!pass.exact) pass.payloadMs = elapsed(start);
    pass.totalMs = elapsed(start);
    log.note("RMRD bytes=" + std::to_string(pass.payload.size()) + " payload_ms=" +
             std::to_string(pass.payloadMs) + " total_ms=" + std::to_string(pass.totalMs) +
             " trailing=" + escaped(pass.tail) + " failure=" + pass.failure);
}

void savePayload(const std::string& path, const Bytes& bytes) {
    std::ofstream out(path, std::ios::binary);
    if (!out) throw std::runtime_error("cannot create payload: " + path);
    if (!bytes.empty()) out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out) throw std::runtime_error("payload write failed: " + path);
}

std::string prototype() {
    return "PROTOTYPE: current KOEI debug connection; NOT specified ASCII16 Daisenryaku; "
           "NOT the predecessor's identical reproduction. Mapper specification unknown.\n"
           "Each pass: COM open (115200 8N1, DTR/RTS on, flow control off); record startup RX; "
           "HINF; HVER; SPON; SRST; SSEL,1; ERROFF; RMSET,7000,8000,4000; "
           "RMRD,0,80 (2097152 bytes exact, 90 s overall, 5 s silence); trailing OK; SPOFF; COM close.\n"
           "Then COM open again and repeat. CRLF commands; no concurrent commands.\n"
           "Only the requested RMRD's 7000 mapper writes (banks 00..7F); no explicit SMWR, "
           "SRAM writeback, Flash commands, or firmware modification. Unknown KOEI mapper "
           "means these writes cannot be certified harmless or correct ROM selection.\n"
           "Byte deficit / tail error / Windows serial error flags are CDC transport observations, "
           "not proof of USB packet loss. No known-good ROM reference. Equal reads do not prove ROM correctness.\n";
}

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--self-test") {
            if (sha256({}) != "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855" ||
                sha256({'a','b','c'}) != "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
                throw std::runtime_error("SHA256 self-test failed");
            std::cout << "SHA256 known vectors PASS; no COM access.\n";
            return 0;
        }
        if (argc < 3 || argc > 4 || (argc == 4 && std::string(argv[3]) != "--run")) {
            std::cout << "Usage: rmrd_session_probe COM19 <output-prefix> [--run]\n"
                         "Default: prototype only, no COM access or output files.\n"
                         "       rmrd_session_probe --self-test (no COM access)\n" << prototype();
            return 2;
        }
        const std::string portName = argv[1], prefix = argv[2];
        if (portName.rfind("COM", 0) != 0 || portName.size() <= 3 ||
            portName.find_first_not_of("0123456789", 3) != std::string::npos || prefix.empty())
            throw std::runtime_error("expected explicit COM number and nonempty output prefix");
        std::cout << prototype();
        if (argc == 3) { std::cout << "No --run: no COM opened. Output prefix: " << prefix << '\n'; return 0; }
        for (const char* suffix : {".log", ".md", ".payload1.bin", ".payload2.bin"}) {
            if (GetFileAttributesA((prefix + suffix).c_str()) != INVALID_FILE_ATTRIBUTES)
                throw std::runtime_error("refusing to overwrite existing output: " + prefix + suffix);
        }
        Log log(prefix + ".log");
        log.note(prototype());
        Pass passes[2];
        Win32Serial serial;
        for (int i = 0; i < 2; ++i) {
            Pass& pass = passes[i];
            log.note("PASS " + std::to_string(i + 1) + " COM OPEN " + portName);
            bool powerMayBeOn = false;
            try {
                serial.open(portName);
                std::string startup;
                const auto until = Clock::now() + std::chrono::milliseconds(300);
                while (Clock::now() < until && startup.size() < 65536) {
                    char buf[1024];
                    startup.append(buf, serial.read(buf, sizeof(buf)));
                }
                log.note("startup RX " + escaped(startup));
                pass.hinf = command(serial, log, "HINF");
                pass.hver = command(serial, log, "HVER");
                powerMayBeOn = true;
                command(serial, log, "SPON");
                command(serial, log, "SRST");
                command(serial, log, "SSEL,1");
                command(serial, log, "RMSET,7000,8000,4000");
                transfer(serial, log, pass);
            } catch (const std::exception& e) { pass.failure = e.what(); log.note("ERROR " + pass.failure); }
            if (serial.isOpen() && powerMayBeOn) {
                try { pass.cleanup = command(serial, log, "SPOFF"); pass.cleanupOK = true; }
                catch (const std::exception& e) { pass.cleanup = e.what(); log.note("SPOFF ERROR " + pass.cleanup); }
            }
            pass.errorFlags = serial.errorFlags; pass.errorEvents = serial.errorEvents;
            serial.close();
            log.note("COM CLOSE; SPOFF after timeout is best effort, not a device abort guarantee");
            savePayload(prefix + ".payload" + std::to_string(i + 1) + ".bin", pass.payload);
            pass.hash = sha256(pass.payload);
            log.note("SHA256 " + pass.hash);
        }
        const auto& a = passes[0].payload;
        const auto& b = passes[1].payload;
        size_t mismatch = 0, first = 0, last = 0;
        for (size_t j = 0; j < std::max(a.size(), b.size()); ++j) {
            if (j >= a.size() || j >= b.size() || a[j] != b[j]) {
                if (!mismatch) first = j;
                last = j; ++mismatch;
            }
        }
        const bool valid = passes[0].exact && passes[1].exact && passes[0].trailingOK && passes[1].trailingOK &&
                           passes[0].failure.empty() && passes[1].failure.empty() &&
                           passes[0].cleanupOK && passes[1].cleanupOK;
        const bool success = valid && !mismatch && !passes[0].errorFlags && !passes[1].errorFlags;
        std::ofstream report(prefix + ".md", std::ios::binary);
        if (!report) throw std::runtime_error("cannot create report");
        report << "# RMRD Session Probe\n\n" << prototype() << "\nCOM: `" << portName << "`\n\n"
               << "Result: " << (success ? "two complete matching payloads; no Windows serial errors observed" : "INCOMPLETE / DIFFERENT / PROTOCOL OR SERIAL FAILURE")
               << "\n\n|Pass|RMRD attempted|bytes|deficit vs 2 MiB|payload ms|total ms (incl. tail)|exact|trailing OK|serial flags|error events|\n"
                  "|---|---|---:|---:|---:|---:|---|---|---:|---:|\n";
        for (int i = 0; i < 2; ++i) {
            const Pass& p = passes[i];
            report << '|' << i + 1 << '|' << p.attempted << '|' << p.payload.size() << '|' << kExpected - p.payload.size()
                   << '|' << p.payloadMs << '|' << p.totalMs << '|' << p.exact << '|' << p.trailingOK << '|'
                   << p.errorFlags << '|' << p.errorEvents << "|\n";
        }
        report << "\nPayload equality (including lengths): " << (a == b ? "yes" : "no")
               << "; valid complete equality: " << (valid && !mismatch ? "yes" : "no")
               << "\n\nMismatch count: " << mismatch << "; first/last zero-based byte offsets: ";
        if (mismatch) report << first << " / " << last;
        else report << "none";
        report << ". Missing positions in the longer payload count as mismatches.\n\n";
        for (int i = 0; i < 2; ++i) {
            const Pass& p = passes[i];
            report << "## Pass " << i + 1 << "\n\nPayload file: `" << prefix << ".payload" << i + 1
                   << ".bin` (unaltered received bytes, possibly partial)\n\nSHA256: `" << p.hash << "`\n\n"
                   << "```text\nHINF: " << escaped(p.hinf) << "\nHVER: " << escaped(p.hver)
                   << "\nTail: " << escaped(p.tail) << "\nFailure: " << escaped(p.failure)
                   << "\nSPOFF: " << escaped(p.cleanup) << "\n```\n\n";
        }
        report << "## Limits\n\nA binary stream has no per-bank framing/checksum. If bytes were lost, terminal text may occupy "
                  "payload positions; the raw file deliberately preserves this ambiguity. Deficit is an observation, not "
                  "a measured USB loss count. Windows ClearCommError flags cover the session, not USB packet counters. "
                  "A timeout stops host observation only; SPOFF is best effort and cannot guarantee device cancellation. "
                  "Reopen is a new host handle, not proof of a USB/FW reset. No claim of the predecessor's identical reproduction.\n";
        report.close();
        if (!report) throw std::runtime_error("report write failed");
        log.note("REPORT " + prefix + ".md mismatch=" + std::to_string(mismatch));
        return success ? 0 : 1;
    } catch (const std::exception& e) { std::cerr << "ERROR: " << e.what() << '\n'; return 2; }
}
