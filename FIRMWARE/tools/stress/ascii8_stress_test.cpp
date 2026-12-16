#include <windows.h>
#undef min
#undef max

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <map>
#include <string>
#include <vector>

static constexpr size_t kBankSize = 8192;
static constexpr size_t kFlashSize = 262144;
static constexpr size_t kSramSize = 8192;
static constexpr size_t kChunkSize = 1024;
static constexpr int kFlashReadLoops = 100;
static constexpr int kSramLoops = 100;
static constexpr DWORD kCommandTimeoutMs = 10000;
static constexpr DWORD kBinaryTimeoutMs = 30000;
enum class LineEnding { LF, CR, CRLF, LFCR };
static LineEnding g_line_ending = LineEnding::LF;
static std::string g_report_path = "ascii8_stress_report.md";
static int g_stress_seconds = 0;
static int g_stress_max_loops = 0;

struct Timing {
    double sum_ms = 0;
    double min_ms = 1e30;
    double max_ms = 0;
    uint64_t count = 0;

    void add(double value) {
        sum_ms += value;
        min_ms = std::min(min_ms, value);
        max_ms = std::max(max_ms, value);
        count++;
    }

    double average() const { return count ? sum_ms / static_cast<double>(count) : 0; }
};

struct Device {
    std::string port;
    HANDLE handle = INVALID_HANDLE_VALUE;
    std::string hinf;
    std::string hver;
    std::string firmware;
    bool is_new = false;
    Timing command_timing;
    Timing binary_timing;
    std::vector<double> probe_timing;
    std::vector<std::string> probe_responses;
    std::map<std::string, Timing> command_timings;
};

static uint64_t now_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

static bool write_all(HANDLE handle, const uint8_t* data, size_t size, size_t block_size = SIZE_MAX, DWORD delay_ms = 0) {
    size_t offset = 0;
    while (offset < size) {
        DWORD written = 0;
        size_t request = std::min(block_size, size - offset);
        if (!WriteFile(handle, data + offset, static_cast<DWORD>(request), &written, nullptr) || written == 0) {
            return false;
        }
        offset += written;
        if (delay_ms) Sleep(delay_ms);
    }
    return FlushFileBuffers(handle) != FALSE;
}

static bool send_command_raw(Device& device, const std::string& command) {
    const char* ending = "\n";
    if (g_line_ending == LineEnding::CR) ending = "\r";
    else if (g_line_ending == LineEnding::CRLF) ending = "\r\n";
    else if (g_line_ending == LineEnding::LFCR) ending = "\n\r";
    std::string line = command + ending;
    return write_all(device.handle, reinterpret_cast<const uint8_t*>(line.data()), line.size());
}

static bool read_exact(Device& device, uint8_t* data, size_t size, DWORD timeout_ms, double* elapsed_ms = nullptr) {
    size_t offset = 0;
    uint64_t start = now_us();
    uint64_t last = start;
    while (offset < size) {
        DWORD read = 0;
        if (!ReadFile(device.handle, data + offset, static_cast<DWORD>(size - offset), &read, nullptr)) return false;
        if (read) {
            offset += read;
            last = now_us();
        } else if ((now_us() - last) / 1000 > timeout_ms) {
            return false;
        }
    }
    if (elapsed_ms) *elapsed_ms = static_cast<double>(now_us() - start) / 1000.0;
    return true;
}

static bool read_response(Device& device, std::string& response, DWORD timeout_ms) {
    response.clear();
    uint64_t start = now_us();
    uint64_t last = start;
    while (true) {
        char ch = 0;
        DWORD read = 0;
        if (!ReadFile(device.handle, &ch, 1, &read, nullptr)) return false;
        if (read) {
            response.push_back(ch);
            last = now_us();
            if (response.find("OK\n") != std::string::npos) return true;
            if (response.find("FAIL\n") != std::string::npos) return false;
        } else if ((now_us() - last) / 1000 > timeout_ms) {
            return false;
        }
    }
}

