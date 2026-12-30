#include "ime/text_service.h"

#include <shlobj.h>

#include "common/settings.h"
#include "ime/config_ui.h"
#include "ime/display_attr.h"
#include "ime/edit_session.h"
#include "ime/globals.h"
#include "ime/langbar.h"

namespace ebf {

namespace {

bool FileExists(const std::wstring& path) {
    const DWORD attrs = GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::wstring ResolveDictPath(const wchar_t* filename) {
    // 1. Same directory as the DLL
    std::wstring dllDir = GetModuleDirectory(g_hInst);
    if (!dllDir.empty()) {
        std::wstring candidate = dllDir + L"\\" + filename;
        if (FileExists(candidate)) {
            return candidate;
        }
    }

    // 2. ProgramData\EBFIME (AppContainer-friendly location)
    wchar_t progData[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"ProgramData", progData, MAX_PATH) > 0) {
        std::wstring candidate = std::wstring(progData) + L"\\EBFIME\\" + filename;
        if (FileExists(candidate)) {
            return candidate;
        }
    }

    return {};
}

bool IsShiftKey(WPARAM wParam) {
    return wParam == VK_SHIFT || wParam == VK_LSHIFT || wParam == VK_RSHIFT;
}

} // namespace

HRESULT CreateTextService(REFIID riid, void** ppvObj) {
    if (!ppvObj) return E_INVALIDARG;
    *ppvObj = nullptr;
    EbfTextService* svc = new (std::nothrow) EbfTextService();
    if (!svc) return E_OUTOFMEMORY;
    const HRESULT hr = svc->QueryInterface(riid, ppvObj);
    svc->Release();
    return hr;
}

EbfTextService::EbfTextService() {
    DllAddRef();
}

EbfTextService::~EbfTextService() {
    Deactivate();
    DllRelease();
}

STDMETHODIMP EbfTextService::QueryInterface(REFIID riid, void** ppvObj) {
    if (!ppvObj) return E_INVALIDARG;
    *ppvObj = nullptr;

    if (IsEqualIID(riid, IID_IUnknown) ||
        IsEqualIID(riid, IID_ITfTextInputProcessor) ||
        IsEqualIID(riid, IID_ITfTextInputProcessorEx)) {
        *ppvObj = static_cast<ITfTextInputProcessorEx*>(this);
    } else if (IsEqualIID(riid, IID_ITfThreadMgrEventSink)) {
        *ppvObj = static_cast<ITfThreadMgrEventSink*>(this);
    } else if (IsEqualIID(riid, IID_ITfKeyEventSink)) {
        *ppvObj = static_cast<ITfKeyEventSink*>(this);
    } else if (IsEqualIID(riid, IID_ITfCompositionSink)) {
        *ppvObj = static_cast<ITfCompositionSink*>(this);
    } else if (IsEqualIID(riid, IID_ITfDisplayAttributeProvider)) {
        *ppvObj = static_cast<ITfDisplayAttributeProvider*>(this);
    } else if (IsEqualIID(riid, IID_ITfCompartmentEventSink)) {
        *ppvObj = static_cast<ITfCompartmentEventSink*>(this);
    } else if (IsEqualIID(riid, IID_ITfFunction) || IsEqualIID(riid, IID_ITfFnConfigure)) {
        *ppvObj = static_cast<ITfFnConfigure*>(this);
    } else if (IsEqualIID(riid, IID_ITfFunctionProvider)) {
        *ppvObj = static_cast<ITfFunctionProvider*>(this);
    } else {
        return E_NOINTERFACE;
    }

    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) EbfTextService::AddRef() {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
}

STDMETHODIMP_(ULONG) EbfTextService::Release() {
    const LONG c = InterlockedDecrement(&refCount_);
    if (c == 0) {
        delete this;
    }
    return static_cast<ULONG>(c);
}

void EbfTextService::LoadDictionaries() {
    const std::wstring erbiPath = ResolveDictPath(L"cqlb.mb");
    if (!erbiPath.empty()) {
        erbiDict_.Load(erbiPath);
    }
    const std::wstring qpPath = ResolveDictPath(L"quanpin.mb");
    if (!qpPath.empty()) {
        quanpinDict_.Load(qpPath);
    }
    const std::wstring punctPath = ResolveDictPath(L"punct.mb");
    if (!punctPath.empty()) {
        punctDict_.Load(punctPath);
    }
    engine_.SetDicts(&erbiDict_, &quanpinDict_, &punctDict_);
}

void EbfTextService::InitCompartments() {
    if (!threadMgr_) return;

    ITfCompartmentMgr* pCompMgr = nullptr;
    if (FAILED(threadMgr_->QueryInterface(IID_ITfCompartmentMgr, reinterpret_cast<void**>(&pCompMgr))) || !pCompMgr) {
        return;
    }

    auto adviseCompartment = [&](REFGUID guid, DWORD& cookie) {
        ITfCompartment* pComp = nullptr;
        if (SUCCEEDED(pCompMgr->GetCompartment(guid, &pComp)) && pComp) {
            ITfSource* pSource = nullptr;
            if (SUCCEEDED(pComp->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&pSource))) && pSource) {
                pSource->AdviseSink(IID_ITfCompartmentEventSink,
                                    static_cast<ITfCompartmentEventSink*>(this),
                                    &cookie);
                pSource->Release();
            }
            pComp->Release();
        }
    };

    adviseCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, openCloseSinkCookie_);
    adviseCompartment(GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION, convModeSinkCookie_);

    pCompMgr->Release();
    SyncCompartmentsFromEngine();
}

