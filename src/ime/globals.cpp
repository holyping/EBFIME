#include "ime/globals.h"

#include <string>

namespace ebf {

// {8D6D8F3A-6E1E-4B8A-9C3F-2B7F4E1A90D1}
const CLSID CLSID_EBFIME = {
    0x8d6d8f3a, 0x6e1e, 0x4b8a, {0x9c, 0x3f, 0x2b, 0x7f, 0x4e, 0x1a, 0x90, 0xd1}
};

// {3F2C9A10-8B4D-4E7C-A5F1-6C9D2E8B41A2}
const GUID GUID_EBFIME_PROFILE = {
    0x3f2c9a10, 0x8b4d, 0x4e7c, {0xa5, 0xf1, 0x6c, 0x9d, 0x2e, 0x8b, 0x41, 0xa2}
};

// {7A1E5C42-9D3B-4F6A-B2E8-4F7C1D9A52B3}
const GUID GUID_EBFIME_UIELEMENT_CANDIDATE = {
    0x7a1e5c42, 0x9d3b, 0x4f6a, {0xb2, 0xe8, 0x4f, 0x7c, 0x1d, 0x9a, 0x52, 0xb3}
};

// {C4B8E2D1-5F7A-4C9E-8B3D-1A6E9F2C73D4}
const GUID GUID_EBFIME_DISPLAY_ATTR_INPUT = {
    0xc4b8e2d1, 0x5f7a, 0x4c9e, {0x8b, 0x3d, 0x1a, 0x6e, 0x9f, 0x2c, 0x73, 0xd4}
};

// GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT {13A016DF-560B-46CD-947A-4C3AF1E0E35D}
const GUID kGuidTfcatTipcapImmersiveSupport = {
    0x13a016df, 0x560b, 0x46cd, {0x94, 0x7a, 0x4c, 0x3a, 0xf1, 0xe0, 0xe3, 0x5d}
};

// GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT {25504FB4-7BAB-4BC1-9C69-CF81890F0EF5}
const GUID kGuidTfcatTipcapSystraySupport = {
    0x25504fb4, 0x7bab, 0x4bc1, {0x9c, 0x69, 0xcf, 0x81, 0x89, 0x0f, 0x0e, 0xf5}
};

// GUID_TFCAT_TIPCAP_COMLESS {364215D9-75BC-11D7-A6EF-00065B84435C}
const GUID kGuidTfcatTipcapComless = {
    0x364215d9, 0x75bc, 0x11d7, {0xa6, 0xef, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c}
};

// GUID_TFCAT_TIPCAP_UIELEMENTENABLED {49D2F9CE-1F5E-11D7-A6D3-00065B84435C}
const GUID kGuidTfcatTipcapUiElementEnabled = {
    0x49d2f9ce, 0x1f5e, 0x11d7, {0xa6, 0xd3, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c}
};

// GUID_TFCAT_TIPCAP_INPUTMODECOMPARTMENT {CCF05DD7-4A87-11D7-A6E2-00065B84435C}
const GUID kGuidTfcatTipcapInputModeCompartment = {
    0xccf05dd7, 0x4a87, 0x11d7, {0xa6, 0xe2, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c}
};

// GUID_TFCAT_TIPCAP_SECUREMODE {49D2F9CF-1F5E-11D7-A6D3-00065B84435C}
const GUID kGuidTfcatTipcapSecureMode = {
    0x49d2f9cf, 0x1f5e, 0x11d7, {0xa6, 0xd3, 0x00, 0x06, 0x5b, 0x84, 0x43, 0x5c}
};

HINSTANCE g_hInst = nullptr;
LONG g_dllRefCount = 0;

void DllAddRef() {
    InterlockedIncrement(&g_dllRefCount);
}

void DllRelease() {
    InterlockedDecrement(&g_dllRefCount);
}

std::wstring GetModuleDirectory(HINSTANCE hInst) {
    wchar_t path[MAX_PATH * 2]{};
    const DWORD len = GetModuleFileNameW(hInst, path, static_cast<DWORD>(sizeof(path) / sizeof(path[0])));
    if (len == 0) {
        return {};
    }
    std::wstring dir(path, len);
    const size_t slash = dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        dir.resize(slash);
    }
    return dir;
}

} // namespace ebf