static bool command(Device& device, const std::string& text, std::string* response = nullptr,
                    DWORD timeout_ms = kCommandTimeoutMs, bool record = true) {
    uint64_t start = now_us();
    if (!send_command_raw(device, text)) return false;
    std::string local;
    bool result = read_response(device, local, timeout_ms);
    double elapsed = static_cast<double>(now_us() - start) / 1000.0;
    if (record) {
        device.command_timing.add(elapsed);
        std::string name = text.substr(0, text.find(','));
        device.command_timings[name].add(elapsed);
    }
    if (response) *response = local;
    return result;
}

static bool open_device(Device& device) {
    std::string path = "\\\\.\\" + device.port;
    device.handle = CreateFileA(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (device.handle == INVALID_HANDLE_VALUE) return false;
    if (!SetupComm(device.handle, 65536, 65536)) return false;
    DCB dcb{};
    dcb.DCBlength = sizeof(dcb);
    GetCommState(device.handle, &dcb);
    dcb.BaudRate = CBR_115200;
    dcb.ByteSize = 8;
    dcb.Parity = NOPARITY;
    dcb.StopBits = ONESTOPBIT;
    dcb.fBinary = TRUE;
    dcb.fOutxCtsFlow = FALSE;
    dcb.fOutxDsrFlow = FALSE;
    dcb.fDtrControl = DTR_CONTROL_DISABLE;
    dcb.fRtsControl = RTS_CONTROL_DISABLE;
    dcb.fOutX = FALSE;
    dcb.fInX = FALSE;
    dcb.fNull = FALSE;
    dcb.fErrorChar = FALSE;
    PurgeComm(device.handle, PURGE_TXABORT | PURGE_RXABORT | PURGE_TXCLEAR | PURGE_RXCLEAR);
    if (!SetCommState(device.handle, &dcb)) return false;
    COMMTIMEOUTS timeout{};
    timeout.ReadIntervalTimeout = 100;
    timeout.ReadTotalTimeoutMultiplier = 10;
    timeout.ReadTotalTimeoutConstant = 500;
    timeout.WriteTotalTimeoutMultiplier = 1;
    timeout.WriteTotalTimeoutConstant = 500;
    if (!SetCommTimeouts(device.handle, &timeout)) return false;
    return true;
}

static std::string firmware_from_hver(const std::string& response) {
    const std::string key = "FIRMWARE VER : ";
    size_t pos = response.find(key);
    if (pos == std::string::npos) {
        const std::string legacy_key = "FIRMWARE DATE\n";
        pos = response.find(legacy_key);
        if (pos == std::string::npos) return "unknown";
        pos += legacy_key.size();
        size_t end = response.find_first_of("\r\n", pos);
        return response.substr(pos, end - pos);
    }
    pos += key.size();
    size_t end = response.find_first_of("\r\n", pos);
    return response.substr(pos, end - pos);
}

static bool identify(Device& device) {
    if (!command(device, "HINF", &device.hinf, 3000, false)) return false;
    if (!command(device, "HVER", &device.hver, 3000, false)) return false;
    device.firmware = firmware_from_hver(device.hver);
    return device.hinf.find("SLOTNUM") != std::string::npos && device.hver.find("ILF ROM Cassette Reader") != std::string::npos;
}

static bool upload_buffer(Device& device, const uint8_t* data, size_t size) {
    char command_text[64];
    std::snprintf(command_text, sizeof(command_text), "BRCV,0,%zX", size);
    if (!send_command_raw(device, command_text)) return false;
    if (!write_all(device.handle, data, size, SIZE_MAX, 10)) return false;
    std::string response;
    bool result = read_response(device, response, kCommandTimeoutMs);
    if (!result) {
        std::fprintf(stderr, "%s BRCV size=%zu response='%s'\n", device.port.c_str(), size, response.c_str());
    }
    return result;
}

static bool download_buffer(Device& device, std::vector<uint8_t>& data) {
    char command_text[64];
    std::snprintf(command_text, sizeof(command_text), "BSND,0,%zX", data.size());
    uint64_t start = now_us();
    if (!send_command_raw(device, command_text)) return false;
    double binary_ms = 0;
    if (!read_exact(device, data.data(), data.size(), kBinaryTimeoutMs, &binary_ms)) return false;
    std::string response;
    if (!read_response(device, response, kCommandTimeoutMs)) return false;
    device.binary_timing.add(static_cast<double>(now_us() - start) / 1000.0);
    return true;
}

static void append_write_sequence(std::vector<uint8_t>& sequence, uint16_t address, uint8_t data) {
    auto write = [&](uint16_t addr, uint8_t value) {
        sequence.push_back(0x02);
        sequence.push_back(static_cast<uint8_t>(addr >> 8));
        sequence.push_back(static_cast<uint8_t>(addr));
        sequence.push_back(value);
    };
    write(0x3555, 0xaa);
    write(0x2aaa, 0x55);
    write(0x3555, 0xa0);
    write(address, data);
    sequence.insert(sequence.end(), {0x01, static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address), 0x00});
    sequence.insert(sequence.end(), {0x06, static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address), data});
    sequence.insert(sequence.end(), {0x0a, 0x00, 0x00, 0xfe});
}

