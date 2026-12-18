#pragma once
#include <netlistmgr.h>
#include <ocidl.h>
#include <optional>

namespace {
constexpr UINT connectivityChanged=WM_APP+6;
bool internetAccess(NLM_CONNECTIVITY flags) {
    return (flags&(NLM_CONNECTIVITY_IPV4_INTERNET|NLM_CONNECTIVITY_IPV6_INTERNET))!=0;
}

// The sink lives for the duration of the UI thread. Never launch a worker
// inside a COM callback. Read the current state on the window message instead.
class NetworkMonitor final:public INetworkListManagerEvents {
    HWND target=nullptr;
    INetworkListManager* manager=nullptr;
    IConnectionPoint* events=nullptr;
    DWORD cookie=0;
    bool initialized=false;
    LONG references=1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid,void** value) override {
        if(!value) return E_POINTER;
        *value=nullptr;
        if(iid!=IID_IUnknown && iid!=__uuidof(INetworkListManagerEvents)) return E_NOINTERFACE;
        *value=static_cast<INetworkListManagerEvents*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override {return InterlockedIncrement(&references);}
    ULONG STDMETHODCALLTYPE Release() override {return InterlockedDecrement(&references);}
    HRESULT STDMETHODCALLTYPE ConnectivityChanged(NLM_CONNECTIVITY) override {
        if(target) PostMessageW(target,connectivityChanged,0,0);
        return S_OK;
    }
    void disconnect() {
        if(events) {
            if(cookie) events->Unadvise(cookie);
            events->Release();events=nullptr;cookie=0;
        }
        if(manager) {manager->Release();manager=nullptr;}
    }
public:
    void start(HWND window) {
        initialized=SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED));
        if(initialized) target=window;
    }
    bool subscribed() const {return cookie!=0;}
    std::optional<bool> read() {
        if(!initialized) return {};
        if(!manager) {
            if(FAILED(CoCreateInstance(__uuidof(NetworkListManager),nullptr,CLSCTX_ALL,IID_PPV_ARGS(&manager)))) return {};
            IConnectionPointContainer* container=nullptr;
            if(SUCCEEDED(manager->QueryInterface(IID_PPV_ARGS(&container)))) {
                if(SUCCEEDED(container->FindConnectionPoint(__uuidof(INetworkListManagerEvents),&events)))
                    events->Advise(this,&cookie);
                container->Release();
            }
        }
        NLM_CONNECTIVITY flags{};
        if(FAILED(manager->GetConnectivity(&flags))) {disconnect();return {};}
        return internetAccess(flags);
    }
    void stop() {
        target=nullptr;
        disconnect();
        if(initialized) CoUninitialize();
        initialized=false;
    }
} network;
}
