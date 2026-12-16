#pragma once
#include <psapi.h>
#include <tlhelp32.h>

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
constexpr const wchar_t* memoryKeys[]={L"memory=off",L"memory=widget",L"memory=ai",L"memory=pc"};
bool readMemoryOption(const wstring& line) {
    for(size_t i=0;i<std::size(memoryKeys);i++)
        if(line==memoryKeys[i]) {memoryScope=MemoryScope(i);return true;}
    if(line!=L"memoryUnit=percent" && line!=L"memoryUnit=size") return false;
    memoryPercent=line==L"memoryUnit=percent";
    return true;
}
bool memoryProcess(const wchar_t* name,bool includeAI) {
    if(!_wcsicmp(name,L"AiMeterWidget.Forms.exe")) return true;
    if(includeAI) for(auto exe:{L"codex.exe",L"claude.exe",L"copilot.exe",L"agy.exe",
                                L"Antigravity.exe",L"Claude Desktop.exe"})
        if(!_wcsicmp(name,exe)) return true;
    return false;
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
MemoryReading measureMemory(MemoryScope scope) {
    MEMORYSTATUSEX physical{};
    physical.dwLength=sizeof(physical);
    if(scope==MemoryScope::Off || !GlobalMemoryStatusEx(&physical)) return {};
    MemoryReading result{0,physical.ullTotalPhys};
    if(scope==MemoryScope::PC) {
        result.bytes=result.total-physical.ullAvailPhys;
        return result;
    }
    if(!addWorkingSet(result,GetCurrentProcess())) return {};
    DWORD session=0;
    if(!ProcessIdToSessionId(GetCurrentProcessId(),&session)) return {};
    auto snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if(snapshot==INVALID_HANDLE_VALUE) return {};
    PROCESSENTRY32W entry{};
    entry.dwSize=sizeof(entry);
    if(Process32FirstW(snapshot,&entry)) do {
        DWORD other=0;
        auto pid=entry.th32ProcessID;
        if(pid==GetCurrentProcessId() || !memoryProcess(entry.szExeFile,scope==MemoryScope::AI) ||
           !ProcessIdToSessionId(pid,&other) || session!=other) continue;
        auto process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
        if(!process || !addWorkingSet(result,process)) result.approximate=true;
        if(process) CloseHandle(process);
    } while(Process32NextW(snapshot,&entry));
    CloseHandle(snapshot);
    return result;
}
wstring memorySize(ULONGLONG bytes) {
    wchar_t text[48];
    auto unit=bytes>=GiB?GiB:MiB;
    swprintf(text,48,L"%.1f %ls",double(bytes)/unit,unit==GiB?L"GB":L"MB");
    return text;
}
}