static bool reset_banks(Device& device) {
    return command(device, "SMWR,6000,00") && command(device, "SMWR,6800,01") &&
           command(device, "SMWR,7000,02") && command(device, "SMWR,7800,03");
}

static bool erase_flash(Device& device) {
    const char* sequence[] = {"SMWR,3555,F0", "SMWR,3555,AA", "SMWR,2AAA,55", "SMWR,3555,80",
                              "SMWR,3555,AA", "SMWR,2AAA,55", "SMWR,3555,10"};
    for (const char* command_text : sequence) if (!command(device, command_text)) return false;
    for (int retry = 0; retry < 200; retry++) {
        std::string response;
        if (command(device, "SMRD,4000", &response) && response.find(": ff") != std::string::npos) return true;
        Sleep(50);
    }
    return false;
}

static bool program_flash(Device& device, const std::vector<uint8_t>& flash_data) {
    if (!reset_banks(device) || !erase_flash(device)) return false;
    for (size_t offset = 0; offset < flash_data.size(); offset += kChunkSize) {
        if ((offset % kBankSize) == 0) {
            char bank_command[64];
            std::snprintf(bank_command, sizeof(bank_command), "SMWR,7000,%zX", offset / kBankSize);
            if (!command(device, bank_command)) return false;
        }
        size_t chunk = std::min(kChunkSize, flash_data.size() - offset);
        std::vector<uint8_t> sequence;
        sequence.reserve(chunk * 28 + 4);
        for (size_t i = 0; i < chunk; i++) {
            append_write_sequence(sequence, static_cast<uint16_t>(0x8000 + (offset % kBankSize) + i), flash_data[offset + i]);
        }
        sequence.insert(sequence.end(), {0xff, 0x00, 0x00, 0x00});
        if (!upload_buffer(device, sequence.data(), sequence.size()) || !command(device, "BSCR,0", nullptr, 30000)) return false;
        std::printf("  %s flash program: %zu/%zu\r", device.port.c_str(), offset + chunk, flash_data.size());
    }
    std::printf("\n");
    return true;
}

static bool read_flash(Device& device, std::vector<uint8_t>& data) {
    size_t offset = 0;
    while (offset < data.size()) {
        size_t transfer = std::min<size_t>(32768, data.size() - offset);
        size_t banks = (transfer + kBankSize - 1) / kBankSize;
        static const uint16_t registers[] = {0x6000, 0x6800, 0x7000, 0x7800};
        for (size_t i = 0; i < banks; i++) {
            char command_text[64];
            std::snprintf(command_text, sizeof(command_text), "SMWR,%04X,%zX", registers[i], offset / kBankSize + i);
            if (!command(device, command_text)) return false;
        }
        char command_text[64];
        std::snprintf(command_text, sizeof(command_text), "SMTR,4000,%zX,0,1", transfer);
        if (!command(device, command_text, nullptr, 30000)) return false;
        std::vector<uint8_t> block(transfer);
        if (!download_buffer(device, block)) return false;
        std::copy(block.begin(), block.end(), data.begin() + offset);
        offset += transfer;
    }
    return true;
}

