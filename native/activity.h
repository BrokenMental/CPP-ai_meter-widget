#pragma once
#include <windows.h>
#include <string>
#include <algorithm>
#include <vector>
#include <ctime>

inline LONGLONG fileClock() {
    FILETIME clock{};
    GetSystemTimeAsFileTime(&clock);
    return (LONGLONG(clock.dwHighDateTime)<<32)|clock.dwLowDateTime;
}

struct FileVersion {
    LONGLONG write=0,change=0,size=0;
    bool operator==(const FileVersion& other) const {
        return write==other.write && change==other.change && size==other.size;
    }
};
inline FileVersion fileVersion(const std::wstring& path) {
    HANDLE file=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
                            nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) return {};
    FILE_BASIC_INFO info{};
    FILE_STANDARD_INFO standard{};
    bool ok=GetFileInformationByHandleEx(file,FileBasicInfo,&info,sizeof(info)) &&
            GetFileInformationByHandleEx(file,FileStandardInfo,&standard,sizeof(standard));
    CloseHandle(file);
    if(!ok || !info.ChangeTime.QuadPart) return {};
    return {info.LastWriteTime.QuadPart,info.ChangeTime.QuadPart,standard.EndOfFile.QuadPart};
}

struct ActivityBatch {
    unsigned mask=0;
    bool unconfirmed=false;
    std::wstring lastPath;
    std::vector<size_t> ids;
    void add(size_t i) {
        if(mask&(1u<<i)) ids.erase(std::find(ids.begin(),ids.end(),i));
        mask|=1u<<i;
        ids.push_back(i);
    }
};

