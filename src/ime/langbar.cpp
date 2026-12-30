#include "ime/langbar.h"

#include <olectl.h>
#include <cwchar>

#include "ime/globals.h"
#include "ime/resource.h"
#include "ime/text_service.h"

namespace ebf {

namespace {

constexpr UINT kMenuIdChineseMode   = 1;
constexpr UINT kMenuIdFullWidthChar = 2;
constexpr UINT kMenuIdFullWidthPunc = 3;

} // namespace

EbfLangBarItemButton::EbfLangBarItemButton(EbfTextService* service)
    : service_(service) {
    DllAddRef();
}

EbfLangBarItemButton::~EbfLangBarItemButton() {
    DetachService();
    DllRelease();
}

void EbfLangBarItemButton::DetachService() {
    service_ = nullptr;
    if (sink_) {
        sink_->Release();
        sink_ = nullptr;
    }
}

void EbfLangBarItemButton::NotifyUpdate(DWORD flags) {
    if (sink_) {
        sink_->OnUpdate(flags);
    }
}

STDMETHODIMP EbfLangBarItemButton::QueryInterface(REFIID riid, void** ppvObj) {
    if (!ppvObj) return E_INVALIDARG;
    *ppvObj = nullptr;

    if (IsEqualIID(riid, IID_IUnknown) ||
        IsEqualIID(riid, IID_ITfLangBarItem) ||
        IsEqualIID(riid, IID_ITfLangBarItemButton)) {
        *ppvObj = static_cast<ITfLangBarItemButton*>(this);
    } else if (IsEqualIID(riid, IID_ITfSource)) {
        *ppvObj = static_cast<ITfSource*>(this);
    } else {
        return E_NOINTERFACE;
    }

    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) EbfLangBarItemButton::AddRef() {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
}

STDMETHODIMP_(ULONG) EbfLangBarItemButton::Release() {
    const LONG c = InterlockedDecrement(&refCount_);
    if (c == 0) {
        delete this;
    }
    return static_cast<ULONG>(c);
}

STDMETHODIMP EbfLangBarItemButton::GetInfo(TF_LANGBARITEMINFO* pInfo) {
    if (!pInfo) return E_INVALIDARG;
    ZeroMemory(pInfo, sizeof(*pInfo));
    pInfo->clsidService = CLSID_EBFIME;
    pInfo->guidItem = GUID_LBI_INPUTMODE; // Required for Windows 10/11 modern taskbar
    pInfo->dwStyle = TF_LBI_STYLE_BTN_BUTTON | TF_LBI_STYLE_SHOWNINTRAY | TF_LBI_STYLE_TEXTCOLORICON;
    pInfo->ulSort = 0;
    wcscpy_s(pInfo->szDescription, L"中/英文模式切换");
    return S_OK;
}

STDMETHODIMP EbfLangBarItemButton::GetStatus(DWORD* pdwStatus) {
    if (!pdwStatus) return E_INVALIDARG;
    *pdwStatus = 0;
    return S_OK;
}

STDMETHODIMP EbfLangBarItemButton::Show(BOOL /*fShow*/) {
    return E_NOTIMPL;
}

STDMETHODIMP EbfLangBarItemButton::GetTooltipString(BSTR* pbstrToolTip) {
    if (!pbstrToolTip) return E_INVALIDARG;
    const bool isEn = service_ ? service_->IsEnglishMode() : false;
    *pbstrToolTip = SysAllocString(isEn ? L"当前：英文模式 (Shift 切换)" : L"当前：中文模式 (Shift 切换)");
    return *pbstrToolTip ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP EbfLangBarItemButton::OnClick(TfLBIClick click, POINT /*pt*/, const RECT* /*prcArea*/) {
    if (click == TF_LBI_CLK_LEFT && service_) {
        service_->ToggleEnglishModeFromLangBar();
    }
    return S_OK;
}

STDMETHODIMP EbfLangBarItemButton::InitMenu(ITfMenu* pMenu) {
    if (!pMenu || !service_) return E_INVALIDARG;

    auto addItem = [&](UINT id, const wchar_t* text, bool checked) {
        const DWORD flags = checked ? TF_LBMENUF_CHECKED : 0;
        pMenu->AddMenuItem(id, flags, nullptr, nullptr,
                           text, static_cast<ULONG>(wcslen(text)), nullptr);
    };

    addItem(kMenuIdChineseMode,   L"中文模式 (Shift)",       !service_->IsEnglishMode());
    addItem(kMenuIdFullWidthChar, L"全角文字 (Shift+Space)",  service_->IsFullWidthChar());
    addItem(kMenuIdFullWidthPunc, L"中文标点 (Ctrl+.)",       service_->IsFullWidthPunct());
    return S_OK;
}

STDMETHODIMP EbfLangBarItemButton::OnMenuSelect(UINT wID) {
    if (!service_) return S_OK;

    switch (wID) {
    case kMenuIdChineseMode:
        service_->ToggleEnglishModeFromLangBar();
        break;
    case kMenuIdFullWidthChar:
        service_->ToggleFullWidthCharFromLangBar();
        break;
    case kMenuIdFullWidthPunc:
        service_->ToggleFullWidthPunctFromLangBar();
        break;
    default:
        break;
    }
    return S_OK;
}

STDMETHODIMP EbfLangBarItemButton::GetIcon(HICON* phIcon) {
    if (!phIcon) return E_INVALIDARG;
    *phIcon = nullptr;

    const bool isEn = service_ ? service_->IsEnglishMode() : false;
    const int iconId = isEn ? IDI_MODE_EN : IDI_MODE_CN;
    const int cx = GetSystemMetrics(SM_CXSMICON);
    const int cy = GetSystemMetrics(SM_CYSMICON);

    // Caller (TSF/Taskbar) owns *phIcon and must call DestroyIcon() -> DO NOT pass LR_SHARED.
    HICON hIcon = static_cast<HICON>(LoadImageW(
        g_hInst, MAKEINTRESOURCEW(iconId), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR));
    if (!hIcon) {
        return E_FAIL;
    }

    *phIcon = hIcon;
    return S_OK;
}

STDMETHODIMP EbfLangBarItemButton::GetText(BSTR* pbstrText) {
    if (!pbstrText) return E_INVALIDARG;
    const bool isEn = service_ ? service_->IsEnglishMode() : false;
    *pbstrText = SysAllocString(isEn ? L"英" : L"中");
    return *pbstrText ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP EbfLangBarItemButton::AdviseSink(REFIID riid, IUnknown* punk, DWORD* pdwCookie) {
    if (!punk || !pdwCookie) return E_INVALIDARG;
    *pdwCookie = TF_INVALID_COOKIE;

    if (!IsEqualIID(riid, IID_ITfLangBarItemSink)) {
        return CONNECT_E_CANNOTCONNECT;
    }
    if (sink_) {
        return CONNECT_E_ADVISELIMIT;
    }

    HRESULT hr = punk->QueryInterface(IID_ITfLangBarItemSink, reinterpret_cast<void**>(&sink_));
    if (FAILED(hr) || !sink_) {
        sink_ = nullptr;
        return hr;
    }

    *pdwCookie = kSinkCookie;
    return S_OK;
}

STDMETHODIMP EbfLangBarItemButton::UnadviseSink(DWORD dwCookie) {
    if (dwCookie != kSinkCookie || !sink_) {
        return CONNECT_E_NOCONNECTION;
    }
    sink_->Release();
    sink_ = nullptr;
    return S_OK;
}

} // namespace ebf