static bool sram_cycle(Device& device, std::mt19937& random, int iteration);

static bool run_stress(Device& device, std::mt19937& random, const std::vector<uint8_t>& flash_data) {
    if (!program_flash(device, flash_data)) return false;
    std::vector<uint8_t> initial(kFlashSize);
    if (!read_flash(device, initial) || initial != flash_data) {
        std::fprintf(stderr, "%s initial flash verify failed\n", device.port.c_str());
        return false;
    }
    std::printf("%s initial flash program/verify PASS\n", device.port.c_str());

    uint64_t start = now_us();
    int loop = 0;
    while (true) {
        if (g_stress_max_loops > 0 && loop >= g_stress_max_loops) break;
        if (g_stress_seconds > 0 && loop > 0 && (now_us() - start) >= static_cast<uint64_t>(g_stress_seconds) * 1000000ull) break;
        loop++;

        std::vector<uint8_t> actual(kFlashSize);
        if (!read_flash(device, actual) || actual != flash_data) {
            std::fprintf(stderr, "%s stress loop %d flash mismatch\n", device.port.c_str(), loop);
            return false;
        }
        if (!sram_cycle(device, random, loop)) return false;
        double elapsed = static_cast<double>(now_us() - start) / 1000000.0;
        std::printf("%s stress loop %d PASS elapsed %.1fs\n", device.port.c_str(), loop, elapsed);
    }
    std::printf("%s stress completed: %d loops\n", device.port.c_str(), loop);
    return true;
}

static bool sram_cycle(Device& device, std::mt19937& random, int iteration) {
    std::vector<uint8_t> expected(kSramSize);
    for (uint8_t& value : expected) value = static_cast<uint8_t>(random());
    // BRCV fills the device buffer before cartridge bank selection.
    if (!upload_buffer(device, expected.data(), expected.size())) { std::fprintf(stderr, "%s SRAM %d: BRCV failed\n", device.port.c_str(), iteration); return false; }
    // Select all ASCII8 pages and the SRAM bank before SRAM access.
    if (!command(device, "SMWR,6000,00") || !command(device, "SMWR,6800,01") ||
        !command(device, "SMWR,7000,02") || !command(device, "SMWR,7800,40")) {
        std::fprintf(stderr, "%s SRAM %d: ASCII8 SRAM bank select failed\n", device.port.c_str(), iteration);
        return false;
    }
    if (!command(device, "SMTW,A000,2000,0", nullptr, 30000)) { std::fprintf(stderr, "%s SRAM %d: SMTW failed\n", device.port.c_str(), iteration); return false; }
    if (!command(device, "BCLR,0,2000,00")) { std::fprintf(stderr, "%s SRAM %d: BCLR failed\n", device.port.c_str(), iteration); return false; }
    if (!command(device, "SMTR,A000,2000,0", nullptr, 30000)) { std::fprintf(stderr, "%s SRAM %d: SMTR failed\n", device.port.c_str(), iteration); return false; }
    std::vector<uint8_t> actual(kSramSize);
    if (!download_buffer(device, actual)) { std::fprintf(stderr, "%s SRAM %d: BSND failed\n", device.port.c_str(), iteration); return false; }
    if (actual != expected) {
        auto mismatch = std::mismatch(actual.begin(), actual.end(), expected.begin());
        std::fprintf(stderr, "%s SRAM iteration %d mismatch at 0x%zX expected %02X got %02X\n",
                     device.port.c_str(), iteration, static_cast<size_t>(mismatch.first - actual.begin()),
                     *mismatch.second, *mismatch.first);
        return false;
    }
    return true;
}