void EbfTextService::UninitCompartments() {
    if (!threadMgr_) return;

    ITfCompartmentMgr* pCompMgr = nullptr;
    if (FAILED(threadMgr_->QueryInterface(IID_ITfCompartmentMgr, reinterpret_cast<void**>(&pCompMgr))) || !pCompMgr) {
        return;
    }

    auto unadviseCompartment = [&](REFGUID guid, DWORD& cookie) {
        if (cookie == TF_INVALID_COOKIE) return;
        ITfCompartment* pComp = nullptr;
        if (SUCCEEDED(pCompMgr->GetCompartment(guid, &pComp)) && pComp) {
            ITfSource* pSource = nullptr;
            if (SUCCEEDED(pComp->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&pSource))) && pSource) {
                pSource->UnadviseSink(cookie);
                pSource->Release();
            }
            pComp->Release();
        }
        cookie = TF_INVALID_COOKIE;
    };

    unadviseCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, openCloseSinkCookie_);
    unadviseCompartment(GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION, convModeSinkCookie_);

    pCompMgr->Release();
}

void EbfTextService::SyncCompartmentsFromEngine() {
    if (!threadMgr_ || updatingCompartments_) return;
    updatingCompartments_ = true;

    ITfCompartmentMgr* pCompMgr = nullptr;
    if (SUCCEEDED(threadMgr_->QueryInterface(IID_ITfCompartmentMgr, reinterpret_cast<void**>(&pCompMgr))) && pCompMgr) {
        ITfCompartment* pOpenClose = nullptr;
        if (SUCCEEDED(pCompMgr->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &pOpenClose)) && pOpenClose) {
            VARIANT var{};
            var.vt = VT_I4;
            var.lVal = engine_.IsEnglishMode() ? 0 : 1;
            pOpenClose->SetValue(clientId_, &var);
            pOpenClose->Release();
        }

        ITfCompartment* pConv = nullptr;
        if (SUCCEEDED(pCompMgr->GetCompartment(GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION, &pConv)) && pConv) {
            DWORD conv = 0;
            if (!engine_.IsEnglishMode()) {
                conv |= TF_CONVERSIONMODE_NATIVE;
            }
            if (engine_.IsFullWidthChar()) {
                conv |= TF_CONVERSIONMODE_FULLSHAPE;
            }
            if (engine_.IsFullWidthPunct()) {
                conv |= TF_CONVERSIONMODE_SYMBOL;
            }
            VARIANT var{};
            var.vt = VT_I4;
            var.lVal = static_cast<LONG>(conv);
            pConv->SetValue(clientId_, &var);
            pConv->Release();
        }

        pCompMgr->Release();
    }

    updatingCompartments_ = false;
}

void EbfTextService::InitLangBar() {
    if (!threadMgr_ || langBarBtn_) return;

    ITfLangBarItemMgr* pLangBarMgr = nullptr;
    if (FAILED(threadMgr_->QueryInterface(IID_ITfLangBarItemMgr, reinterpret_cast<void**>(&pLangBarMgr))) || !pLangBarMgr) {
        return;
    }

    auto* btn = new (std::nothrow) EbfLangBarItemButton(this);
    if (btn) {
        if (SUCCEEDED(pLangBarMgr->AddItem(btn))) {
            langBarBtn_ = btn;
        } else {
            btn->DetachService();
            btn->Release();
        }
    }

    pLangBarMgr->Release();
}

void EbfTextService::UninitLangBar() {
    if (!langBarBtn_) return;

    if (threadMgr_) {
        ITfLangBarItemMgr* pLangBarMgr = nullptr;
        if (SUCCEEDED(threadMgr_->QueryInterface(IID_ITfLangBarItemMgr, reinterpret_cast<void**>(&pLangBarMgr))) && pLangBarMgr) {
            pLangBarMgr->RemoveItem(langBarBtn_);
            pLangBarMgr->Release();
        }
    }

    langBarBtn_->DetachService();
    langBarBtn_->Release();
    langBarBtn_ = nullptr;
}

