#include "ime/register.h"

#include <msctf.h>
#include <shlwapi.h>

#include <cstring>

#include "ime/globals.h"

namespace ebf {

namespace {

constexpr LANGID kProfileLangId = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED); // 0x0804
constexpr wchar_t kImeName[] = L"超强两笔输入法";

const GUID* const kSupportCategories[] = {
    &GUID_TFCAT_TIP_KEYBOARD,
    &kGuidTfcatTipcapSecureMode,
    &kGuidTfcatTipcapUiElementEnabled,
    &kGuidTfcatTipcapInputModeCompartment,
    &kGuidTfcatTipcapComless,
    &kGuidTfcatTipcapImmersiveSupport,
    &kGuidTfcatTipcapSystraySupport,
    &GUID_TFCAT_DISPLAYATTRIBUTEPROVIDER,
};

bool ClsidToString(REFCLSID clsid, wchar_t* buf, size_t count) {
    return StringFromGUID2(clsid, buf, static_cast<int>(count)) > 0;
}

// Enable/disable this TSF profile in the current user's Windows 11 Settings -> Keyboards list.
void ApplyInstallLayoutOrTip(bool install) {
    wchar_t clsidStr[64]{};
    wchar_t profStr[64]{};
    if (!ClsidToString(CLSID_EBFIME, clsidStr, 64) ||
        !ClsidToString(GUID_EBFIME_PROFILE, profStr, 64)) {
        return;
    }

    wchar_t layoutDesc[192]{};
    wsprintfW(layoutDesc, L"%04X:%s%s", kProfileLangId, clsidStr, profStr);

    HMODULE hInput = LoadLibraryW(L"input.dll");
    if (!hInput) {
        return;
    }

    using InstallLayoutOrTipFn = BOOL(WINAPI*)(LPCWSTR, DWORD);
    auto fn = reinterpret_cast<InstallLayoutOrTipFn>(GetProcAddress(hInput, "InstallLayoutOrTip"));
    if (fn) {
        constexpr DWORD kIlotUninstall = 0x00000001;
        fn(layoutDesc, install ? 0 : kIlotUninstall);
    }

    FreeLibrary(hInput);
}

LONG RegisterComServer() {
    wchar_t clsidStr[64]{};
    if (!ClsidToString(CLSID_EBFIME, clsidStr, 64)) {
        return E_FAIL;
    }

    wchar_t modulePath[MAX_PATH * 2]{};
    if (GetModuleFileNameW(g_hInst, modulePath, static_cast<DWORD>(sizeof(modulePath) / sizeof(modulePath[0]))) == 0) {
        return HRESULT_FROM_WIN32(GetLastError());
    }

    wchar_t keyPath[128]{};
    wsprintfW(keyPath, L"CLSID\\%s", clsidStr);

    HKEY hKey = nullptr;
    LONG ret = RegCreateKeyExW(HKEY_CLASSES_ROOT, keyPath, 0, nullptr, REG_OPTION_NON_VOLATILE,
                               KEY_WRITE, nullptr, &hKey, nullptr);
    if (ret != ERROR_SUCCESS) {
        return HRESULT_FROM_WIN32(ret);
    }

    RegSetValueExW(hKey, nullptr, 0, REG_SZ,
                   reinterpret_cast<const BYTE*>(kImeName),
                   static_cast<DWORD>((wcslen(kImeName) + 1) * sizeof(wchar_t)));

    HKEY hInproc = nullptr;
    ret = RegCreateKeyExW(hKey, L"InprocServer32", 0, nullptr, REG_OPTION_NON_VOLATILE,
                          KEY_WRITE, nullptr, &hInproc, nullptr);
    if (ret == ERROR_SUCCESS) {
        RegSetValueExW(hInproc, nullptr, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(modulePath),
                       static_cast<DWORD>((wcslen(modulePath) + 1) * sizeof(wchar_t)));
        constexpr wchar_t kThreadingModel[] = L"Apartment";
        RegSetValueExW(hInproc, L"ThreadingModel", 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(kThreadingModel),
                       static_cast<DWORD>(sizeof(kThreadingModel)));
        RegCloseKey(hInproc);
    }

    RegCloseKey(hKey);
    return HRESULT_FROM_WIN32(ret);
}

void UnregisterComServer() {
    wchar_t clsidStr[64]{};
    if (!ClsidToString(CLSID_EBFIME, clsidStr, 64)) {
        return;
    }
    wchar_t keyPath[128]{};
    wsprintfW(keyPath, L"CLSID\\%s", clsidStr);
    SHDeleteKeyW(HKEY_CLASSES_ROOT, keyPath);
}

HRESULT RegisterProfiles() {
    HRESULT hr = E_FAIL;
    ITfInputProcessorProfileMgr* pProfileMgr = nullptr;

    wchar_t modulePath[MAX_PATH * 2]{};
    GetModuleFileNameW(g_hInst, modulePath, static_cast<DWORD>(sizeof(modulePath) / sizeof(modulePath[0])));

    hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                          IID_ITfInputProcessorProfileMgr, reinterpret_cast<void**>(&pProfileMgr));
    if (SUCCEEDED(hr) && pProfileMgr) {
        hr = pProfileMgr->RegisterProfile(
            CLSID_EBFIME,
            kProfileLangId,
            GUID_EBFIME_PROFILE,
            kImeName,
            static_cast<ULONG>(wcslen(kImeName)),
            modulePath,
            static_cast<ULONG>(wcslen(modulePath)),
            0,
            nullptr,
            0,
            TRUE,
            0);
        pProfileMgr->Release();
        if (SUCCEEDED(hr)) {
            ApplyInstallLayoutOrTip(true);
        }
        return hr;
    }