static void protocol_probe(Device& device) {
    static const char* commands[] = {"HINF", "HVER", "SCHK", "SSEL,1", "SMRD,4000"};
    for (const char* text : commands) {
        std::string response;
        uint64_t start = now_us();
        bool ok = command(device, text, &response, kCommandTimeoutMs, false);
        double elapsed = static_cast<double>(now_us() - start) / 1000.0;
        device.probe_timing.push_back(elapsed);
        device.probe_responses.push_back(ok ? response : "ERROR");
    }
}

static void write_report(const std::vector<Device>& devices, bool pass, uint32_t seed) {
    std::ofstream report(g_report_path);
    report << "# ASCII8 Stress Test Report\n\n";
    report << "- Result: **" << (pass ? "PASS" : "FAIL") << "**\n";
    report << "- Random seed: `" << seed << "`\n";
    report << "- Flash program: once per device\n";
    report << "- Flash read/verify: " << kFlashReadLoops << " loops per device\n";
    report << "- SRAM write/read/verify: " << kSramLoops << " loops per device\n\n";
    for (const Device& device : devices) {
        report << "## " << device.port << (device.is_new ? " (new firmware)" : " (old firmware)") << "\n\n";
        report << "- Firmware: `" << device.firmware << "`\n";
        report << "- Command latency: avg " << device.command_timing.average() << " ms, min "
               << device.command_timing.min_ms << " ms, max " << device.command_timing.max_ms << " ms\n";
        report << "- Binary response latency: avg " << device.binary_timing.average() << " ms, min "
               << device.binary_timing.min_ms << " ms, max " << device.binary_timing.max_ms << " ms\n\n";
        report << "### Command timing\n\n| Command | Count | Avg ms | Min ms | Max ms |\n|---|---:|---:|---:|---:|\n";
        for (const auto& entry : device.command_timings) {
            const Timing& timing = entry.second;
            report << "| `" << entry.first << "` | " << timing.count << " | " << timing.average()
                   << " | " << timing.min_ms << " | " << timing.max_ms << " |\n";
        }
        report << "\n";
        report << "### Identification\n\n```text\n" << device.hinf << device.hver << "```\n\n";
    }
    if (devices.size() == 2) {
        report << "## Protocol comparison\n\n";
        static const char* names[] = {"HINF", "HVER", "SCHK", "SSEL,1", "SMRD,4000"};
        report << "| Command | New ms | Old ms | Same normalized response |\n|---|---:|---:|---|\n";
        for (size_t i = 0; i < 5; i++) {
            std::string left = devices[0].probe_responses[i];
            std::string right = devices[1].probe_responses[i];
            bool same = (i == 1) ? (left.find("HARDWARE NAME") != std::string::npos && right.find("HARDWARE NAME") != std::string::npos) : left == right;
            report << "| `" << names[i] << "` | " << devices[0].probe_timing[i] << " | "
                   << devices[1].probe_timing[i] << " | " << (same ? "Yes" : "No") << " |\n";
        }
    }
}