void EbfTextService::NotifyLangBarUpdate() {
    if (langBarBtn_) {
        langBarBtn_->NotifyUpdate(TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
    }
}

void EbfTextService::ReloadSettingsIfChanged(bool applyInitialModes) {
    const EbfSettings s = LoadSettings();
    if (applyInitialModes || s.configVersion != lastConfigVersion_) {
        lastConfigVersion_ = s.configVersion;
        engine_.ApplySettings(s, applyInitialModes);
    }
}

void EbfTextService::OpenSettingsDialog(HWND hwndParent) {
    if (IsUILessMode()) {
        return;
    }
    if (ShowConfigDialog(hwndParent)) {
        ReloadSettingsIfChanged(true);
        SyncCompartmentsFromEngine();
        NotifyLangBarUpdate();
    }
}

void EbfTextService::ToggleEnglishModeFromLangBar() {
    const bool wasComposing = engine_.IsComposing();
    engine_.ToggleEnglishMode();
    if (wasComposing) {
        CancelActiveComposition();
        HideCandidateUI();
    }
    SyncCompartmentsFromEngine();
    NotifyLangBarUpdate();
}

void EbfTextService::ToggleFullWidthCharFromLangBar() {
    engine_.ToggleFullWidthChar();
    SyncCompartmentsFromEngine();
    NotifyLangBarUpdate();
}

void EbfTextService::ToggleFullWidthPunctFromLangBar() {
    engine_.ToggleFullWidthPunct();
    SyncCompartmentsFromEngine();
    NotifyLangBarUpdate();
}

STDMETHODIMP EbfTextService::Activate(ITfThreadMgr* ptim, TfClientId tid) {
    return ActivateEx(ptim, tid, 0);
}

STDMETHODIMP EbfTextService::ActivateEx(ITfThreadMgr* ptim, TfClientId tid, DWORD dwFlags) {
    if (!ptim) return E_INVALIDARG;
    if (threadMgr_ || candUIElem_ || uiElementMgr_ || langBarBtn_) {
        Deactivate();
    }

    threadMgr_ = ptim;
    threadMgr_->AddRef();
    clientId_ = tid;
    activateFlags_ = dwFlags;

    LoadDictionaries();
    ReloadSettingsIfChanged(true);

    // Register display attribute GUID atom
    ITfCategoryMgr* pCatMgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_ITfCategoryMgr, reinterpret_cast<void**>(&pCatMgr))) && pCatMgr) {
        pCatMgr->RegisterGUID(GUID_EBFIME_DISPLAY_ATTR_INPUT, &inputAttrAtom_);
        pCatMgr->Release();
    }

    // Advise ThreadMgrEventSink
    ITfSource* pSource = nullptr;
    if (SUCCEEDED(threadMgr_->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&pSource))) && pSource) {
        pSource->AdviseSink(IID_ITfThreadMgrEventSink,
                            static_cast<ITfThreadMgrEventSink*>(this),
                            &threadMgrEventSinkCookie_);
        pSource->Release();
    }

    // Advise KeyEventSink
    ITfKeystrokeMgr* pKeyMgr = nullptr;
    if (SUCCEEDED(threadMgr_->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&pKeyMgr))) && pKeyMgr) {
        pKeyMgr->AdviseKeyEventSink(clientId_, static_cast<ITfKeyEventSink*>(this), TRUE);
        pKeyMgr->Release();
    }

    // Query UIElementMgr (for DirectX UILess mode)
    threadMgr_->QueryInterface(IID_ITfUIElementMgr, reinterpret_cast<void**>(&uiElementMgr_));
    candUIElem_ = new (std::nothrow) CandidateListUIElement(this);
    if (candUIElem_) {
        ITfDocumentMgr* pFocus = nullptr;
        if (SUCCEEDED(threadMgr_->GetFocus(&pFocus)) && pFocus) {
            candUIElem_->SetDocumentMgr(pFocus);
            pFocus->Release();
        }
    }

    // Sync Windows 11 taskbar input mode compartments & 中/英 button
    InitCompartments();
    if (!IsUILessMode()) {
        InitLangBar();
    }

    return S_OK;
}

STDMETHODIMP EbfTextService::Deactivate() {
    CancelActiveComposition();
    HideCandidateUI();

    engine_.ShrinkBuffers();
    candWindow_.Destroy();

    if (candUIElem_) {
        candUIElem_->DetachService();
        candUIElem_->Release();
        candUIElem_ = nullptr;
    }

    if (uiElementMgr_) {
        uiElementMgr_->Release();
        uiElementMgr_ = nullptr;
    }

    UninitLangBar();

    if (threadMgr_) {
        UninitCompartments();

        ITfKeystrokeMgr* pKeyMgr = nullptr;
        if (SUCCEEDED(threadMgr_->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&pKeyMgr))) && pKeyMgr) {
            pKeyMgr->UnadviseKeyEventSink(clientId_);
            pKeyMgr->Release();
        }

        if (threadMgrEventSinkCookie_ != TF_INVALID_COOKIE) {
            ITfSource* pSource = nullptr;
            if (SUCCEEDED(threadMgr_->QueryInterface(IID_ITfSource, reinterpret_cast<void**>(&pSource))) && pSource) {
                pSource->UnadviseSink(threadMgrEventSinkCookie_);
                pSource->Release();
            }
            threadMgrEventSinkCookie_ = TF_INVALID_COOKIE;
        }

        threadMgr_->Release();
        threadMgr_ = nullptr;
    }

    erbiDict_.Unload();
    quanpinDict_.Unload();
    punctDict_.Unload();
    clientId_ = TF_CLIENTID_NULL;
    activateFlags_ = 0;
    inputAttrAtom_ = TF_INVALID_GUIDATOM;
    shiftDownAlone_ = false;
    return S_OK;
}

// ============================================================================
// ITfDisplayAttributeProvider
// ============================================================================

STDMETHODIMP EbfTextService::EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo** ppEnum) {
    if (!ppEnum) return E_INVALIDARG;
    *ppEnum = nullptr;
    auto* pEnum = new (std::nothrow) EbfEnumDisplayAttributeInfo();
    if (!pEnum) return E_OUTOFMEMORY;
    *ppEnum = pEnum;
    return S_OK;
}

STDMETHODIMP EbfTextService::GetDisplayAttributeInfo(REFGUID guid, ITfDisplayAttributeInfo** ppInfo) {
    if (!ppInfo) return E_INVALIDARG;
    *ppInfo = nullptr;
    if (!IsEqualGUID(guid, GUID_EBFIME_DISPLAY_ATTR_INPUT)) {
        return E_INVALIDARG;
    }
    auto* pInfo = new (std::nothrow) EbfDisplayAttributeInfo();
    if (!pInfo) return E_OUTOFMEMORY;
    *ppInfo = pInfo;
    return S_OK;
}

