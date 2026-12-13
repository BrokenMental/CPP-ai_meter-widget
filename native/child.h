#pragma once
#include <windows.h>
#include <string>
#include <algorithm>
#include <memory>

inline std::wstring decodeUtf8(const std::string& bytes) {
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data(),int(bytes.size()),nullptr,0);
    std::wstring s(n,0);
    if(n) MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,bytes.data(),int(bytes.size()),s.data(),n);
    return s;
}

// No reader thread or timer survives after the helper exits.
struct Child {
    HANDLE process=nullptr,pipe=nullptr;
    std::string bytes;
    ULONGLONG started=0;
    bool overflow=false;
    const DWORD pipeCapacity;
    explicit Child(DWORD capacity=0):pipeCapacity(capacity) {}
    Child(const Child&)=delete;
    ~Child() {close();}
    void close() {
        if(pipe) CloseHandle(pipe);
        if(process) CloseHandle(process);
        process=pipe=nullptr;
        std::string().swap(bytes);
    }
    struct Input {HANDLE writer;std::string data;};
    static DWORD WINAPI feed(void* arg) {
        std::unique_ptr<Input> input(static_cast<Input*>(arg));
        DWORD written=0;
        WriteFile(input->writer,input->data.data(),DWORD(input->data.size()),&written,nullptr);
        CloseHandle(input->writer);
        return 0;
    }
    bool start(const std::wstring& path,const std::wstring& args,std::string input={},const wchar_t* cwd=nullptr) {
        SECURITY_ATTRIBUTES sa{sizeof(sa),nullptr,TRUE};
        HANDLE writer;
        if(!CreatePipe(&pipe,&writer,&sa,pipeCapacity)) return false;
        SetHandleInformation(pipe,HANDLE_FLAG_INHERIT,0);
        HANDLE inputRead=nullptr,inputWrite=nullptr;
        if(!input.empty()) {
            if(!CreatePipe(&inputRead,&inputWrite,&sa,0)) {CloseHandle(writer);close();return false;}
            SetHandleInformation(inputWrite,HANDLE_FLAG_INHERIT,0);
        }
        HANDLE nullFile=CreateFileW(L"NUL",GENERIC_READ|GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
                                    &sa,OPEN_EXISTING,0,nullptr);
        STARTUPINFOW si{};
        si.cb=sizeof(si);
        si.dwFlags=STARTF_USESTDHANDLES;
        si.hStdInput=si.hStdError=nullFile;
        if(inputRead) si.hStdInput=inputRead;
        si.hStdOutput=writer;
        PROCESS_INFORMATION pi{};
        auto command=L"\""+path+L"\" "+args;
        bool ok=CreateProcessW(path.c_str(),command.data(),nullptr,nullptr,TRUE,
                              CREATE_NO_WINDOW|BELOW_NORMAL_PRIORITY_CLASS,nullptr,cwd,&si,&pi);
        CloseHandle(writer);
        if(inputRead) CloseHandle(inputRead);
        if(inputWrite) {
            auto payload=new Input{inputWrite,std::move(input)};
            HANDLE thread=ok?CreateThread(nullptr,0,feed,payload,0,nullptr):nullptr;
            if(thread) CloseHandle(thread);
            else {
                CloseHandle(inputWrite);
                delete payload;
            }
        }
        if(nullFile!=INVALID_HANDLE_VALUE) CloseHandle(nullFile);
        if(!ok) {close();return false;}
        CloseHandle(pi.hThread);
        process=pi.hProcess;
        started=GetTickCount64();
        overflow=false;
        return true;
    }
    bool collect() {
        bool done=WaitForSingleObject(process,0)==WAIT_OBJECT_0;
        DWORD available=0,read=0;
        char chunk[8192];
        while(PeekNamedPipe(pipe,nullptr,0,nullptr,&available,nullptr) && available) {
            if(!ReadFile(pipe,chunk,std::min<DWORD>(available,sizeof(chunk)),&read,nullptr) || !read) break;
            if(bytes.size()+read<=1024*1024) bytes.append(chunk,read);
            else overflow=true;
        }
        return done;
    }
};
