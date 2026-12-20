#pragma once

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmdeviceapi.h>
#include <atomic>
#include <new>
#endif

namespace ghovlz {

// Construct and destroy on the UI thread. Core Audio callbacks only set a flag.
class DeviceWatcher {
#ifdef _WIN32
    struct Listener final : IMMNotificationClient {
        std::atomic<ULONG> refs{1};
        std::atomic<bool> pending{false};

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override {
            if(!out) return E_POINTER;
            *out=nullptr;
            if(id!=__uuidof(IUnknown) && id!=__uuidof(IMMNotificationClient)) return E_NOINTERFACE;
            *out=static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
        ULONG STDMETHODCALLTYPE Release() override {
            const ULONG count=--refs;
            if(!count) delete this;
            return count;
        }
        HRESULT notify() noexcept {
            pending.store(true,std::memory_order_relaxed);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR,DWORD) override { return notify(); }
        HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return notify(); }
        HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return notify(); }
        HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow,ERole,LPCWSTR) override { return notify(); }
        HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR,const PROPERTYKEY) override { return S_OK; }
    };

    IMMDeviceEnumerator* devices_=nullptr;
    Listener* listener_=nullptr;
    bool initialized_=false;
public:
    DeviceWatcher() noexcept {
        const HRESULT hr=CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
        initialized_=SUCCEEDED(hr);
        if(!initialized_ && hr!=RPC_E_CHANGED_MODE) return;
        if(FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&devices_)))) return;
        auto* listener=new(std::nothrow) Listener;
        if(!listener) return;
        if(SUCCEEDED(devices_->RegisterEndpointNotificationCallback(listener))) listener_=listener;
        else listener->Release();
    }
    ~DeviceWatcher() {
        // Registration borrows the pointer. Retain our reference until detached.
        if(listener_) devices_->UnregisterEndpointNotificationCallback(listener_);
        if(devices_) devices_->Release();
        if(listener_) listener_->Release();
        if(initialized_) CoUninitialize();
    }
    bool changed() noexcept {
        return listener_ && listener_->pending.exchange(false,std::memory_order_relaxed);
    }
#else
public:
    DeviceWatcher()=default;
    bool changed() noexcept { return false; }
#endif
    DeviceWatcher(const DeviceWatcher&)=delete;
    DeviceWatcher& operator=(const DeviceWatcher&)=delete;
};

} // namespace ghovlz
