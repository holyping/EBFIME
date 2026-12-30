#pragma once

#include <windows.h>
#include <msctf.h>
#include <string>

namespace ebf {

// {8D6D8F3A-6E1E-4B8A-9C3F-2B7F4E1A90D1}
extern const CLSID CLSID_EBFIME;

// {3F2C9A10-8B4D-4E7C-A5F1-6C9D2E8B41A2}
extern const GUID GUID_EBFIME_PROFILE;

// {7A1E5C42-9D3B-4F6A-B2E8-4F7C1D9A52B3}
extern const GUID GUID_EBFIME_UIELEMENT_CANDIDATE;

// {C4B8E2D1-5F7A-4C9E-8B3D-1A6E9F2C73D4}
extern const GUID GUID_EBFIME_DISPLAY_ATTR_INPUT;

// Windows 8/10/11 Immersive / AppContainer support category
extern const GUID kGuidTfcatTipcapImmersiveSupport;
extern const GUID kGuidTfcatTipcapSystraySupport;
extern const GUID kGuidTfcatTipcapComless;
extern const GUID kGuidTfcatTipcapUiElementEnabled;
extern const GUID kGuidTfcatTipcapInputModeCompartment;
extern const GUID kGuidTfcatTipcapSecureMode;

extern HINSTANCE g_hInst;
extern LONG g_dllRefCount;

void DllAddRef();
void DllRelease();

std::wstring GetModuleDirectory(HINSTANCE hInst);

} // namespace ebf
