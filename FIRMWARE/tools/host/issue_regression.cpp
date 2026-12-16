// Windows-only, one-issue-at-a-time regression harness. No firmware changes.
// Sources: patch#15/HANDOVER.md sections 4-1/4-2 and GitHub open issues #4-#14
// https://github.com/v9938/MSXPLAYer_GameAdapter/issues/<number> (2026-12-13).
// Default is a plan only. --run is for the parent/operator, never the author.
// KOEI mode uses RMSET,FFFF (no mapper writes). No Flash erase/program commands.
// #7 timeout stops HOST observation, NOT the device script: probe reset required.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <setupapi.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <stdexcept>
#include <string>
#include <vector>

using Bytes = std::vector<unsigned char>;
using Clock = std::chrono::steady_clock;

namespace {
struct Options {
    int issue = 0;
    std::string com, phase = "before", out, cartridge = "koei";
    unsigned timeout = 1500;
    bool run = false, fixtureWrites = false;
};

const char* before(int issue) {
    switch (issue) {
    case 4: return "RMRD,FF,1 streams beyond 1024 bytes without completion (uint8 wrap).";
    case 5: return "BRCV,0,10000 and BRCV,8000,8000 return FAIL; below-boundary control succeeds.";
    case 6: return "BCLR,F000,2000,FF returns OK but seeded F000..FFFF remains 5A.";
    case 7: return "64 KiB NOP buffer with no End/Abort: BSCR,0,1 never completes. PROBE RESET REQUIRED.";
    case 8: return "Abort at 8000 is not executed: BSCR,8000,1 returns OK; BSCR,10000,1 executes truncated address 0.";
    case 9: return "LSCR,10000/10001 then HINF shows SCRLOOP,0 / SCRLOOP,1 (decimal).";
    case 10: return "RMSET,FFFF,4000,401 + RMRD,0,2 sends 4096 payload bytes, not 2050.";
    case 11: return "On dedicated powered fixture: SMWR,1000,1FF returns OK (FF written); IOWR,80,100 returns OK (00 written).";
    case 12: return "SDMP/MDMP crossing FFFF invisibly reads wrapped addresses; text alone cannot prove bus accesses.";
    case 13: return "RMSET,FFFF,4000,0 returns OK; RMRD,0,1 completes with zero payload.";
    default: return "";
    }
}
const char* after(int issue) {
    switch (issue) {
    case 4: return "RMRD,FF,1 completes with exactly 1024 payload bytes + OK; FF bank no wrap. Mapper content needs separate fixture.";
    case 5: return "Both boundary BRCV return OK and exact BSND readback equals generated pattern.";
    case 6: return "F000..FFFF all FF; byte EFFF remains 5A. In-range control also succeeds.";
    case 7: return "BSCR,0,1 completes with OK at buffer end within short timeout; ordinary End control still OK.";
    case 8: return "BSCR,8000,1 executes Abort and returns FAIL; BSCR,10000,1 rejects out-of-range with FAIL.";
    case 9: return "HINF shows SCRLOOP,65536 / SCRLOOP,65537, or LSCR explicitly rejects with FAIL. Normal FFFF remains 65535.";
    case 10: return "Exactly 2050 payload bytes + OK; aligned 400-byte banks and one 401-byte bank remain correct.";
    case 11: return "Invalid data returns FAIL with NO bus write; normal FF/00 writes remain OK on dedicated fixture. Observe bus.";
    case 12: return "Clamp to FFFF (recommended) or FAIL; no out-of-range/wrapped reads. Confirm with logic analyzer/probe, not text alone.";
    case 13: return "RMSET zero size returns FAIL; positive-size RMSET and RMRD remain OK. Do not RMRD after rejected setting.";
    default: return "";
    }
}

void plan(const Options& o) {
    std::printf("ISSUE #%d phase=%s COM=%s cartridge=%s timeout=%u ms\nBEFORE: %s\nAFTER:  %s\n",
        o.issue, o.phase.c_str(), o.com.c_str(), o.cartridge.c_str(), o.timeout, before(o.issue), after(o.issue));
    std::puts("One issue per invocation. Record firmware commit externally; HVER/HINF are captured before testing.\n"
        "No automatic recovery, reopen, break, LF padding, SPON/SPOFF, reset, or Flash operations.\n"
        "Operator powers the slot beforehand ONLY for #4/#10/#12/#13 and dedicated #11 fixture.\n"
        "Buffer-only #5/#6/#7/#8/#9 need no slot power. Use a freshly reset device with responses enabled.\n"
        "All mapper tests use FFFF selector: NO cartridge writes; KOEI bank identity is NOT verified.\n"
        "A timeout/transport error stops all further sends; operator/probe owns recovery.");
    if (o.issue == 7) std::puts("WARNING: before #7 intentionally hangs Core1. Host exits <= short timeout; PROBE RESET before any next test.");
    if (o.issue == 11) std::puts("#11 default is PROCEDURE ONLY: remove KOEI/Flash cartridge, connect approved sacrificial memory+IO fixture,\n"
        "power it manually, observe /WR + address/data. --cartridge fixture --fixture-writes explicitly enables fixed test writes.\n"
        "Do not use a valuable cassette; bus write rejection cannot be established from FAIL alone.");
    if (o.issue == 12) std::puts("#12 remains INCONCLUSIVE from serial alone. Capture /SLTSL,/M1,/RD,A0..A15 with logic analyzer.\n"
        "Run SDMP,FFF0,10 and MDMP,FFF0,10 controls then crossing FFF0,20 and partial FFF8,10.\n"
        "Before: second row performs hidden reads at 0000..000F (partial case 0000..0007).\n"
        "After clamp: only FFF0..FFFF / FFF8..FFFF cycles (display may reread for ASCII), or FAIL with no reads.\n"
        "Issue alternative SDMP,0,10001 is intentionally not automated: large log and unnecessary bus cycles.");
}

// Same VID/PID and DCB settings as mga_stall_repro.cpp; reject unrelated COM ports.
bool isMgaPort(const std::string& port) {
    constexpr GUID guid = {0x86E0D1E0,0x8089,0x11D0,{0x9C,0xE4,0x08,0x00,0x3E,0x30,0x1F,0x73}};
    std::wstring want(port.begin(), port.end());
    auto upper = [](std::wstring& s) { std::transform(s.begin(),s.end(),s.begin(),[](wchar_t c){return static_cast<wchar_t>(std::towupper(c));}); };
    upper(want);
    HDEVINFO set = SetupDiGetClassDevsW(&guid,nullptr,nullptr,DIGCF_PRESENT|DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return false;
    bool found = false;
    SP_DEVINFO_DATA info{}; info.cbSize = sizeof(info);
    for (DWORD i=0; !found && SetupDiEnumDeviceInfo(set,i,&info); ++i) {
        DWORD size = 0;
        SetupDiGetDeviceRegistryPropertyW(set,&info,SPDRP_HARDWAREID,nullptr,nullptr,0,&size);
        if (!size) continue;
        std::wstring ids(size/sizeof(wchar_t)+2,L'\0');
        if (!SetupDiGetDeviceRegistryPropertyW(set,&info,SPDRP_HARDWAREID,nullptr,reinterpret_cast<BYTE*>(ids.data()),size,nullptr)) continue;
        bool mga = false;
        for (const wchar_t* p=ids.c_str(); *p; p+=wcslen(p)+1) {
            std::wstring id(p); upper(id);
            if (id.find(L"VID_0B49&PID_26D2")!=std::wstring::npos) mga=true;
        }
        if (!mga) continue;
        HKEY key=SetupDiOpenDevRegKey(set,&info,DICS_FLAG_GLOBAL,0,DIREG_DEV,KEY_READ);
        if (key==INVALID_HANDLE_VALUE) continue;
        wchar_t name[64]{}; DWORD len=sizeof(name)-sizeof(wchar_t), type=0;
        if (RegQueryValueExW(key,L"PortName",nullptr,&type,reinterpret_cast<BYTE*>(name),&len)==ERROR_SUCCESS && type==REG_SZ) {
            std::wstring n(name); upper(n); found=(n==want);
        }
        RegCloseKey(key);
    }
    SetupDiDestroyDeviceInfoList(set);
    return found;
}

class File {
    HANDLE h_ = INVALID_HANDLE_VALUE;
public:
    explicit File(const std::string& path) {
        h_=CreateFileA(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (h_==INVALID_HANDLE_VALUE) throw std::runtime_error("cannot create new log: "+path);
    }
    ~File() { if(h_!=INVALID_HANDLE_VALUE) CloseHandle(h_); }
    void put(const void* p, size_t size) {
        DWORD n=0;
        if (!WriteFile(h_,p,static_cast<DWORD>(size),&n,nullptr) || n!=size) throw std::runtime_error("log write failed; stop test");
    }
    void text(const std::string& s) { put(s.data(),s.size()); }
};

class Port {
    HANDLE h_ = INVALID_HANDLE_VALUE;
public:
    explicit Port(const std::string& name) {
        h_=CreateFileA(("\\\\.\\"+name).c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
        if(h_==INVALID_HANDLE_VALUE) throw std::runtime_error("cannot open COM");
        DCB d{}; d.DCBlength=sizeof(d);
        bool ok=GetCommState(h_,&d)!=0;
        d.BaudRate=CBR_115200; d.ByteSize=8; d.Parity=NOPARITY; d.StopBits=ONESTOPBIT;
        d.fBinary=TRUE; d.fParity=FALSE; d.fOutxCtsFlow=FALSE; d.fOutxDsrFlow=FALSE;
        d.fDtrControl=DTR_CONTROL_ENABLE; d.fRtsControl=RTS_CONTROL_ENABLE;
        d.fDsrSensitivity=FALSE; d.fOutX=FALSE; d.fInX=FALSE; d.fErrorChar=FALSE;
        d.fNull=FALSE; d.fAbortOnError=FALSE;
        COMMTIMEOUTS t{}; t.ReadIntervalTimeout=MAXDWORD;
        t.ReadTotalTimeoutMultiplier=MAXDWORD; t.ReadTotalTimeoutConstant=10;
        t.WriteTotalTimeoutConstant=1000;
        ok=ok && SetCommState(h_,&d) && SetCommTimeouts(h_,&t);
        if(!ok) {CloseHandle(h_);h_=INVALID_HANDLE_VALUE;throw std::runtime_error("COM configuration failed");}
        // Do not purge: preserve unsolicited bytes as evidence instead of silently discarding.
    }
    ~Port() { if(h_!=INVALID_HANDLE_VALUE) CloseHandle(h_); }
    DWORD write(const void* data, DWORD size, DWORD& error) {
        DWORD n=0;
        error=0;
        if(!WriteFile(h_,data,size,&n,nullptr)) error=GetLastError();
        return n;
    }
    DWORD read(void* data, DWORD size) {
        DWORD n=0;
        if(!ReadFile(h_,data,size,&n,nullptr)) throw std::runtime_error("COM read error "+std::to_string(GetLastError()));
        return n;
    }
};

std::string terminal(const Bytes& b) {
    std::string s(b.begin(),b.end());
    size_t begin=0;
    while(begin<s.size()) {
        size_t end=s.find('\n',begin); if(end==std::string::npos) break;
        std::string line=s.substr(begin,end-begin);
        if(!line.empty() && line.back()=='\r') line.pop_back();
        if(line=="OK" || line=="FAIL" || line=="Bad Parameter" || line=="Unknow Error" ||
           line.rfind("Unknown command:",0)==0 || line.rfind("Buffer full!",0)==0) return line;
        begin=end+1;
    }
    return "";
}

struct Response { Bytes raw; std::string status; bool quiet=false; };
class Test {
    const Options& o_;
    File log_;
    Port port_;
    unsigned seq_=0;
    void note(const std::string& s) { std::printf("%s\n",s.c_str()); log_.text(s+"\n"); }
    std::string path(const char* direction) {
        char suffix[64]; std::snprintf(suffix,sizeof(suffix),".%03u.%s.bin",seq_,direction);
        return o_.out+suffix;
    }
    void send(const Bytes& bytes) {
        File tx(path("tx"));
        // File contains precisely the successfully sent prefix, not an assumed request.
        DWORD error=0;
        DWORD n=port_.write(bytes.data(),static_cast<DWORD>(bytes.size()),error);
        tx.put(bytes.data(),n);
        note("TX requested="+std::to_string(bytes.size())+" actual="+std::to_string(n)+" win32_error="+std::to_string(error));
        if(error) throw std::runtime_error("COM write failed; successfully sent prefix recorded; no further sends");
        if(n!=bytes.size()) throw std::runtime_error("short TX; no further sends (probe reset may be needed)");
    }
    Response receive(unsigned timeout, bool binary, bool optional=false) {
        Response r;
        File rx(path("rx"));
        auto start=Clock::now(), last=start;
        const auto deadline=start+std::chrono::milliseconds(timeout);
        while(Clock::now()<deadline) {
            unsigned char buf[4096];
            DWORD n=port_.read(buf,binary?sizeof(buf):1);
            if(n) {
                rx.put(buf,n); r.raw.insert(r.raw.end(),buf,buf+n); last=Clock::now();
                if(r.raw.size()>=4*1024*1024) break;
                if(!binary && !terminal(r.raw).empty()) {r.status=terminal(r.raw);break;}
            } else if(binary && !r.raw.empty() && Clock::now()-last>=std::chrono::milliseconds(250)) {r.quiet=true;break;}
        }
        note("RX raw_bytes="+std::to_string(r.raw.size())+" elapsed_ms="+
            std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start).count())+
            " quiet="+(r.quiet?"yes":"no")+" terminal="+(r.status.empty()?"none":r.status));
        if(!binary && !r.raw.empty()) {
            std::string escaped;
            for(auto c:r.raw) {
                if(c=='\n') escaped+="\\n";
                else if(c=='\r') escaped+="\\r";
                else if(c>=32 && c<127) escaped+=static_cast<char>(c);
                else {char h[8];std::snprintf(h,sizeof(h),"\\x%02X",c);escaped+=h;}
            }
            note("RESPONSE "+escaped);
        }
        if(!binary && r.status.empty() && !optional) {
            note("RESULT INCONCLUSIVE timeout: could be firmware loop or transport. No further sends.");
            if(o_.issue==7) note("#7 BEFORE signature: no BSCR completion. AFTER expected OK. PROBE RESET REQUIRED; host timeout does not stop Core1.");
            throw std::runtime_error("response timeout; no recovery sent; probe reset may be required");
        }
        return r;
    }
public:
    explicit Test(const Options& o):o_(o),log_(o.out+".log"),port_(o.com) {
        note("ISSUE="+std::to_string(o.issue)+" phase="+o.phase+" cartridge="+o.cartridge+" COM="+o.com);
        note(std::string("BEFORE: ")+before(o.issue)); note(std::string("AFTER: ")+after(o.issue));
        auto initial=receive(100,true,true);
        if(!initial.raw.empty()) throw std::runtime_error("unsolicited/stale input preserved; reset and restart manually");
        require("HVER"); require("HINF");
    }
    Response command(const std::string& cmd, bool binary=false) {
        ++seq_; note("COMMAND "+cmd);
        const std::string line=cmd+"\n"; send(Bytes(line.begin(),line.end()));
        return receive(o_.timeout,binary);
    }
    void require(const std::string& cmd) {
        if(command(cmd).status!="OK") throw std::runtime_error("setup/control failed: "+cmd);
    }
    Response upload(unsigned address, const Bytes& body) {
        char head[64];std::snprintf(head,sizeof(head),"BRCV,%X,%X\n",address,static_cast<unsigned>(body.size()));
        ++seq_;note(std::string("COMMAND ")+head);
        send(Bytes(head,head+std::strlen(head)));
        // Invalid BRCV replies before consuming data. Do not feed binary into its command parser.
        auto early=receive(250,false,true);
        if(!early.status.empty()) {note("BRCV rejected before payload; body NOT sent");return early;}
        if(!early.raw.empty()) throw std::runtime_error("partial unexpected BRCV reply; no payload sent");
        ++seq_;note("BRCV BODY bytes="+std::to_string(body.size()));send(body);
        return receive(o_.timeout,false);
    }
    Bytes payload(Response r, size_t expected) {
        // Never scan binary for OK: only a trailing status after an observed quiet interval.
        // Unframed protocol remains ambiguous if a halted ROM payload itself ends with OK.
        const char* tails[]={"OK\r\n","OK\n"};
        for(auto tail:tails) {
            size_t n=std::strlen(tail);
            if(r.quiet && r.raw.size()>=n && std::equal(tail,tail+n,r.raw.end()-n)) {
                r.raw.resize(r.raw.size()-n);
                note("PAYLOAD bytes="+std::to_string(r.raw.size())+" expected="+std::to_string(expected)+" trailing=OK (unframed)");
                return r.raw;
            }
        }
        note("PAYLOAD unframed/incomplete; raw bytes recorded, no reliable completion status");
        throw std::runtime_error("binary incomplete/streaming; stop all sends; manual/probe reset needed");
    }
    void compare(bool beforeMatch, bool afterMatch, const std::string& detail) {
        note("OBSERVED "+detail);
        note("MATCH before="+std::string(beforeMatch?"yes":"no")+" after="+(afterMatch?"yes":"no")+
            "; selected_phase="+o_.phase+" (evidence only, not a claim of hardware fix)");
    }
    void execute() {
        switch(o_.issue) {
        case 4: {
            require("RMSET,FFFF,4000,400");
            auto control=payload(command("RMRD,0,1,1",true),1024);
            if(control.size()!=1024) throw std::runtime_error("RMRD control byte count wrong");
            auto r=command("RMRD,FF,1,1",true);
            if(!r.quiet) {
                compare(r.raw.size()>1024,false,"non-quiescent FF-bank stream raw_bytes="+std::to_string(r.raw.size())+"; timeout is not alone proof of #4");
                throw std::runtime_error("FF stream stopped on host only; no more sends; probe reset required");
            }
            auto b=payload(r,1024);compare(false,b.size()==1024,"FF bank payload="+std::to_string(b.size()));
            break;
        }
        case 5: {
            Bytes control(16,0x5A);
            if(upload(0,control).status!="OK") throw std::runtime_error("BRCV control failed");
            if(payload(command("BSND,0,10",true),16)!=control) throw std::runtime_error("BRCV/BSND control mismatch");
            for(unsigned start:{0u,0x8000u}) {
                Bytes b(0x10000-start);
                for(size_t i=0;i<b.size();++i) b[i]=static_cast<unsigned char>((i*37+0x53)&255);
                auto r=upload(start,b);
                bool exact=false;
                if(r.status=="OK") {
                    char cmd[64];std::snprintf(cmd,sizeof(cmd),"BSND,%X,%X",start,static_cast<unsigned>(b.size()));
                    exact=payload(command(cmd,true),b.size())==b;
                }
                compare(r.status=="FAIL",r.status=="OK" && exact,"boundary start="+std::to_string(start)+" status="+r.status+" exact_readback="+(exact?"yes":"no"));
            }
            break;
        }
        case 6: {
            require("BCLR,0,10000,5A");require("BCLR,100,10,FF");
            auto ctrl=payload(command("BSND,100,10",true),16);
            if(ctrl!=Bytes(16,0xFF)) throw std::runtime_error("in-range BCLR control failed");
            require("BCLR,F000,2000,FF");
            auto b=payload(command("BSND,EFFF,1001",true),4097);
            bool guard=b.size()==4097 && b.front()==0x5A;
            bool old=guard && std::all_of(b.begin()+1,b.end(),[](auto c){return c==0x5A;});
            bool fixed=guard && std::all_of(b.begin()+1,b.end(),[](auto c){return c==0xFF;});
            compare(old,fixed,"BCLR guard="+std::string(guard?"intact":"wrong")+" bytes="+std::to_string(b.size()));break;
        }
        case 7: {
            if(upload(0,Bytes{0xFF,0,0,0}).status!="OK") throw std::runtime_error("End upload failed");
            require("BSCR,0,1");
            // BCLR fills whole RAM from zero, avoiding the independent #5 boundary upload bug.
            require("BCLR,0,10000,0");
            auto r=command("BSCR,0,1");compare(false,r.status=="OK","NOP buffer completion="+r.status);break;
        }
        case 8: {
            if(upload(0,Bytes{0xFF,0,0,0}).status!="OK" || upload(0x8000,Bytes{0xFE,0,0,0}).status!="OK") throw std::runtime_error("script upload failed");
            require("BSCR,0,1");
            auto r=command("BSCR,8000,1");compare(r.status=="OK",r.status=="FAIL","Abort at 8000="+r.status);
            r=command("BSCR,10000,1");compare(r.status=="OK",r.status=="FAIL","out-of-range BSCR="+r.status);break;
        }
        case 9: {
            require("LSCR,FFFF");
            auto c=command("HINF");std::string text(c.raw.begin(),c.raw.end());
            if(text.find("SCRLOOP,65535\n")==std::string::npos && text.find("SCRLOOP,65535\r\n")==std::string::npos) throw std::runtime_error("LSCR control not observed in HINF");
            for(const auto& v:std::vector<std::string>{"10000","10001"}) {
                auto r=command("LSCR,"+v);
                if(r.status=="FAIL") {compare(false,true,"explicit LSCR rejection; alternative policy, not wide-type acceptance");continue;}
                if(r.status!="OK") throw std::runtime_error("unexpected LSCR reply");
                auto h=command("HINF");text.assign(h.raw.begin(),h.raw.end());
                std::string old=v=="10000"?"0":"1", wide=v=="10000"?"65536":"65537";
                auto has=[&](const std::string& n){return text.find("SCRLOOP,"+n+"\n")!=std::string::npos || text.find("SCRLOOP,"+n+"\r\n")!=std::string::npos;};
                compare(has(old),has(wide),"LSCR,"+v+" readback via HINF; script loop behavior not inferred");
            }
            // The independent uint16 loopCount can still wrap: HINF proves storage only.
            require("LSCR");break;
        }
        case 10: {
            require("RMSET,FFFF,4000,400");
            if(payload(command("RMRD,0,2,1",true),2048).size()!=2048) throw std::runtime_error("aligned control wrong");
            require("RMSET,FFFF,4000,401");
            if(payload(command("RMRD,0,1,1",true),1025).size()!=1025) throw std::runtime_error("single bank control wrong");
            auto b=payload(command("RMRD,0,2,1",true),2050);
            compare(b.size()==4096,b.size()==2050,"unaligned two-bank payload="+std::to_string(b.size()));break;
        }
        case 11: {
            require("SMWR,1000,FF,1");require("IOWR,80,0");
            auto m=command("SMWR,1000,1FF,1"), io=command("IOWR,80,100");
            compare(m.status=="OK" && io.status=="OK",m.status=="FAIL" && io.status=="FAIL",
                "SMWR="+m.status+" IOWR="+io.status+"; NEED analyzer proof of invalid-data NO-WRITE, cannot infer from status");break;
        }
        case 12: {
            require("SDMP,FFF0,10,1");require("MDMP,FFF0,10,1");
            command("SDMP,FFF0,20,1");command("MDMP,FFF0,20,1");
            command("SDMP,FFF8,10,1");command("MDMP,FFF8,10,1");
            note("RESULT INCONCLUSIVE: serial text captured; compare analyzer bus cycles to printed #12 procedure.");break;
        }
        case 13: {
            require("RMSET,FFFF,4000,400");
            if(payload(command("RMRD,0,1,1",true),1024).size()!=1024) throw std::runtime_error("positive size control wrong");
            auto r=command("RMSET,FFFF,4000,0");
            compare(r.status=="OK",r.status=="FAIL","zero bank size RMSET="+r.status);
            if(r.status=="OK") {
                auto b=payload(command("RMRD,0,1,1",true),0);compare(b.empty(),false,"accepted zero-size RMRD payload="+std::to_string(b.size()));
            }
            break;
        }
        }
        note("Capture complete. Compare before/after logs on the SAME board and cassette; no fix claimed by harness.");
    }
};
} // namespace

int main(int argc,char** argv) {
    Options o;
    try {
        for(int i=1;i<argc;++i) {
            std::string arg=argv[i];
            auto value=[&](){if(++i>=argc) throw std::runtime_error("missing value for "+arg);return std::string(argv[i]);};
            if(arg=="--issue") o.issue=std::stoi(value());
            else if(arg=="--com") o.com=value();
            else if(arg=="--phase") o.phase=value();
            else if(arg=="--out") o.out=value();
            else if(arg=="--cartridge") o.cartridge=value();
            else if(arg=="--timeout-ms") o.timeout=static_cast<unsigned>(std::stoul(value()));
            else if(arg=="--run") o.run=true;
            else if(arg=="--fixture-writes") o.fixtureWrites=true;
            else if(arg=="--self-test") {
                auto bytes=[](const std::string& s){return Bytes(s.begin(),s.end());};
                if(terminal(bytes("OK\n"))!="OK" || terminal(bytes("FAIL\r\n"))!="FAIL" ||
                   !terminal(bytes("OK")).empty() || terminal(bytes("SCRLOOP,65537\nOK\n"))!="OK" ||
                   !terminal(bytes("NOTOK\n")).empty()) throw std::runtime_error("offline parser self-test failed");
                for(int issue=4;issue<=13;++issue) if(!*before(issue) || !*after(issue)) throw std::runtime_error("missing issue expectation");
                std::puts("Offline self-test PASS: status parser and all ten issue expectations; NO COM opened.");return 0;
            }
            else if(arg=="--help") {
                std::puts("issue_regression --issue 4..13 [--com COMx] [--phase before|after] [--out new-prefix]\n"
                    "  [--timeout-ms 500..3000] [--run] [--cartridge koei|fixture] [--fixture-writes]\n"
                    "Without --run: procedure only, NO COM open. #11 needs fixture + fixture-writes.\n"
                    "Output: unique-prefix.log and step.NNN.tx/rx.bin, CREATE_NEW, no overwrites.\n"
                    "Exit 0=capture/plan complete, 2=argument/safety/transport/timeout; not a fix verdict.\n"
                    "--self-test: offline parser/expectation checks, NO COM open.\n"
                    "#12 serial-only is always inconclusive. #7 must use <=1500 ms and manual probe reset on timeout.");return 0;
            } else throw std::runtime_error("unknown argument: "+arg);
        }
        if(o.issue<4 || o.issue>13 || (o.phase!="before" && o.phase!="after") ||
           (o.cartridge!="koei" && o.cartridge!="fixture") || o.timeout<500 || o.timeout>3000 ||
           (o.issue==7 && o.timeout>1500) || (o.fixtureWrites && (o.issue!=11 || o.cartridge!="fixture")))
            throw std::runtime_error("invalid options; see --help");
        plan(o);
        if(!o.run) return 0;
        if(o.issue==11 && (!o.fixtureWrites || o.cartridge!="fixture")) {
            std::puts("PROCEDURE ONLY: #11 write fixture not explicitly approved; NO COM opened.");return 0;
        }
        if(o.com.size()<4 || o.com.substr(0,3)!="COM" ||
           !std::all_of(o.com.begin()+3,o.com.end(),[](char c){return c>='0' && c<='9';}))
            throw std::runtime_error("--com COMx required; no auto discovery/open");
        if(!isMgaPort(o.com)) throw std::runtime_error("not MGA VID:PID 0B49:26D2; nothing sent");
        if(o.out.empty()) {
            SYSTEMTIME t{};GetSystemTime(&t);char prefix[160];
            std::snprintf(prefix,sizeof(prefix),"issue_%d_%s_%04u%02u%02uT%02u%02u%02u_%lu",o.issue,o.phase.c_str(),
                t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,GetCurrentProcessId());o.out=prefix;
        }
        std::printf("LOG PREFIX %s\n",o.out.c_str());
        Test test(o);test.execute();return 0;
    } catch(const std::exception& e) {
        std::fprintf(stderr,"STOP: %s\nNo further commands or recovery sent. Timeout is not proof of a specific issue.\n",e.what());
        if(o.issue==7) std::fprintf(stderr,"#7: PROBE RESET REQUIRED if NOP script timed out; host timeout does not stop Core1.\n");
        return 2;
    }
}