// ============================================================================
// ITfCompartmentEventSink
// ============================================================================

STDMETHODIMP EbfTextService::OnChange(REFGUID rguid) {
    if (updatingCompartments_ || !threadMgr_) {
        return S_OK;
    }

    ITfCompartmentMgr* pCompMgr = nullptr;
    if (FAILED(threadMgr_->QueryInterface(IID_ITfCompartmentMgr, reinterpret_cast<void**>(&pCompMgr))) || !pCompMgr) {
        return S_OK;
    }

    if (IsEqualGUID(rguid, GUID_COMPARTMENT_KEYBOARD_OPENCLOSE)) {
        ITfCompartment* pComp = nullptr;
        if (SUCCEEDED(pCompMgr->GetCompartment(GUID_COMPARTMENT_KEYBOARD_OPENCLOSE, &pComp)) && pComp) {
            VARIANT var{};
            VariantInit(&var);
            if (SUCCEEDED(pComp->GetValue(&var)) && var.vt == VT_I4) {
                const bool shouldBeEnglish = (var.lVal == 0);
                if (engine_.IsEnglishMode() != shouldBeEnglish) {
                    const bool wasComposing = engine_.IsComposing();
                    engine_.SetEnglishMode(shouldBeEnglish);
                    if (wasComposing) {
                        CancelActiveComposition();
                    }
                    HideCandidateUI();
                    NotifyLangBarUpdate();
                }
            }
            VariantClear(&var);
            pComp->Release();
        }
    } else if (IsEqualGUID(rguid, GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION)) {
        ITfCompartment* pComp = nullptr;
        if (SUCCEEDED(pCompMgr->GetCompartment(GUID_COMPARTMENT_KEYBOARD_INPUTMODE_CONVERSION, &pComp)) && pComp) {
            VARIANT var{};
            VariantInit(&var);
            if (SUCCEEDED(pComp->GetValue(&var)) && var.vt == VT_I4) {
                const DWORD conv = static_cast<DWORD>(var.lVal);
                engine_.SetFullWidthChar((conv & TF_CONVERSIONMODE_FULLSHAPE) != 0);
                engine_.SetFullWidthPunct((conv & TF_CONVERSIONMODE_SYMBOL) != 0);
                NotifyLangBarUpdate();
            }
            VariantClear(&var);
            pComp->Release();
        }
    }

    pCompMgr->Release();
    return S_OK;
}

// ============================================================================
// ITfFunction / ITfFnConfigure / ITfFunctionProvider
// ============================================================================

