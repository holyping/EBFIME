#include <windows.h>
#include <objbase.h>

#include "ime/candidate_ui.h"
#include "ime/config_ui.h"
#include "ime/globals.h"
#include "ime/register.h"
#include "ime/text_service.h"

namespace {

class EbfClassFactory final : public IClassFactory {
public:
    EbfClassFactory() { ebf::DllAddRef(); }
    ~EbfClassFactory() { ebf::DllRelease(); }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObj) override {
        if (!ppvObj) return E_INVALIDARG;
        *ppvObj = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory)) {
            *ppvObj = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override {
        return static_cast<ULONG>(InterlockedIncrement(&refCount_));
    }

    STDMETHODIMP_(ULONG) Release() override {
        const LONG c = InterlockedDecrement(&refCount_);
        if (c == 0) {
            delete this;
        }
        return static_cast<ULONG>(c);
    }

    STDMETHODIMP CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppvObj) override {
        if (!ppvObj) return E_INVALIDARG;
        *ppvObj = nullptr;
        if (pUnkOuter) return CLASS_E_NOAGGREGATION;
        return ebf::CreateTextService(riid, ppvObj);
    }

    STDMETHODIMP LockServer(BOOL fLock) override {
        if (fLock) {
            ebf::DllAddRef();
        } else {
            ebf::DllRelease();
        }
        return S_OK;
    }

private:
    LONG refCount_ = 1;
};

} // namespace

BOOL WINAPI DllMain(HINSTANCE hInstance, DWORD dwReason, LPVOID lpvReserved) {
    if (dwReason == DLL_PROCESS_ATTACH) {
        ebf::g_hInst = hInstance;
        DisableThreadLibraryCalls(hInstance);
    } else if (dwReason == DLL_PROCESS_DETACH && lpvReserved == nullptr) {
        UnregisterClassW(ebf::kCandidateWndClass, hInstance);
        UnregisterClassW(ebf::kConfigWndClass, hInstance);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
    if (!ppv) return E_INVALIDARG;
    *ppv = nullptr;
    if (!IsEqualCLSID(rclsid, ebf::CLSID_EBFIME)) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }
    EbfClassFactory* factory = new (std::nothrow) EbfClassFactory();
    if (!factory) {
        return E_OUTOFMEMORY;
    }
    const HRESULT hr = factory->QueryInterface(riid, ppv);
    factory->Release();
    return hr;
}

STDAPI DllCanUnloadNow() {
    return (ebf::g_dllRefCount == 0) ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer() {
    return ebf::RegisterServer();
}

STDAPI DllUnregisterServer() {
    return ebf::UnregisterServer();
}