int main(int argc, char** argv) {
    std::vector<Device> devices;
    bool sram_only = false;
    bool brcv_only = false;
    bool skip_identify = false;
    bool stress_mode = false;
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "--sram-only") == 0) sram_only = true;
        else if (std::strcmp(argv[i], "--brcv-only") == 0) brcv_only = true;
        else if (std::strcmp(argv[i], "--skip-identify") == 0) skip_identify = true;
        else if (std::strcmp(argv[i], "--cr") == 0) g_line_ending = LineEnding::CR;
        else if (std::strcmp(argv[i], "--crlf") == 0) g_line_ending = LineEnding::CRLF;
        else if (std::strcmp(argv[i], "--lfcr") == 0) g_line_ending = LineEnding::LFCR;
        else if (std::strncmp(argv[i], "--report=", 9) == 0) g_report_path = argv[i] + 9;
        else if (std::strncmp(argv[i], "--stress-seconds=", 17) == 0) { stress_mode = true; g_stress_seconds = std::atoi(argv[i] + 17); }
        else if (std::strncmp(argv[i], "--stress-loops=", 15) == 0) { stress_mode = true; g_stress_max_loops = std::atoi(argv[i] + 15); }
        else devices.push_back({argv[i]});
    }
    if (devices.empty()) devices = {{"COM19"}, {"COM20"}};
    bool pass = true;
    for (Device& device : devices) {
        if (!open_device(device)) {
            std::fprintf(stderr, "Failed to open %s\n", device.port.c_str());
            return 2;
        }
        if (skip_identify) {
            device.firmware = "Apr  4 2026";
            device.hver = "FIRMWARE DATE\nApr  4 2026\n";
            device.hinf = "Identification completed before reconnect\n";
        } else if (!identify(device)) {
            std::fprintf(stderr, "Failed to identify %s\n", device.port.c_str());
            return 2;
        }
    }
    auto newest = std::max_element(devices.begin(), devices.end(), [](const Device& a, const Device& b) { return a.firmware < b.firmware; });
    newest->is_new = true;
    if (devices.size() > 1 && devices[1].is_new) std::swap(devices[0], devices[1]);

    uint32_t seed = 0x20260926u;
    std::mt19937 random(seed);
    std::vector<uint8_t> flash_data(kFlashSize);
    for (uint8_t& value : flash_data) value = static_cast<uint8_t>(random());

    for (Device& device : devices) {
        std::printf("Testing %s firmware=%s%s\n", device.port.c_str(), device.firmware.c_str(), device.is_new ? " (new)" : " (old)");
        if (brcv_only) {
            std::vector<uint8_t> data(kSramSize);
            for (size_t i = 0; i < data.size(); i++) data[i] = static_cast<uint8_t>(i);
            pass = upload_buffer(device, data.data(), data.size());
            std::printf("%s BRCV-only: %s\n", device.port.c_str(), pass ? "PASS" : "FAIL");
            break;
        }
        if (!skip_identify) protocol_probe(device);
        if (!sram_only || !skip_identify) {
            command(device, "SPOFF", nullptr, kCommandTimeoutMs, false);
            if (!command(device, "SPON")) {
                std::fprintf(stderr, "%s SPON failed\n", device.port.c_str());
                pass = false;
                break;
            }
        }
        if (stress_mode) {
            pass = run_stress(device, random, flash_data);
            command(device, "SPOFF");
            break;
        }
        if (!sram_only) {
            if (!program_flash(device, flash_data)) {
                std::fprintf(stderr, "%s flash program failed\n", device.port.c_str());
                pass = false;
                break;
            }
            for (int iteration = 1; iteration <= kFlashReadLoops; iteration++) {
                std::vector<uint8_t> actual(kFlashSize);
                if (!read_flash(device, actual) || actual != flash_data) {
                    std::fprintf(stderr, "%s flash verify failed at iteration %d\n", device.port.c_str(), iteration);
                    pass = false;
                    break;
                }
                std::printf("  %s flash verify %d/%d PASS\r", device.port.c_str(), iteration, kFlashReadLoops);
            }
            std::printf("\n");
            if (!pass) break;
        }
        for (int iteration = 1; iteration <= kSramLoops; iteration++) {
            if (!sram_cycle(device, random, iteration)) {
                pass = false;
                break;
            }
            std::printf("  %s SRAM %d/%d PASS\r", device.port.c_str(), iteration, kSramLoops);
        }
        std::printf("\n");
        command(device, "SPOFF");
        if (!pass) break;
    }
    write_report(devices, pass, seed);
    for (Device& device : devices) if (device.handle != INVALID_HANDLE_VALUE) CloseHandle(device.handle);
    return pass ? 0 : 1;
}