STDMETHODIMP EbfTextService::GetDisplayName(BSTR* pbstrName) {
    if (!pbstrName) return E_INVALIDARG;
    *pbstrName = SysAllocString(L"超强两笔输入法设置");
    return *pbstrName ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP EbfTextService::Show(HWND hwndParent, LANGID /*langid*/, REFGUID /*rguidProfile*/) {
    OpenSettingsDialog(hwndParent);
    return S_OK;
}

STDMETHODIMP EbfTextService::GetType(GUID* pguid) {
    if (!pguid) return E_INVALIDARG;
    *pguid = CLSID_EBFIME;
    return S_OK;
}

STDMETHODIMP EbfTextService::GetDescription(BSTR* pbstrDesc) {
    if (!pbstrDesc) return E_INVALIDARG;
    *pbstrDesc = SysAllocString(L"超强两笔输入法");
    return *pbstrDesc ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP EbfTextService::GetFunction(REFGUID rguid, REFIID riid, IUnknown** ppunk) {
    if (!ppunk) return E_INVALIDARG;
    *ppunk = nullptr;
    if ((IsEqualGUID(rguid, GUID_NULL) || IsEqualGUID(rguid, CLSID_EBFIME)) &&
        IsEqualIID(riid, IID_ITfFnConfigure)) {
        return QueryInterface(IID_ITfFnConfigure, reinterpret_cast<void**>(ppunk));
    }
    return E_NOINTERFACE;
}

// ============================================================================
// ITfThreadMgrEventSink
// ============================================================================

STDMETHODIMP EbfTextService::OnInitDocumentMgr(ITfDocumentMgr*) { return S_OK; }
STDMETHODIMP EbfTextService::OnUninitDocumentMgr(ITfDocumentMgr*) { return S_OK; }

STDMETHODIMP EbfTextService::OnSetFocus(ITfDocumentMgr* pdimFocus, ITfDocumentMgr* pdimPrevFocus) {
    if (candUIElem_) {
        candUIElem_->SetDocumentMgr(pdimFocus);
    }
    if (pdimFocus != pdimPrevFocus) {
        CancelActiveComposition();
        engine_.ResetComposition();
        HideCandidateUI();
        shiftDownAlone_ = false;
    }
    if (pdimFocus) {
        ReloadSettingsIfChanged(false);
        SyncCompartmentsFromEngine();
        if (langBarBtn_) {
            langBarBtn_->Show(TRUE);
        }
        NotifyLangBarUpdate();
    }
    return S_OK;
}

STDMETHODIMP EbfTextService::OnPushContext(ITfContext*) { return S_OK; }
STDMETHODIMP EbfTextService::OnPopContext(ITfContext*) { return S_OK; }

// ============================================================================
// Key translation & ITfKeyEventSink
// ============================================================================

bool EbfTextService::TranslateKey(WPARAM wParam, LPARAM /*lParam*/, char& outCh,
                                  bool& outCtrl, bool& outAlt, bool& outWin, bool& outShift) const {
    outCtrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    outAlt = (GetKeyState(VK_MENU) & 0x8000) != 0;
    outWin = ((GetKeyState(VK_LWIN) & 0x8000) != 0) || ((GetKeyState(VK_RWIN) & 0x8000) != 0);
    outShift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool capsLock = (GetKeyState(VK_CAPITAL) & 0x0001) != 0;
    const bool numLock = (GetKeyState(VK_NUMLOCK) & 0x0001) != 0;
    outCh = 0;

    if (wParam >= 'A' && wParam <= 'Z') {
        const bool upper = capsLock ^ outShift;
        outCh = upper ? static_cast<char>(wParam) : static_cast<char>(wParam - 'A' + 'a');
        return true;
    }
    if (wParam >= '0' && wParam <= '9') {
        if (outShift) {
            static constexpr char kShiftedDigits[] = ")!@#$%^&*(";
            outCh = kShiftedDigits[wParam - '0'];
        } else {
            outCh = static_cast<char>(wParam);
        }
        return true;
    }
    if (wParam >= VK_NUMPAD0 && wParam <= VK_NUMPAD9 && numLock && !outShift) {
        outCh = static_cast<char>('0' + (wParam - VK_NUMPAD0));
        return true;
    }
    switch (wParam) {
    case VK_SPACE:      outCh = ' '; return true;
    case VK_OEM_3:      outCh = outShift ? '~' : '`'; return true;
    case VK_OEM_1:      outCh = outShift ? ':' : ';'; return true;
    case VK_OEM_COMMA:  outCh = outShift ? '<' : ','; return true;
    case VK_OEM_PERIOD: outCh = outShift ? '>' : '.'; return true;
    case VK_OEM_2:      outCh = outShift ? '?' : '/'; return true;
    case VK_OEM_MINUS:  outCh = outShift ? '_' : '-'; return true;
    case VK_OEM_PLUS:   outCh = outShift ? '+' : '='; return true;
    case VK_OEM_4:      outCh = outShift ? '{' : '['; return true;
    case VK_OEM_5:      outCh = outShift ? '|' : '\\'; return true;
    case VK_OEM_6:      outCh = outShift ? '}' : ']'; return true;
    case VK_OEM_7:      outCh = outShift ? '"' : '\''; return true;
    default:
        return false;
    }
}

STDMETHODIMP EbfTextService::OnSetFocus(BOOL fForeground) {
    if (!fForeground) {
        CancelActiveComposition();
        HideCandidateUI();
        engine_.ResetComposition();
        shiftDownAlone_ = false;
    } else {
        ReloadSettingsIfChanged(false);
        SyncCompartmentsFromEngine();
        if (langBarBtn_) {
            langBarBtn_->Show(TRUE);
        }
        NotifyLangBarUpdate();
    }
    return S_OK;
}

STDMETHODIMP EbfTextService::OnTestKeyDown(ITfContext* /*pic*/, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;

    char ch = 0;
    bool ctrl = false, alt = false, win = false, shift = false;
    TranslateKey(wParam, lParam, ch, ctrl, alt, win, shift);

    if (IsShiftKey(wParam)) {
        // Only arm on the initial press with no other modifiers held; holding/auto-repeat cancels tap detection.
        const bool isRepeat = (lParam & 0x40000000) != 0;
        shiftDownAlone_ = (!isRepeat && !ctrl && !alt && !win);
        return S_OK;
    }
    shiftDownAlone_ = false;

    *pfEaten = engine_.WillEatKey(static_cast<unsigned int>(wParam), ch, ctrl, alt, win, shift)
                   ? TRUE
                   : FALSE;
    return S_OK;
}

STDMETHODIMP EbfTextService::OnKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;

    char ch = 0;
    bool ctrl = false, alt = false, win = false, shift = false;
    TranslateKey(wParam, lParam, ch, ctrl, alt, win, shift);

    if (IsShiftKey(wParam)) {
        return S_OK;
    }
    shiftDownAlone_ = false;

    const bool wasFullWidthPunct = engine_.IsFullWidthPunct();
    const bool wasFullWidthChar = engine_.IsFullWidthChar();
    const KeyResult res = engine_.HandleKey(static_cast<unsigned int>(wParam), ch, ctrl, alt, win, shift);
    if (wasFullWidthPunct != engine_.IsFullWidthPunct() ||
        wasFullWidthChar != engine_.IsFullWidthChar()) {
        SyncCompartmentsFromEngine();
        NotifyLangBarUpdate();
    }

    switch (res.action) {
    case KeyAction::PassThrough:
        *pfEaten = FALSE;
        break;
    case KeyAction::Consume:
        *pfEaten = TRUE;
        break;
    case KeyAction::UpdateUI:
        *pfEaten = TRUE;
        RequestEditSession(pic, EditOp::UpdateComposition, engine_.GetPreeditString());
        break;
    case KeyAction::Commit:
        *pfEaten = TRUE;
        if (res.keepComposing) {
            RequestEditSession(pic, EditOp::CommitText, res.commitText, engine_.GetPreeditString());
        } else {
            RequestEditSession(pic, EditOp::CommitText, res.commitText, {}, composition_);
            ReleaseCompositionRef();
            HideCandidateUI();
        }
        break;
    case KeyAction::Cancel:
        *pfEaten = TRUE;
        CancelActiveComposition(pic);
        HideCandidateUI();
        break;
    }
    return S_OK;
}

STDMETHODIMP EbfTextService::OnTestKeyUp(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;

    // Handle Shift-tap here because returning FALSE from OnTestKeyUp means TSF will NOT call OnKeyUp,
    // and returning TRUE for VK_SHIFT key-up would leave Shift stuck down in apps and DirectX games.
    if (IsShiftKey(wParam)) {
        char ch = 0;
        bool ctrl = false, alt = false, win = false, shift = false;
        TranslateKey(wParam, lParam, ch, ctrl, alt, win, shift);
        if (shiftDownAlone_ && !ctrl && !alt && !win) {
            shiftDownAlone_ = false;
            const bool wasComposing = engine_.IsComposing();
            engine_.ToggleEnglishMode();
            SyncCompartmentsFromEngine();
            NotifyLangBarUpdate();
            if (wasComposing) {
                CancelActiveComposition(pic);
                HideCandidateUI();
            }
        } else {
            shiftDownAlone_ = false;
        }
    } else if (wParam == VK_CONTROL || wParam == VK_LCONTROL || wParam == VK_RCONTROL ||
               wParam == VK_MENU || wParam == VK_LMENU || wParam == VK_RMENU ||
               wParam == VK_LWIN || wParam == VK_RWIN) {
        shiftDownAlone_ = false;
    }
    return S_OK;
}

STDMETHODIMP EbfTextService::OnKeyUp(ITfContext*, WPARAM, LPARAM, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;
    return S_OK;
}

STDMETHODIMP EbfTextService::OnPreservedKey(ITfContext*, REFGUID, BOOL* pfEaten) {
    if (!pfEaten) return E_INVALIDARG;
    *pfEaten = FALSE;
    return S_OK;
}

STDMETHODIMP EbfTextService::OnCompositionTerminated(TfEditCookie, ITfComposition*) {
    ReleaseCompositionRef();
    engine_.ResetComposition();
    HideCandidateUI();
    return S_OK;
}

// ============================================================================
// Edit session helpers
// ============================================================================

void EbfTextService::RequestEditSession(ITfContext* pContext,
                                        EditOp op,
                                        const std::wstring& text,
                                        const std::wstring& nextPreedit,
                                        ITfComposition* targetComp) {
    if (!pContext) return;
    EbfEditSession* session = new (std::nothrow) EbfEditSession(this, pContext, op, text, nextPreedit, targetComp);
    if (!session) return;
    HRESULT hrSession = S_OK;
    pContext->RequestEditSession(clientId_, session, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
    session->Release();
}

void EbfTextService::CancelActiveComposition(ITfContext* fallbackContext) {
    ITfContext* ctx = compositionContext_ ? compositionContext_ : fallbackContext;
    if (ctx && (composition_ || fallbackContext)) {
        RequestEditSession(ctx, EditOp::CancelComposition, {}, {}, composition_);
    }
    ReleaseCompositionRef();
}

void EbfTextService::ReleaseCompositionRef() {
    if (composition_) {
        composition_->Release();
        composition_ = nullptr;
    }
    if (compositionContext_) {
        compositionContext_->Release();
        compositionContext_ = nullptr;
    }
}

void EbfTextService::ApplyDisplayAttribute(TfEditCookie ec, ITfContext* pContext, ITfRange* pRange) {
    if (!pContext || !pRange || inputAttrAtom_ == TF_INVALID_GUIDATOM) return;
    ITfProperty* pProp = nullptr;
    if (SUCCEEDED(pContext->GetProperty(GUID_PROP_ATTRIBUTE, &pProp)) && pProp) {
        VARIANT var{};
        var.vt = VT_I4;
        var.lVal = static_cast<LONG>(inputAttrAtom_);
        pProp->SetValue(ec, pRange, &var);
        pProp->Release();
    }
}

void EbfTextService::ClearDisplayAttribute(TfEditCookie ec, ITfContext* pContext, ITfRange* pRange) {
    if (!pContext || !pRange) return;
    ITfProperty* pProp = nullptr;
    if (SUCCEEDED(pContext->GetProperty(GUID_PROP_ATTRIBUTE, &pProp)) && pProp) {
        pProp->Clear(ec, pRange);
        pProp->Release();
    }
}

bool EbfTextService::StartComposition(TfEditCookie ec, ITfContext* pContext) {
    if (composition_ && compositionContext_ == pContext) {
        return true;
    }
    if (composition_ && compositionContext_ != pContext) {
        CancelActiveComposition();
    }

    ITfContextComposition* pCtxComp = nullptr;
    if (FAILED(pContext->QueryInterface(IID_ITfContextComposition, reinterpret_cast<void**>(&pCtxComp))) || !pCtxComp) {
        return false;
    }

    ITfInsertAtSelection* pInsert = nullptr;
    ITfRange* pRange = nullptr;
    if (SUCCEEDED(pContext->QueryInterface(IID_ITfInsertAtSelection, reinterpret_cast<void**>(&pInsert))) && pInsert) {
        pInsert->InsertTextAtSelection(ec, TF_IAS_QUERYONLY, nullptr, 0, &pRange);
        pInsert->Release();
    }

    if (pRange) {
        if (SUCCEEDED(pCtxComp->StartComposition(ec, pRange, static_cast<ITfCompositionSink*>(this), &composition_)) &&
            composition_) {
            compositionContext_ = pContext;
            compositionContext_->AddRef();
        }
        pRange->Release();
    }

    pCtxComp->Release();
    return composition_ != nullptr;
}

void EbfTextService::MoveCaretToEnd(TfEditCookie ec, ITfContext* pContext, ITfRange* pRange) {
    if (!pRange || !pContext) return;
    ITfRange* pEnd = nullptr;
    if (SUCCEEDED(pRange->Clone(&pEnd)) && pEnd) {
        pEnd->Collapse(ec, TF_ANCHOR_END);
        TF_SELECTION sel{};
        sel.range = pEnd;
        sel.style.ase = TF_AE_NONE;
        sel.style.fInterimChar = FALSE;
        pContext->SetSelection(ec, 1, &sel);
        pEnd->Release();
    }
}

void EbfTextService::EndComposition(TfEditCookie ec) {
    if (!composition_) return;
    composition_->EndComposition(ec);
    ReleaseCompositionRef();
}

void EbfTextService::DoUpdateComposition(TfEditCookie ec, ITfContext* pContext, const std::wstring& /*queuedPreedit*/) {
    if (!engine_.IsComposing()) {
        if (composition_ && compositionContext_ == pContext) {
            DoCancelComposition(ec, pContext, composition_);
        }
        HideCandidateUI();
        return;
    }
    const std::wstring currentPreedit = engine_.GetPreeditString();
    if (StartComposition(ec, pContext)) {
        ITfRange* pRange = nullptr;
        if (SUCCEEDED(composition_->GetRange(&pRange)) && pRange) {
            pRange->SetText(ec, 0, currentPreedit.c_str(), static_cast<LONG>(currentPreedit.size()));
            ApplyDisplayAttribute(ec, pContext, pRange);
            MoveCaretToEnd(ec, pContext, pRange);

            if (!IsUILessMode()) {
                // Query screen position for candidate window
                ITfContextView* pView = nullptr;
                if (SUCCEEDED(pContext->GetActiveView(&pView)) && pView) {
                    RECT rc{};
                    BOOL fClipped = FALSE;
                    if (SUCCEEDED(pView->GetTextExt(ec, pRange, &rc, &fClipped))) {
                        anchorRect_ = rc;
                    }
                    pView->Release();
                }
            }
            pRange->Release();
        }
    }

    if (engine_.IsComposing()) {
        ShowOrUpdateCandidateUI(pContext);
    }
}

void EbfTextService::DoCommitComposition(TfEditCookie ec,
                                         ITfContext* pContext,
                                         const std::wstring& commitText,
                                         const std::wstring& nextPreedit,
                                         ITfComposition* targetComp) {
    ITfComposition* comp = targetComp ? targetComp : ((compositionContext_ == pContext) ? composition_ : nullptr);
    if (comp) {
        ITfRange* pRange = nullptr;
        if (SUCCEEDED(comp->GetRange(&pRange)) && pRange) {
            ClearDisplayAttribute(ec, pContext, pRange);
            pRange->SetText(ec, 0, commitText.c_str(), static_cast<LONG>(commitText.size()));
            MoveCaretToEnd(ec, pContext, pRange);
            pRange->Release();
        }
        comp->EndComposition(ec);
        if (comp == composition_) {
            ReleaseCompositionRef();
        }
    } else if (!commitText.empty()) {
        if (composition_) {
            CancelActiveComposition();
        }
        ITfInsertAtSelection* pInsert = nullptr;
        ITfRange* pRange = nullptr;
        if (SUCCEEDED(pContext->QueryInterface(IID_ITfInsertAtSelection, reinterpret_cast<void**>(&pInsert))) && pInsert) {
            pInsert->InsertTextAtSelection(ec, 0, commitText.c_str(), static_cast<LONG>(commitText.size()), &pRange);
            if (pRange) {
                MoveCaretToEnd(ec, pContext, pRange);
                pRange->Release();
            }
            pInsert->Release();
        }
    }

    if (!nextPreedit.empty()) {
        DoUpdateComposition(ec, pContext, nextPreedit);
    }
}

void EbfTextService::DoCancelComposition(TfEditCookie ec, ITfContext* pContext, ITfComposition* targetComp) {
    ITfComposition* comp = targetComp ? targetComp : ((compositionContext_ == pContext) ? composition_ : nullptr);
    if (!comp) return;
    ITfRange* pRange = nullptr;
    if (SUCCEEDED(comp->GetRange(&pRange)) && pRange) {
        ClearDisplayAttribute(ec, pContext, pRange);
        pRange->SetText(ec, 0, L"", 0);
        pRange->Release();
    }
    comp->EndComposition(ec);
    if (comp == composition_) {
        ReleaseCompositionRef();
    }
}

void EbfTextService::DoQueryTextExt(TfEditCookie ec, ITfContext* pContext) {
    if (!composition_ || compositionContext_ != pContext) return;
    ITfRange* pRange = nullptr;
    if (SUCCEEDED(composition_->GetRange(&pRange)) && pRange) {
        ITfContextView* pView = nullptr;
        if (SUCCEEDED(pContext->GetActiveView(&pView)) && pView) {
            RECT rc{};
            BOOL fClipped = FALSE;
            if (SUCCEEDED(pView->GetTextExt(ec, pRange, &rc, &fClipped))) {
                anchorRect_ = rc;
            }
            pView->Release();
        }
        pRange->Release();
    }
}

// ============================================================================
// Candidate UI coordination (UILess for DirectX + Desktop Popup)
// ============================================================================

void EbfTextService::ShowOrUpdateCandidateUI(ITfContext* /*pContext*/) {
    const std::wstring preedit = engine_.GetPreeditString();
    const bool isQP = engine_.IsQuanPinMode();
    const auto& cands = engine_.GetCandidates();
    const size_t sel = engine_.GetSelectedIndex();
    const size_t pageSize = engine_.GetPageSize();

    bool showDesktopPopup = !IsUILessMode();

    if (uiElementMgr_ && candUIElem_) {
        candUIElem_->UpdateData(preedit, isQP, cands, sel, pageSize);
        DWORD id = candUIElem_->GetUIElementId();
        if (id == TF_INVALID_UIELEMENTID) {
            BOOL bShow = TRUE;
            DWORD newId = TF_INVALID_UIELEMENTID;
            if (SUCCEEDED(uiElementMgr_->BeginUIElement(candUIElem_, &bShow, &newId)) &&
                newId != TF_INVALID_UIELEMENTID) {
                if (IsUILessMode()) {
                    bShow = FALSE;
                }
                candUIElem_->SetUIElementId(newId);
                candUIElem_->SetShownInternal(bShow);
                showDesktopPopup = !IsUILessMode() && (bShow != FALSE);
            }
        } else {
            uiElementMgr_->UpdateUIElement(id);
            showDesktopPopup = !IsUILessMode() && (candUIElem_->IsShownInternal() != FALSE);
        }
    }

    if (showDesktopPopup) {
        candWindow_.UpdateAndShow(preedit, isQP, engine_.IsFullWidthChar(), cands, sel, pageSize, anchorRect_);
    } else {
        // DirectX game is rendering candidates natively via ITfCandidateListUIElement / UI-less mode
        candWindow_.Hide();
    }
}

void EbfTextService::HideCandidateUI() {
    candWindow_.Hide();
    anchorRect_ = {};
    if (candUIElem_) {
        candUIElem_->ClearData();
    }
    if (uiElementMgr_ && candUIElem_) {
        const DWORD id = candUIElem_->GetUIElementId();
        if (id != TF_INVALID_UIELEMENTID) {
            uiElementMgr_->EndUIElement(id);
            candUIElem_->SetUIElementId(TF_INVALID_UIELEMENTID);
            candUIElem_->SetShownInternal(FALSE);
        }
    }
}

void EbfTextService::OnUIElementShowChanged(BOOL bShow) {
    if (IsUILessMode() || !bShow || !engine_.IsComposing()) {
        candWindow_.Hide();
    } else {
        candWindow_.UpdateAndShow(engine_.GetPreeditString(),
                                  engine_.IsQuanPinMode(),
                                  engine_.IsFullWidthChar(),
                                  engine_.GetCandidates(),
                                  engine_.GetSelectedIndex(),
                                  engine_.GetPageSize(),
                                  anchorRect_);
    }
}

HRESULT EbfTextService::OnUIElementSetSelection(UINT nIndex) {
    if (!engine_.SetSelectedIndex(nIndex)) {
        return E_INVALIDARG;
    }
    if (candUIElem_) {
        candUIElem_->UpdateSelection(nIndex);
        const DWORD id = candUIElem_->GetUIElementId();
        if (uiElementMgr_ && id != TF_INVALID_UIELEMENTID) {
            uiElementMgr_->UpdateUIElement(id);
        }
    }
    if (!IsUILessMode() && (!candUIElem_ || candUIElem_->IsShownInternal())) {
        candWindow_.UpdateAndShow(engine_.GetPreeditString(),
                                  engine_.IsQuanPinMode(),
                                  engine_.IsFullWidthChar(),
                                  engine_.GetCandidates(),
                                  engine_.GetSelectedIndex(),
                                  engine_.GetPageSize(),
                                  anchorRect_);
    }
    return S_OK;
}

HRESULT EbfTextService::OnUIElementFinalize() {
    if (!engine_.IsComposing()) {
        return S_OK;
    }

    ITfContext* targetCtx = nullptr;
    if (compositionContext_) {
        targetCtx = compositionContext_;
        targetCtx->AddRef();
    } else if (threadMgr_) {
        ITfDocumentMgr* pDocMgr = nullptr;
        if (SUCCEEDED(threadMgr_->GetFocus(&pDocMgr)) && pDocMgr) {
            pDocMgr->GetTop(&targetCtx);
            pDocMgr->Release();
        }
    }

    const KeyResult res = engine_.FinalizeSelection();
    if (res.action == KeyAction::Commit) {
        if (targetCtx) {
            RequestEditSession(targetCtx, EditOp::CommitText, res.commitText, {}, composition_);
        }
        ReleaseCompositionRef();
    } else {
        CancelActiveComposition(targetCtx);
    }

    if (targetCtx) {
        targetCtx->Release();
    }
    HideCandidateUI();
    return S_OK;
}

HRESULT EbfTextService::OnUIElementAbort() {
    if (engine_.IsComposing()) {
        engine_.AbortComposition();
    }
    CancelActiveComposition();
    HideCandidateUI();
    return S_OK;
}

} // namespace ebf