    ITfInputProcessorProfiles* pProfiles = nullptr;
    hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                          IID_ITfInputProcessorProfiles, reinterpret_cast<void**>(&pProfiles));
    if (SUCCEEDED(hr) && pProfiles) {
        hr = pProfiles->Register(CLSID_EBFIME);
        if (SUCCEEDED(hr)) {
            hr = pProfiles->AddLanguageProfile(
                CLSID_EBFIME,
                kProfileLangId,
                GUID_EBFIME_PROFILE,
                kImeName,
                static_cast<ULONG>(wcslen(kImeName)),
                modulePath,
                static_cast<ULONG>(wcslen(modulePath)),
                0);
        }
        pProfiles->Release();
        if (SUCCEEDED(hr)) {
            ApplyInstallLayoutOrTip(true);
        }
    }
    return hr;
}

void UnregisterProfiles() {
    ApplyInstallLayoutOrTip(false);
    ITfInputProcessorProfileMgr* pProfileMgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_ITfInputProcessorProfileMgr,
                                   reinterpret_cast<void**>(&pProfileMgr))) && pProfileMgr) {
        pProfileMgr->UnregisterProfile(CLSID_EBFIME, kProfileLangId, GUID_EBFIME_PROFILE, 0);
        pProfileMgr->Release();
        return;
    }

    ITfInputProcessorProfiles* pProfiles = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_ITfInputProcessorProfiles,
                                   reinterpret_cast<void**>(&pProfiles))) && pProfiles) {
        pProfiles->Unregister(CLSID_EBFIME);
        pProfiles->Release();
    }
}

HRESULT RegisterCategories() {
    ITfCategoryMgr* pCatMgr = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_ITfCategoryMgr, reinterpret_cast<void**>(&pCatMgr));
    if (FAILED(hr) || !pCatMgr) {
        return hr;
    }

    for (const GUID* cat : kSupportCategories) {
        hr = pCatMgr->RegisterCategory(CLSID_EBFIME, *cat, CLSID_EBFIME);
        if (FAILED(hr)) {
            pCatMgr->Release();
            return hr;
        }
    }

    pCatMgr->Release();
    return S_OK;
}

void UnregisterCategories() {
    ITfCategoryMgr* pCatMgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_ITfCategoryMgr, reinterpret_cast<void**>(&pCatMgr))) && pCatMgr) {
        for (const GUID* cat : kSupportCategories) {
            pCatMgr->UnregisterCategory(CLSID_EBFIME, *cat, CLSID_EBFIME);
        }
        pCatMgr->Release();
    }
}

} // namespace

HRESULT RegisterServer() {
    HRESULT hr = RegisterComServer();
    if (FAILED(hr)) {
        return hr;
    }
    hr = RegisterProfiles();
    if (FAILED(hr)) {
        return hr;
    }
    hr = RegisterCategories();
    if (FAILED(hr)) {
        return hr;
    }
    return S_OK;
}

HRESULT UnregisterServer() {
    UnregisterCategories();
    UnregisterProfiles();
    UnregisterComServer();
    return S_OK;
}

} // namespace ebf
