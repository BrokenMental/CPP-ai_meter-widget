#pragma once
#include <windows.h>
#include <string>

// Overlapped metadata notifications share the widget's existing message loop.
// No dedicated thread, recursive project scan, or access to prompt contents.
struct FileWatch {
    enum Kind {Sessions,History,Conversations};
    Kind kind=Sessions;
    HANDLE directory=INVALID_HANDLE_VALUE;
    OVERLAPPED io{};
    alignas(DWORD) BYTE buffer[4096]{};
    FileWatch()=default;
    FileWatch(const FileWatch&)=delete;
    ~FileWatch() {stop();}
    void stop() {
        if(directory==INVALID_HANDLE_VALUE) return;
        CancelIoEx(directory,&io);
        DWORD ignored;
        GetOverlappedResult(directory,&io,&ignored,TRUE);
        CloseHandle(directory);
        CloseHandle(io.hEvent);
        directory=INVALID_HANDLE_VALUE;
        io={};
    }
    bool arm() {
        if(io.hEvent && ReadDirectoryChangesW(directory,buffer,sizeof(buffer),kind==Sessions,
            FILE_NOTIFY_CHANGE_LAST_WRITE|FILE_NOTIFY_CHANGE_SIZE|FILE_NOTIFY_CHANGE_FILE_NAME,
            nullptr,&io,nullptr)) return true;
        CloseHandle(directory);
        if(io.hEvent) CloseHandle(io.hEvent);
        directory=INVALID_HANDLE_VALUE;
        io={};
        return false;
    }
    bool start(const std::wstring& location,Kind k) {
        if(io.hEvent) return true;
        kind=k;
        directory=CreateFileW(location.c_str(),FILE_LIST_DIRECTORY,
            FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OVERLAPPED,nullptr);
        if(directory==INVALID_HANDLE_VALUE) return false;
        io.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        return arm();
    }
    static bool matches(Kind kind,const std::wstring& path) {
        if(kind==History) return path==L"history.jsonl";
        auto file=path.substr(path.find_last_of(L"\\/")+1);
        auto ends=[&](const std::wstring& suffix){
            return file.size()>=suffix.size() && file.compare(file.size()-suffix.size(),suffix.size(),suffix)==0;
        };
        if(kind==Sessions) return file.find(L"rollout-")==0 && ends(L".jsonl");
        return ends(L".db") || ends(L".db-wal");
    }
    bool consume() {
        DWORD n=0;
        if(!GetOverlappedResult(directory,&io,&n,FALSE)) {stop();return false;}
        bool hit=false;
        for(DWORD offset=0;offset<n;) {
            auto item=reinterpret_cast<FILE_NOTIFY_INFORMATION*>(buffer+offset);
            if(item->Action!=FILE_ACTION_REMOVED && item->Action!=FILE_ACTION_RENAMED_OLD_NAME &&
               matches(kind,std::wstring(item->FileName,item->FileNameLength/sizeof(wchar_t)))) {
                hit=true;break;
            }
            if(!item->NextEntryOffset) break;
            offset+=item->NextEntryOffset;
        }
        arm();
        return hit;
    }
};