// Overlapped metadata notifications share the widget's existing message loop.
// No dedicated thread, recursive project scan, or access to prompt contents.
struct FileWatch {
    enum Kind {Sessions,History,Conversations,Local};
    Kind kind=Sessions;
    LONGLONG observedThrough=0;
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
    // A rename can leave a valid notification handle attached to the old directory.
    bool sameDirectory() const {
        HANDLE path=CreateFileW(location.c_str(),FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS,nullptr);
        if(path==INVALID_HANDLE_VALUE) return false;
        BY_HANDLE_FILE_INFORMATION a{},b{};
        bool ok=GetFileInformationByHandle(directory,&a) && GetFileInformationByHandle(path,&b);
        CloseHandle(path);
        return ok && a.dwVolumeSerialNumber==b.dwVolumeSerialNumber &&
               a.nFileIndexHigh==b.nFileIndexHigh && a.nFileIndexLow==b.nFileIndexLow;
    }
    bool start(const std::wstring& location,Kind k) {
        if(io.hEvent) return true;
        kind=k;
        observedThrough=fileClock();
        directory=CreateFileW(location.c_str(),FILE_LIST_DIRECTORY,
            FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OVERLAPPED,nullptr);
        if(directory==INVALID_HANDLE_VALUE) return false;
        io.hEvent=CreateEventW(nullptr,TRUE,FALSE,nullptr);
        if(!arm()) return false;
        this->location=location;
        root=location+L"\\";
        for(size_t i=1;i<7;i++) if(tracked(i)) baseline[i]=fileVersion(root+names[i]);
        return true;
    }
    static bool equalName(const wchar_t* a,const wchar_t* b) {
        return CompareStringOrdinal(a,-1,b,-1,TRUE)==CSTR_EQUAL;
    }
    static bool matches(Kind kind,const std::wstring& path) {
        if(kind==History) return equalName(path.c_str(),L"history.jsonl");
        const auto* file=path.c_str()+(path.find_last_of(L"\\/")+1);
        auto length=wcslen(file);
        auto ends=[&](const wchar_t* suffix){
            auto n=wcslen(suffix);
            return length>=n && equalName(file+(length-n),suffix);
        };
        if(kind==Sessions) return length>=8 && CompareStringOrdinal(file,8,L"rollout-",8,TRUE)==CSTR_EQUAL && ends(L".jsonl");
        return ends(L".db") || ends(L".db-wal");
    }
    inline static constexpr const wchar_t* names[]={L"",L"history.jsonl",L"claude.json",
        L"openrouter.activity",L"deepseek.activity",L"custom.json",L"copilot.activity"};
    std::wstring root,location;
    FileVersion baseline[7]{};
    bool tracked(size_t i) const {return i==1?kind==History:kind==Local;}
    static size_t localIndex(const std::wstring& path) {
        for(size_t i=2;i<7;i++) if(equalName(path.c_str(),names[i])) return i;
        return 0;
    }
    // Only on reconnection or notification loss. Match the CLI's recent dated folders without
    // walking the session archive or reading conversation contents.
    bool recentFile(const std::wstring& folder,LONGLONG since) const {
        WIN32_FIND_DATAW f{};
        auto pattern=folder+(kind==Sessions?L"rollout-*.jsonl":L"*.db*");
        HANDLE it=FindFirstFileW(pattern.c_str(),&f);
        if(it==INVALID_HANDLE_VALUE) return false;
        bool found=false;
        do {
            if((f.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) || !matches(kind,f.cFileName)) continue;
            auto& stamp=f.ftLastWriteTime;
            LONGLONG written=(LONGLONG(stamp.dwHighDateTime)<<32)|stamp.dwLowDateTime;
            if(written>=since) {found=true;break;}
        } while(FindNextFileW(it,&f));
        FindClose(it);
        return found;
    }
    bool missedWrite(LONGLONG since) const {
        if(kind==History) return baseline[1].change>=since;
        if(recentFile(root,since)) return true;
        if(kind!=Sessions) return false;
        auto now=std::time(nullptr);
        for(int day=0;day<8;day++) {
            auto date=now-day*86400;
            std::tm local{};
            wchar_t folder[24];
            if(!localtime_s(&local,&date) && std::wcsftime(folder,24,L"%Y\\%m\\%d\\",&local)
                && recentFile(root+folder,since)) return true;
        }
        return false;
    }
    ActivityBatch recover(LONGLONG notBefore=0) {
        ActivityBatch batch;
        if(kind==Sessions || kind==Conversations) {
            // An overflow alone does not establish activity or its ordering.
            auto cutoff=fileClock();
            auto since=std::max(observedThrough,notBefore);
            if(since<=cutoff && missedWrite(since)) {
                batch.unconfirmed=true;
                batch.add(kind==Sessions?0:1);
            }
            observedThrough=cutoff;
            return batch;
        }
        for(size_t i=1;i<7;i++) if(tracked(i)) {
            auto latest=fileVersion(root+names[i]);
            if(latest.change && !(baseline[i]==latest)) batch.add(i);
            baseline[i]=latest;
        }
        std::stable_sort(batch.ids.begin(),batch.ids.end(),[&](size_t a,size_t b){
            return baseline[a].change<baseline[b].change;
        });
        return batch;
    }
    ActivityBatch consume(LONGLONG notBefore=0) {
        DWORD n=0;
        if(!GetOverlappedResult(directory,&io,&n,FALSE)) {
            if(GetLastError()!=ERROR_NOTIFY_ENUM_DIR) {stop();return {};}
            n=0;
        }
        if(!n) {arm();return recover(notBefore);}
        ActivityBatch batch;
        unsigned touched=0;
        for(DWORD offset=0;offset<n;) {
            auto item=reinterpret_cast<FILE_NOTIFY_INFORMATION*>(buffer+offset);
            std::wstring path(item->FileName,item->FileNameLength/sizeof(wchar_t));
            bool removed=item->Action==FILE_ACTION_REMOVED || item->Action==FILE_ACTION_RENAMED_OLD_NAME;
            if(kind==Local || kind==History) {
                size_t i=kind==Local?localIndex(path):(matches(kind,path)?1:0);
                if(i) {
                    touched|=1u<<i;
                    if(!removed) batch.add(i);
                }
            } else if(!removed && matches(kind,path)) {
                batch.add(kind==Sessions?0:1);
                batch.lastPath=std::move(path);
            }
            if(!item->NextEntryOffset) break;
            offset+=item->NextEntryOffset;
        }
        // An unrelated completion may precede a queued overflow. Keep the
        // previous cutoff until a matching notification has been processed.
        if(!batch.lastPath.empty()) {
            observedThrough=fileClock();
            if(observedThrough<notBefore) batch={};
        }
        arm();
        for(size_t i=1;i<7;i++) if(touched&(1u<<i)) baseline[i]=fileVersion(root+names[i]);
        return batch;
    }
};
