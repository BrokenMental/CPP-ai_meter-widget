#pragma once
#include <psapi.h>
#include <tlhelp32.h>
#include <winternl.h>
#include <deque>

namespace {
enum class MemoryScope {Off,Widget,AI,PC};
struct MemoryReading {
    ULONGLONG bytes=0,total=0;
    bool approximate=false;
    double ratio() const {return total?100.0*bytes/total:0;}
};
constexpr ULONGLONG MiB=1024*1024,GiB=1024*MiB;
constexpr int memoryRowHeight=20;
MemoryScope memoryScope=MemoryScope::Widget;
bool memoryPercent=false;
MemoryReading memory;
using MemoryLevels=std::array<std::array<unsigned,3>,3>;
constexpr MemoryLevels defaultLevels={{{50,100,200},{2,4,8},{60,80,90}}};
MemoryLevels memoryLevels=defaultLevels;
wstring formatLevels(const MemoryLevels& levels) {
    wstring text;
    for(auto& row:levels) for(auto n:row) {
        if(!text.empty()) text+=L',';
        text+=to_wstring(n);
    }
    return text;
}
bool readMemoryLevels(const wstring& line) {
    constexpr std::wstring_view key=L"memoryLevels=";
    if(line.compare(0,key.size(),key)!=0 || line.size()>key.size()+53) return false;
    auto fields=split(line.substr(key.size()),L',');
    MemoryLevels parsed{};
    if(fields.size()!=9) return false;
    for(size_t i=0;i<fields.size();++i) {
        auto& s=fields[i];
        if(s.empty() || s.size()>5 || s.find_first_not_of(L"0123456789")!=s.npos) return false;
        auto n=unsigned(std::wcstoul(s.c_str(),nullptr,10));
        auto& row=parsed[i/3];
        if(!n || (i>=6 && n>100) || (i%3 && row[i%3-1]>=n)) return false;
        row[i%3]=n;
    }
    memoryLevels=parsed;
    return true;
}
int rawMemoryLevel() {
    if(!memory.total || memoryScope==MemoryScope::Off) return 0;
    auto& row=memoryLevels[int(memoryScope)-1];
    auto value=memoryScope==MemoryScope::PC?memory.ratio():
        double(memory.bytes)/(memoryScope==MemoryScope::Widget?MiB:GiB);
    return int(std::upper_bound(row.begin(),row.end(),value)-row.begin());
}
unsigned memoryDelay=0;
struct MemoryHold {
    std::array<std::optional<ULONGLONG>,3> since{};
    ULONGLONG last=0;
    int level=0;
    void update(int raw,unsigned delay,ULONGLONG now) {
        if(now-last>8000) since={};
        last=now;
        level=0;
        for(int i=0;i<3;++i) {
            if(i>=raw) since[i].reset();
            else {
                if(!since[i]) since[i]=now;
                if(now-*since[i]>=delay*1000ULL) level=i+1;
            }
        }
    }
} memoryHold;
int memoryLevel() {return memoryDelay?memoryHold.level:rawMemoryLevel();}
ULONGLONG memoryAxis() {
    if(memoryPercent || memoryScope==MemoryScope::PC || !memory.total) return memory.total;
    auto axis=memoryScope==MemoryScope::Widget?100*MiB:4*GiB;
    while(axis<memory.bytes && axis<=memory.total/2) axis*=2;
    return axis<memory.bytes?memory.total:min(axis,memory.total);
}
constexpr const wchar_t* memoryKeys[]={L"memory=off",L"memory=widget",L"memory=ai",L"memory=pc"};
bool readMemoryOption(const wstring& line) {
    if(line.rfind(L"memoryDelay=",0)==0) {
        for(unsigned n:{0,10,30,60}) if(line==L"memoryDelay="+to_wstring(n)) {
            memoryDelay=n;
            return true;
        }
        return false;
    }
    for(size_t i=0;i<std::size(memoryKeys);i++)
        if(line==memoryKeys[i]) {memoryScope=MemoryScope(i);return true;}
    if(line!=L"memoryUnit=percent" && line!=L"memoryUnit=size") return false;
    memoryPercent=line==L"memoryUnit=percent";
    return true;
}
enum Series {WidgetRam,AllAI,Physical,CodexRam,ClaudeRam,AgyRam,CopilotRam,SeriesCount};
constexpr const wchar_t* seriesNames[]={L"위젯",L"AI 전체",L"PC 전체",L"Codex",L"Claude",L"Antigravity",L"Copilot"};
Series memoryGroup(const wchar_t* name,bool includeAI) {
    if(!_wcsicmp(name,L"AiMeterWidget.Forms.exe")) return WidgetRam;
    if(includeAI) {
        for(auto exe:{L"codex.exe",L"codex-code-mode-host.exe",L"codex-voice-host.exe",L"codex-command-runner.exe"})
            if(!_wcsicmp(name,exe)) return CodexRam;
        if(!_wcsicmp(name,L"claude.exe") || !_wcsicmp(name,L"Claude Desktop.exe")) return ClaudeRam;
        if(!_wcsicmp(name,L"agy.exe") || !_wcsicmp(name,L"Antigravity.exe")) return AgyRam;
        if(!_wcsicmp(name,L"copilot.exe")) return CopilotRam;
    }
    return SeriesCount;
}

// Inspect only the launcher and entry point. A package mentioned later in a
// prompt, a preload option, or another script's arguments is not a CLI.
Series nodeEntryGroup(std::wstring_view command) {
    using View=std::wstring_view;
    auto token=[&]() -> View {
        auto first=command.find_first_not_of(L" \t");
        if(first==View::npos) return {};
        command.remove_prefix(first);
        bool quoted=command.front()==L'"';
        if(quoted) command.remove_prefix(1);
        auto end=quoted?command.find(L'"'):command.find_first_of(L" \t");
        if(quoted && end==View::npos) return {};
        auto word=command.substr(0,end);
        command.remove_prefix(word.size()+quoted);
        if(!command.empty() && command.front()!=L' ' && command.front()!=L'\t') return {};
        return word;
    };
    auto exe=token();
    if(exe.empty()) return SeriesCount;
    exe.remove_prefix(exe.find_last_of(L"\\/")+1);
    auto matches=[](View text,View pattern) {
        if(text.size()!=pattern.size()) return false;
        for(size_t i=0;i<text.size();++i) {
            auto c=text[i];
            if(c>=L'A' && c<=L'Z') c+=L'a'-L'A';
            if((c==L'/'?L'\\':c)!=pattern[i]) return false;
        }
        return true;
    };
    if(!matches(exe,L"node") && !matches(exe,L"node.exe")) return SeriesCount;
    auto file=token();
    if(file==L"--") file=token();
    if(file.empty() || file.front()==L'-' || file.find_first_of(L"\"\r\n")!=View::npos) return SeriesCount;
    auto entry=[&](View suffix) {
        if(file.size()<suffix.size()) return false;
        auto start=file.size()-suffix.size();
        return (!start || file[start-1]==L'\\' || file[start-1]==L'/') && matches(file.substr(start),suffix);
    };
    if(entry(L"node_modules\\@anthropic-ai\\claude-code\\cli.js")) return ClaudeRam;
    if(entry(L"node_modules\\@openai\\codex\\bin\\codex.js")) return CodexRam;
    if(entry(L"node_modules\\@github\\copilot\\npm-loader.js") ||
       entry(L"node_modules\\@github\\copilot\\index.js")) return CopilotRam;
    return SeriesCount;
}

// ProcessCommandLineInformation is optional. Never fall back to reading a
// remote PEB or asking for more than PROCESS_QUERY_LIMITED_INFORMATION.
std::optional<Series> queryNodeEntry(HANDLE process) {
    using Query=NTSTATUS (NTAPI*)(HANDLE,PROCESSINFOCLASS,PVOID,ULONG,PULONG);
    static auto query=reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"),"NtQueryInformationProcess"));
    if(!query) return {};
    constexpr auto commandLine=static_cast<PROCESSINFOCLASS>(60);
    ULONG size=0;
    query(process,commandLine,nullptr,0,&size);
    if(size<sizeof(UNICODE_STRING) || size>sizeof(UNICODE_STRING)+65536) return {};
    auto data=static_cast<UNICODE_STRING*>(HeapAlloc(GetProcessHeap(),0,size));
    if(!data) return {};
    std::optional<Series> group;
    ULONG written=0;
    if(query(process,commandLine,data,size,&written)>=0 && written>=sizeof(*data) && written<=size) {
        auto offset=uintptr_t(data->Buffer)-uintptr_t(data);
        if(offset>=sizeof(*data) && offset<=written && offset%sizeof(wchar_t)==0 &&
           data->Length && data->Length%sizeof(wchar_t)==0 && data->Length<=written-offset)
            group=nodeEntryGroup({data->Buffer,data->Length/sizeof(wchar_t)});
    }
    SecureZeroMemory(data,size);
    HeapFree(GetProcessHeap(),0,data);
    return group;
}

struct NodeCache {
    struct Item {FILETIME created;Series group;};
    std::map<DWORD,Item> items;
    std::optional<Series> lookup(DWORD pid,FILETIME created) const {
        auto it=items.find(pid);
        if(it==items.end() || CompareFileTime(&it->second.created,&created)) return {};
        return it->second.group;
    }
    std::optional<Series> identify(DWORD pid,HANDLE process,const NodeCache& previous) {
        FILETIME created,exit,kernel,user;
        if(!GetProcessTimes(process,&created,&exit,&kernel,&user)) return {};
        auto group=previous.lookup(pid,created);
        if(!group) group=queryNodeEntry(process);
        if(group) items.emplace(pid,Item{created,*group});
        return group;
    }
} nodeCache;
constexpr ULONGLONG missingBytes=~0ULL;
struct MemorySample {
    ULONGLONG at=0;
    std::array<ULONGLONG,SeriesCount> bytes{};
    bool approximate=false;
    MemorySample() {bytes.fill(missingBytes);}
};
constexpr ULONGLONG sampleMs=5000,historyMs=3600000;
std::deque<MemorySample> history;
void recordMemory(const MemorySample& sample) {
    while(!history.empty() && sample.at-history.front().at>historyMs) history.pop_front();
    if(!history.empty() && history.back().at/sampleMs==sample.at/sampleMs) history.back()=sample;
    else history.push_back(sample);
}
bool addWorkingSet(MemoryReading& result,HANDLE process) {
    // PROCESS_MEMORY_COUNTERS_EX2 layout for toolchains with only EX in psapi.h.
    struct Extended {PROCESS_MEMORY_COUNTERS_EX base;SIZE_T privateSet;ULONG64 sharedCommit;};
    Extended info{};
    auto counters=reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&info);
    if(GetProcessMemoryInfo(process,counters,sizeof(info)) && info.privateSet) {
        result.bytes+=info.privateSet;
        return true;
    }
    if(!GetProcessMemoryInfo(process,counters,sizeof(PROCESS_MEMORY_COUNTERS))) return false;
    result.bytes+=counters->WorkingSetSize;
    result.approximate=true;
    return true;
}
// Keep process handles, not memory values or reusable PIDs. Older helpers
// don't signal startup, so reconcile the session once a minute as well.
struct HelperCache {
    HelperCache()=default;
    HelperCache(const HelperCache&)=delete;
    HelperCache& operator=(const HelperCache&)=delete;
    HANDLE started=nullptr;
    vector<HANDLE> processes;
    ULONGLONG refreshAt=0;
    void clear() {
        for(auto process:processes) CloseHandle(process);
        processes.clear();
        refreshAt=0;
    }
    void reset() {
        clear();
        if(started) CloseHandle(started);
        started=nullptr;
    }
    ~HelperCache() {reset();}
    bool current() {
        if(!started) started=CreateEventW(nullptr,FALSE,FALSE,L"Local\\AiMeterHelpersStarted");
        return started && WaitForSingleObject(started,0)==WAIT_TIMEOUT && GetTickCount64()<refreshAt;
    }
    void sample(MemoryReading& result) {
        for(auto it=processes.begin();it!=processes.end();) {
            auto state=WaitForSingleObject(*it,0);
            if(state==WAIT_TIMEOUT) {
                if(!addWorkingSet(result,*it)) result.approximate=true;
                ++it;
            } else {
                if(state!=WAIT_OBJECT_0) {result.approximate=true;refreshAt=0;}
                CloseHandle(*it);
                it=processes.erase(it);
            }
        }
    }
};
HelperCache helpers;
MemoryReading measureMemory(MemoryScope scope,MemorySample* detail=nullptr) {
    if(scope!=MemoryScope::Widget) helpers.reset();
    NodeCache previous;
    previous.items.swap(nodeCache.items);
    MEMORYSTATUSEX physical{};
    physical.dwLength=sizeof(physical);
    if(scope==MemoryScope::Off || !GlobalMemoryStatusEx(&physical)) return {};
    MemoryReading result{0,physical.ullTotalPhys};
    if(detail) detail->bytes[Physical]=result.total-physical.ullAvailPhys;
    if(scope==MemoryScope::PC) {
        result.bytes=result.total-physical.ullAvailPhys;
        return result;
    }
    if(!addWorkingSet(result,GetCurrentProcess())) return {};
    bool widget=scope==MemoryScope::Widget;
    if(detail && !widget) {
        detail->bytes[WidgetRam]=result.bytes;
        for(int i=CodexRam;i<SeriesCount;i++) detail->bytes[i]=0;
    }
    if(widget && helpers.current()) {
        helpers.sample(result);
        return result;
    }
    helpers.clear();
    DWORD session=0;
    if(!ProcessIdToSessionId(GetCurrentProcessId(),&session)) return {};
    auto snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE) return {};
    PROCESSENTRY32W entry{};
    entry.dwSize=sizeof(entry);
    bool cacheable=widget;
    if(Process32FirstW(snapshot,&entry)) do {
        DWORD other=0;
        auto pid=entry.th32ProcessID;
        if(pid==GetCurrentProcessId()) continue;
        auto group=memoryGroup(entry.szExeFile,!widget);
        bool node=!widget && !_wcsicmp(entry.szExeFile,L"node.exe");
        if(group==SeriesCount && !node) continue;
        if(!ProcessIdToSessionId(pid,&other)) {result.approximate=true;cacheable=false;continue;}
        if(session!=other) continue;
        auto process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|(widget?SYNCHRONIZE:0),FALSE,pid);
        if(node) {
            if(!process) {result.approximate=true;continue;}
            auto identified=nodeCache.identify(pid,process,previous);
            if(!identified) result.approximate=true;
            if(!identified || *identified==SeriesCount) {CloseHandle(process);continue;}
            group=*identified;
        }
        if(widget && process) {helpers.processes.push_back(process);continue;}
        if(widget) {
            cacheable=false;
            process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        }
        auto before=result.bytes;
        if(!process || !addWorkingSet(result,process)) result.approximate=true;
        if(detail && !widget) detail->bytes[group]+=result.bytes-before;
        if(process) CloseHandle(process);
    } while(Process32NextW(snapshot,&entry));
    if(GetLastError()!=ERROR_NO_MORE_FILES) {result.approximate=true;cacheable=false;}
    CloseHandle(snapshot);
    if(widget) {
        if(cacheable) helpers.refreshAt=GetTickCount64()+60000;
        helpers.sample(result);
    }
    return result;
}
wstring memorySize(ULONGLONG bytes) {
    wchar_t text[48];
    auto unit=bytes>=GiB?GiB:MiB;
    swprintf(text,48,L"%.1f %ls",double(bytes)/unit,unit==GiB?L"GB":L"MB");
    return text;
}
}
