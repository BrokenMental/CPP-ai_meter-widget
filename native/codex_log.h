#pragma once

namespace {
// Only validated state names and process-local turn numbers reach disk.
// The path stays empty in previews and tests unless a fixture sets it.
struct CodexEventLog {
    static constexpr DWORD limit=64*1024;
    std::wstring path;
    bool enabled=true,started=false;
    unsigned sequence=0;

    void record(unsigned number,const std::wstring& event) {
        if(!enabled || path.empty() || !number) return;
        SYSTEMTIME now{};
        GetLocalTime(&now);
        char line[128];
        int bytes=snprintf(line,sizeof(line),"%s%04u-%02u-%02u %02u:%02u:%02u.%03u\t%u\t%ls\r\n",
            started?"":"# start\r\n",now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,
            now.wSecond,now.wMilliseconds,number,event.c_str());
        if(bytes<=0 || size_t(bytes)>=sizeof(line)) return;
        WIN32_FILE_ATTRIBUTE_DATA attr{};
        if(GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&attr) &&
           (attr.nFileSizeHigh || attr.nFileSizeLow>limit-DWORD(bytes))) {
            if(!MoveFileExW(path.c_str(),(path+L".1").c_str(),MOVEFILE_REPLACE_EXISTING)) return;
        }
        auto file=_wfopen(path.c_str(),L"ab");
        if(!file) return;
        bool written=fwrite(line,1,bytes,file)==size_t(bytes);
        if(fclose(file)==0 && written) started=true;
    }
};
CodexEventLog codexLog;
}
