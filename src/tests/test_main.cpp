#include <windows.h>
#include <msctf.h>
#include <ctffunc.h>
#include <ctfutb.h>
#include <oleauto.h>
#include <psapi.h>

#include <chrono>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

#include "common/input_engine.h"
#include "common/mb_dict.h"
#include "common/settings.h"

namespace {

int g_passed = 0;
int g_failed = 0;

void Check(bool cond, const char* msg) {
    if (cond) {
        ++g_passed;
    } else {
        ++g_failed;
        std::printf("[FAIL] %s\n", msg);
    }
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

// ============================================================================
// Minimal deterministic mock TSF host for UI-less & COM lifecycle leak testing
// ============================================================================

class MockTsfRange final : public ITfRange {
public:
    explicit MockTsfRange(std::wstring* outText) : outText_(outText) {}

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_INVALIDARG;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfRange)) {
            *ppv = static_cast<ITfRange*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount)); }
    STDMETHODIMP_(ULONG) Release() override {
        const LONG c = InterlockedDecrement(&refCount);
        if (c == 0) delete this;
        return static_cast<ULONG>(c);
    }

    STDMETHODIMP GetText(TfEditCookie, DWORD, WCHAR*, ULONG, ULONG* pcch) override {
        if (pcch) *pcch = 0;
        return S_OK;
    }
    STDMETHODIMP SetText(TfEditCookie, DWORD, const WCHAR* pchText, LONG cch) override {
        if (outText_ && pchText && cch > 0) {
            outText_->assign(pchText, static_cast<size_t>(cch));
        }
        return S_OK;
    }
    STDMETHODIMP GetFormattedText(TfEditCookie, IDataObject**) override { return E_NOTIMPL; }
    STDMETHODIMP GetEmbedded(TfEditCookie, REFGUID, REFIID, IUnknown**) override { return E_NOTIMPL; }
    STDMETHODIMP InsertEmbedded(TfEditCookie, DWORD, IDataObject*) override { return E_NOTIMPL; }
    STDMETHODIMP ShiftStart(TfEditCookie, LONG, LONG*, const TF_HALTCOND*) override { return E_NOTIMPL; }
    STDMETHODIMP ShiftEnd(TfEditCookie, LONG, LONG*, const TF_HALTCOND*) override { return E_NOTIMPL; }
    STDMETHODIMP ShiftStartToRange(TfEditCookie, ITfRange*, TfAnchor) override { return E_NOTIMPL; }
    STDMETHODIMP ShiftEndToRange(TfEditCookie, ITfRange*, TfAnchor) override { return E_NOTIMPL; }
    STDMETHODIMP ShiftStartRegion(TfEditCookie, TfShiftDir, BOOL*) override { return E_NOTIMPL; }
    STDMETHODIMP ShiftEndRegion(TfEditCookie, TfShiftDir, BOOL*) override { return E_NOTIMPL; }
    STDMETHODIMP IsEmpty(TfEditCookie, BOOL* pfEmpty) override {
        if (pfEmpty) *pfEmpty = TRUE;
        return S_OK;
    }
    STDMETHODIMP Collapse(TfEditCookie, TfAnchor) override { return S_OK; }
    STDMETHODIMP IsEqualStart(TfEditCookie, ITfRange*, TfAnchor, BOOL*) override { return E_NOTIMPL; }
    STDMETHODIMP IsEqualEnd(TfEditCookie, ITfRange*, TfAnchor, BOOL*) override { return E_NOTIMPL; }
    STDMETHODIMP CompareStart(TfEditCookie, ITfRange*, TfAnchor, LONG*) override { return E_NOTIMPL; }
    STDMETHODIMP CompareEnd(TfEditCookie, ITfRange*, TfAnchor, LONG*) override { return E_NOTIMPL; }
    STDMETHODIMP AdjustForInsert(TfEditCookie, ULONG, BOOL*) override { return E_NOTIMPL; }
    STDMETHODIMP GetGravity(TfGravity*, TfGravity*) override { return E_NOTIMPL; }
    STDMETHODIMP SetGravity(TfEditCookie, TfGravity, TfGravity) override { return E_NOTIMPL; }
    STDMETHODIMP Clone(ITfRange** ppClone) override {
        if (!ppClone) return E_INVALIDARG;
        *ppClone = new MockTsfRange(outText_);
        return S_OK;
    }
    STDMETHODIMP GetContext(ITfContext**) override { return E_NOTIMPL; }

    LONG refCount = 1;
private:
    std::wstring* outText_ = nullptr;
};

class MockTsfContext final : public ITfContext, public ITfInsertAtSelection {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_INVALIDARG;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfContext)) {
            *ppv = static_cast<ITfContext*>(this);
        } else if (IsEqualIID(riid, IID_ITfInsertAtSelection)) {
            *ppv = static_cast<ITfInsertAtSelection*>(this);
        } else {
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount)); }
    STDMETHODIMP_(ULONG) Release() override { return static_cast<ULONG>(InterlockedDecrement(&refCount)); }

    STDMETHODIMP RequestEditSession(TfClientId, ITfEditSession* pes, DWORD, HRESULT* phrSession) override {
        if (failEditSession) {
            if (phrSession) *phrSession = TF_E_SYNCHRONOUS;
            return E_FAIL;
        }
        if (!pes) return E_INVALIDARG;
        const HRESULT hr = pes->DoEditSession(1);
        if (phrSession) *phrSession = hr;
        return S_OK;
    }
    STDMETHODIMP InWriteSession(TfClientId, BOOL* pf) override { if (pf) *pf = FALSE; return S_OK; }
    STDMETHODIMP GetSelection(TfEditCookie, ULONG, ULONG, TF_SELECTION*, ULONG* pcFetched) override {
        if (pcFetched) *pcFetched = 0;
        return S_OK;
    }
    STDMETHODIMP SetSelection(TfEditCookie, ULONG, const TF_SELECTION*) override { return S_OK; }
    STDMETHODIMP GetStart(TfEditCookie, ITfRange**) override { return E_NOTIMPL; }
    STDMETHODIMP GetEnd(TfEditCookie, ITfRange**) override { return E_NOTIMPL; }
    STDMETHODIMP GetActiveView(ITfContextView**) override { return E_NOTIMPL; }
    STDMETHODIMP EnumViews(IEnumTfContextViews**) override { return E_NOTIMPL; }
    STDMETHODIMP GetStatus(TF_STATUS* pdcs) override { if (pdcs) ZeroMemory(pdcs, sizeof(*pdcs)); return S_OK; }
    STDMETHODIMP GetProperty(REFGUID, ITfProperty**) override { return E_NOTIMPL; }
    STDMETHODIMP GetAppProperty(REFGUID, ITfReadOnlyProperty**) override { return E_NOTIMPL; }
    STDMETHODIMP TrackProperties(const GUID**, ULONG, const GUID**, ULONG, ITfReadOnlyProperty**) override { return E_NOTIMPL; }
    STDMETHODIMP EnumProperties(IEnumTfProperties**) override { return E_NOTIMPL; }
    STDMETHODIMP GetDocumentMgr(ITfDocumentMgr**) override { return E_NOTIMPL; }
    STDMETHODIMP CreateRangeBackup(TfEditCookie, ITfRange*, ITfRangeBackup**) override { return E_NOTIMPL; }

    STDMETHODIMP InsertTextAtSelection(TfEditCookie, DWORD dwFlags, const WCHAR* pchText, LONG cch, ITfRange** ppRange) override {
        if ((dwFlags & TF_IAS_QUERYONLY) == 0 && pchText && cch > 0) {
            committedText.assign(pchText, static_cast<size_t>(cch));
        }
        if (ppRange) {
            *ppRange = new MockTsfRange(&committedText);
        }
        return S_OK;
    }
    STDMETHODIMP InsertEmbeddedAtSelection(TfEditCookie, DWORD, IDataObject*, ITfRange**) override { return E_NOTIMPL; }

    LONG refCount = 1;
    bool failEditSession = false;
    std::wstring committedText;
};

class MockTsfDocMgr final : public ITfDocumentMgr {
public:
    explicit MockTsfDocMgr(ITfContext* topCtx) : topCtx_(topCtx) {}

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_INVALIDARG;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfDocumentMgr)) {
            *ppv = static_cast<ITfDocumentMgr*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount)); }
    STDMETHODIMP_(ULONG) Release() override { return static_cast<ULONG>(InterlockedDecrement(&refCount)); }

    STDMETHODIMP CreateContext(TfClientId, DWORD, IUnknown*, ITfContext**, TfEditCookie*) override { return E_NOTIMPL; }
    STDMETHODIMP Push(ITfContext*) override { return E_NOTIMPL; }
    STDMETHODIMP Pop(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP GetTop(ITfContext** ppic) override {
        if (!ppic) return E_INVALIDARG;
        *ppic = topCtx_;
        if (topCtx_) {
            topCtx_->AddRef();
            return S_OK;
        }
        return E_FAIL;
    }
    STDMETHODIMP GetBase(ITfContext** ppic) override { return GetTop(ppic); }
    STDMETHODIMP EnumContexts(IEnumTfContexts**) override { return E_NOTIMPL; }

    LONG refCount = 1;
private:
    ITfContext* topCtx_ = nullptr;
};

class MockTsfThreadMgr final : public ITfThreadMgr,
                               public ITfUIElementMgr,
                               public ITfSource,
                               public ITfLangBarItemMgr {
public:
    explicit MockTsfThreadMgr(ITfDocumentMgr* focusDoc) : focusDoc_(focusDoc) {}
    ~MockTsfThreadMgr() {
        if (activeElem) {
            activeElem->Release();
            activeElem = nullptr;
        }
    }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_INVALIDARG;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfThreadMgr)) {
            *ppv = static_cast<ITfThreadMgr*>(this);
        } else if (IsEqualIID(riid, IID_ITfUIElementMgr)) {
            *ppv = static_cast<ITfUIElementMgr*>(this);
        } else if (IsEqualIID(riid, IID_ITfSource)) {
            *ppv = static_cast<ITfSource*>(this);
        } else if (IsEqualIID(riid, IID_ITfLangBarItemMgr)) {
            *ppv = static_cast<ITfLangBarItemMgr*>(this);
        } else {
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refCount)); }
    STDMETHODIMP_(ULONG) Release() override { return static_cast<ULONG>(InterlockedDecrement(&refCount)); }

    // ITfThreadMgr
    STDMETHODIMP Activate(TfClientId* ptid) override { if (ptid) *ptid = 1; return S_OK; }
    STDMETHODIMP Deactivate() override { return S_OK; }
    STDMETHODIMP CreateDocumentMgr(ITfDocumentMgr**) override { return E_NOTIMPL; }
    STDMETHODIMP EnumDocumentMgrs(IEnumTfDocumentMgrs**) override { return E_NOTIMPL; }
    STDMETHODIMP GetFocus(ITfDocumentMgr** ppdimFocus) override {
        if (!ppdimFocus) return E_INVALIDARG;
        *ppdimFocus = focusDoc_;
        if (focusDoc_) {
            focusDoc_->AddRef();
            return S_OK;
        }
        return E_FAIL;
    }
    STDMETHODIMP SetFocus(ITfDocumentMgr*) override { return S_OK; }
    STDMETHODIMP AssociateFocus(HWND, ITfDocumentMgr*, ITfDocumentMgr**) override { return E_NOTIMPL; }
    STDMETHODIMP IsThreadFocus(BOOL* pf) override { if (pf) *pf = TRUE; return S_OK; }
    STDMETHODIMP GetFunctionProvider(REFCLSID, ITfFunctionProvider**) override { return E_NOTIMPL; }
    STDMETHODIMP EnumFunctionProviders(IEnumTfFunctionProviders**) override { return E_NOTIMPL; }
    STDMETHODIMP GetGlobalCompartment(ITfCompartmentMgr**) override { return E_NOTIMPL; }

    // ITfUIElementMgr
    STDMETHODIMP BeginUIElement(ITfUIElement* pElement, BOOL* pbShow, DWORD* pdwUIElementId) override {
        if (!pElement || !pbShow || !pdwUIElementId) return E_INVALIDARG;
        if (activeElem) {
            activeElem->Release();
            activeElem = nullptr;
        }
        activeElem = pElement;
        activeElem->AddRef();
        *pdwUIElementId = nextElemId++;
        activeElemId = *pdwUIElementId;
        *pbShow = forceKeepShowTrue ? TRUE : FALSE;
        ++beginCount;
        return S_OK;
    }
    STDMETHODIMP UpdateUIElement(DWORD) override {
        ++updateCount;
        return S_OK;
    }
    STDMETHODIMP EndUIElement(DWORD dwUIElementId) override {
        ++endCount;
        if (activeElemId == dwUIElementId) {
            activeElemId = TF_INVALID_UIELEMENTID;
            if (activeElem) {
                activeElem->Release();
                activeElem = nullptr;
            }
        }
        return S_OK;
    }
    STDMETHODIMP GetUIElement(DWORD dwUIElementId, ITfUIElement** ppElement) override {
        if (!ppElement) return E_INVALIDARG;
        *ppElement = nullptr;
        if (activeElem && activeElemId == dwUIElementId) {
            *ppElement = activeElem;
            activeElem->AddRef();
            return S_OK;
        }
        return E_FAIL;
    }
    STDMETHODIMP EnumUIElements(IEnumTfUIElements**) override { return E_NOTIMPL; }

    // ITfSource
    STDMETHODIMP AdviseSink(REFIID, IUnknown*, DWORD* pdwCookie) override {
        if (pdwCookie) *pdwCookie = nextCookie++;
        return S_OK;
    }
    STDMETHODIMP UnadviseSink(DWORD) override { return S_OK; }

    // ITfLangBarItemMgr
    STDMETHODIMP EnumItems(IEnumTfLangBarItems**) override { return E_NOTIMPL; }
    STDMETHODIMP GetItem(REFGUID, ITfLangBarItem**) override { return E_NOTIMPL; }
    STDMETHODIMP AddItem(ITfLangBarItem*) override { ++langBarAddCount; return S_OK; }
    STDMETHODIMP RemoveItem(ITfLangBarItem*) override { ++langBarRemoveCount; return S_OK; }
    STDMETHODIMP AdviseItemSink(ITfLangBarItemSink*, DWORD*, REFGUID) override { return E_NOTIMPL; }
    STDMETHODIMP UnadviseItemSink(DWORD) override { return E_NOTIMPL; }
    STDMETHODIMP GetItemFloatingRect(DWORD, REFGUID, RECT*) override { return E_NOTIMPL; }
    STDMETHODIMP GetItemsStatus(ULONG, const GUID*, DWORD*) override { return E_NOTIMPL; }
    STDMETHODIMP GetItemNum(ULONG* pulCount) override { if (pulCount) *pulCount = 0; return S_OK; }
    STDMETHODIMP GetItems(ULONG, ITfLangBarItem**, TF_LANGBARITEMINFO*, DWORD*, ULONG*) override { return E_NOTIMPL; }
    STDMETHODIMP AdviseItemsSink(ULONG, ITfLangBarItemSink**, const GUID*, DWORD*) override { return E_NOTIMPL; }
    STDMETHODIMP UnadviseItemsSink(ULONG, DWORD*) override { return E_NOTIMPL; }

    LONG refCount = 1;
    bool forceKeepShowTrue = false;
    DWORD nextElemId = 1;
    DWORD activeElemId = TF_INVALID_UIELEMENTID;
    ITfUIElement* activeElem = nullptr;
    DWORD nextCookie = 100;
    int beginCount = 0;
    int updateCount = 0;
    int endCount = 0;
    int langBarAddCount = 0;
    int langBarRemoveCount = 0;
private:
    ITfDocumentMgr* focusDoc_ = nullptr;
};

} // namespace

int wmain(int argc, wchar_t** argv) {
    SetConsoleOutputCP(CP_UTF8);

    std::wstring erbiPath = (argc >= 2) ? argv[1] : L"cqlb.mb";
    std::wstring qpPath = (argc >= 3) ? argv[2] : L"quanpin.mb";
    std::wstring punctPath = (argc >= 4) ? argv[3] : L"punct.mb";

    ebf::MBDict erbi;
    ebf::MBDict qp;
    ebf::MBDict punct;
    Check(erbi.Load(erbiPath), "Load cqlb.mb");
    Check(qp.Load(qpPath), "Load quanpin.mb");
    Check(punct.Load(punctPath), "Load punct.mb");
    if (!erbi.IsLoaded() || !qp.IsLoaded() || !punct.IsLoaded()) {
        std::printf("Passed: %d, Failed: %d\n", g_passed, g_failed);
        return 1;
    }

    std::printf("Loaded cqlb.mb (%u entries), quanpin.mb (%u entries), punct.mb (%u entries)\n",
                erbi.EntryCount(), qp.EntryCount(), punct.EntryCount());

    // 1. Dictionary lookup & deduplication tests
    {
        auto rA = erbi.Query("a", 20);
        Check(!rA.empty(), "Erbi query 'a' non-empty");
        Check(rA[0].word == L"安" && rA[0].isExact, "Erbi query 'a' first exact match is '安'");

        auto rAComma = erbi.Query("a,", 20);
        Check(!rAComma.empty(), "Erbi query 'a,' non-empty");
        Check(rAComma[0].word == L"嫒", "Erbi query 'a,' first match is '嫒'");

        // Verify deduplication for 'a,' (since 嫒 appears as a,, a,r, a,rk)
        int aiCount = 0;
        for (const auto& item : rAComma) {
            if (item.word == L"嫒") ++aiCount;
        }
        Check(aiCount == 1, "Erbi query 'a,' deduplicates '嫒'");

        auto rQpA = qp.Query("a", 20);
        Check(!rQpA.empty(), "QuanPin query 'a' non-empty");
        Check(rQpA[0].word == L"啊", "QuanPin query 'a' first match is '啊'");
    }

    // 2. InputEngine punctuation rules (half-width mode)
    {
        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);
        engine.SetFullWidthPunct(false);

        // Idle + ',' -> PassThrough (does NOT trigger composition)
        Check(!engine.WillEatKey(VK_OEM_COMMA, ',', false, false, false, false),
              "Half-width WillEatKey idle ',' is false");
        auto res = engine.HandleChar(',');
        Check(res.action == ebf::KeyAction::PassThrough, "Half-width idle ',' returns PassThrough");
        Check(!engine.IsComposing(), "Half-width idle ',' does not enter composition");

        // Same for ';', '.', '/'
        Check(engine.HandleChar(';').action == ebf::KeyAction::PassThrough, "Half-width idle ';' PassThrough");
        Check(engine.HandleChar('.').action == ebf::KeyAction::PassThrough, "Half-width idle '.' PassThrough");
        Check(engine.HandleChar('/').action == ebf::KeyAction::PassThrough, "Half-width idle '/' PassThrough");

        // 'a' + ',' -> matches 'a,', stays composing
        res = engine.HandleChar('a');
        Check(res.action == ebf::KeyAction::UpdateUI, "'a' starts composition");
        Check(engine.GetPreeditString() == L"a", "Preedit is 'a'");

        res = engine.HandleChar(',');
        Check(res.action == ebf::KeyAction::UpdateUI, "'a' + ',' matches code 'a,' and stays composing");
        Check(engine.GetCodeBuffer() == "a,", "Code buffer is 'a,'");
        Check(!engine.GetCandidates().empty() && engine.GetCandidates()[0].word == L"嫒",
              "First candidate for 'a,' is '嫒'");

        // Test guaranteed no-match sequence: pick a punct char that extends to no match.
        std::string cur = engine.GetCodeBuffer();
        char noMatchPunct = 0;
        for (char p : {'.', '/', ';', ','}) {
            if (!erbi.HasAnyMatch(cur + p)) {
                noMatchPunct = p;
                break;
            }
        }
        Check(noMatchPunct != 0, "Found punctuation with no match after 'a,'");
        if (noMatchPunct != 0) {
            std::wstring expected = engine.GetCandidates()[0].word + static_cast<wchar_t>(noMatchPunct);
            res = engine.HandleChar(noMatchPunct);
            Check(res.action == ebf::KeyAction::Commit && !res.keepComposing,
                  "Half-width no-match trailing punct commits first candidate + punct");
            Check(res.commitText == expected, "Half-width committed text matches firstCandidate + punct");
            Check(!engine.IsComposing(), "Composition cleared after punct commit");
        }
    }

    // 2b. Full-width punctuation table (punct.mb) + Ctrl+. toggle
    {
        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);
        Check(engine.IsFullWidthPunct(), "Default mode is full-width punctuation");

        // Idle mapped punctuation commits full-width symbol without entering composition
        auto res = engine.HandleChar(',');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"，", "Full-width idle ',' -> '，'");
        Check(!engine.IsComposing(), "Full-width idle ',' does not enter composition");
        Check(engine.HandleChar('.').commitText == L"。", "Full-width idle '.' -> '。'");
        Check(engine.HandleChar(';').commitText == L"；", "Full-width idle ';' -> '；'");
        Check(engine.HandleChar('?').commitText == L"？", "Full-width idle '?' -> '？'");
        Check(engine.HandleChar('<').commitText == L"《", "Full-width idle '<' -> '《'");
        Check(engine.HandleChar('>').commitText == L"》", "Full-width idle '>' -> '》'");
        Check(engine.HandleChar('\\').commitText == L"、", "Full-width idle '\\' -> '、'");
        Check(engine.HandleChar('^').commitText == L"……", "Full-width idle '^' -> '……'");
        Check(engine.HandleChar('_').commitText == L"——", "Full-width idle '_' -> '——'");

        // Paired quotes alternate open/close
        Check(engine.HandleChar('"').commitText == L"“", "Full-width '\"' 1st -> '“'");
        Check(engine.HandleChar('"').commitText == L"”", "Full-width '\"' 2nd -> '”'");
        Check(engine.HandleChar('"').commitText == L"“", "Full-width '\"' 3rd -> '“'");
        Check(engine.HandleChar('\'').commitText == L"‘", "Full-width '\'' 1st -> '‘'");
        Check(engine.HandleChar('\'').commitText == L"’", "Full-width '\'' 2nd -> '’'");

        // Composing 'a' + ',' still matches Erbi 'a,'
        engine.HandleChar('a');
        res = engine.HandleChar(',');
        Check(res.action == ebf::KeyAction::UpdateUI && engine.GetCodeBuffer() == "a,",
              "Full-width composing 'a' + ',' still enters Erbi 'a,'");
        // No-match trailing punct commits first candidate + full-width punct
        std::wstring expectedWord = engine.GetCandidates()[0].word;
        res = engine.HandleChar('.');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == expectedWord + L"。",
              "Full-width composing 'a,' + '.' commits firstCandidate + '。'");

        // QuanPin `a + ',' commits 啊，
        engine.HandleChar('`');
        engine.HandleChar('a');
        res = engine.HandleChar(',');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"啊，",
              "Full-width `a, commits '啊，'");

        // Ctrl + . toggles to half-width
        Check(engine.WillEatKey(VK_OEM_PERIOD, '.', true, false, false, false), "WillEatKey Ctrl+. is true");
        res = engine.HandleKey(VK_OEM_PERIOD, '.', true, false, false, false);
        Check(res.action == ebf::KeyAction::Consume && !engine.IsFullWidthPunct(),
              "Ctrl+. toggles to half-width");
        Check(engine.HandleChar(',').action == ebf::KeyAction::PassThrough,
              "After Ctrl+., idle ',' is PassThrough");
    }

    // 3. QuanPin mode via '`' (half-width punct check)
    {
        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);
        engine.SetFullWidthPunct(false);

        auto res = engine.HandleChar('`');
        Check(res.action == ebf::KeyAction::UpdateUI && engine.IsQuanPinMode(),
              "Backtick enters QuanPin mode");
        Check(engine.GetPreeditString() == L"`", "Preedit shows '`'");

        res = engine.HandleChar('a');
        Check(res.action == ebf::KeyAction::UpdateUI, "`a updates UI");
        Check(engine.GetPreeditString() == L"`a", "Preedit shows '`a'");
        Check(!engine.GetCandidates().empty() && engine.GetCandidates()[0].word == L"啊",
              "First candidate for `a is '啊'");

        // Space commits selected candidate
        res = engine.HandleChar(' ');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"啊",
              "Space commits '啊' from QuanPin mode");
        Check(!engine.IsComposing() && !engine.IsQuanPinMode(),
              "QuanPin mode cleared after commit");

        // Double backtick commits literal '`'
        engine.HandleChar('`');
        res = engine.HandleChar('`');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"`",
              "Double backtick commits literal '`'");

        // QuanPin + ',' commits first candidate + ','
        engine.HandleChar('`');
        engine.HandleChar('a');
        res = engine.HandleChar(',');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"啊,",
              "`a, commits '啊,'");
    }

    // 4. Selection, Escape, Backspace, Enter, English mode
    {
        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp);

        engine.HandleChar('a');
        auto res = engine.HandleChar('1');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"安",
              "'1' commits first candidate '安'");

        engine.HandleChar('a');
        engine.HandleChar('o');
        res = engine.HandleChar('\b');
        Check(res.action == ebf::KeyAction::UpdateUI && engine.GetCodeBuffer() == "a",
              "Backspace pops last code char");
        res = engine.HandleChar('\b');
        Check(res.action == ebf::KeyAction::Cancel && !engine.IsComposing(),
              "Backspace on last char cancels composition");

        engine.HandleChar('a');
        res = engine.HandleChar('\r');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"a",
              "Enter commits raw code");

        engine.ToggleEnglishMode();
        Check(engine.IsEnglishMode(), "ToggleEnglishMode enables English mode");
        Check(engine.HandleChar('a').action == ebf::KeyAction::PassThrough,
              "English mode passes through 'a'");
        engine.ToggleEnglishMode();
        Check(!engine.IsEnglishMode(), "ToggleEnglishMode returns to Chinese mode");
    }

    // 4b. Regression tests for CapsLock / '0' / unmapped symbol leaks during composition
    {
        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);

        // Idle + uppercase 'A' (CapsLock or Shift) -> PassThrough
        auto res = engine.HandleKey('A', 'A', false, false, false, false);
        Check(res.action == ebf::KeyAction::PassThrough, "Idle uppercase 'A' passes through");

        // Composing + '0' -> Consume (never leaks '0')
        engine.HandleChar('a');
        Check(engine.WillEatKey('0', '0', false, false, false, false), "Composing WillEatKey '0' is true");
        res = engine.HandleKey('0', '0', false, false, false, false);
        Check(res.action == ebf::KeyAction::Consume && engine.IsComposing(),
              "Composing '0' is consumed and stays composing");

        // Composing + uppercase 'A' -> commits first candidate + 'A'
        Check(engine.WillEatKey('A', 'A', false, false, false, true), "Composing WillEatKey uppercase 'A' is true");
        res = engine.HandleKey('A', 'A', false, false, false, true);
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"安A" && !engine.IsComposing(),
              "Composing uppercase 'A' commits '安A' and clears composition");

        // Composing + unmapped symbol '@' -> commits first candidate + '@'
        engine.HandleChar('a');
        Check(engine.WillEatKey('2', '@', false, false, false, true), "Composing WillEatKey '@' is true");
        res = engine.HandleKey('2', '@', false, false, false, true);
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"安@" && !engine.IsComposing(),
              "Composing '@' commits '安@' and clears composition");

        // Composing + '%' -> commits first candidate + '%'
        engine.HandleChar('a');
        res = engine.HandleKey('5', '%', false, false, false, true);
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"安%" && !engine.IsComposing(),
              "Composing '%' commits '安%' and clears composition");
    }

    // 4c. Unique terminal candidate auto-commit (no longer prefix extension)
    {
        Check(erbi.HasLongerMatch("a,s"), "HasLongerMatch('a,s') is true because 'a,sg' exists");
        Check(!erbi.HasLongerMatch("a,sg"), "HasLongerMatch('a,sg') is false");
        Check(erbi.HasLongerMatch("abr"), "HasLongerMatch('abr') is true");
        Check(!erbi.HasLongerMatch("abr/"), "HasLongerMatch('abr/') is false");

        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);

        // a,s stays composing (since a,sg exists); adding g auto-commits 媪
        engine.HandleChar('a');
        engine.HandleChar(',');
        auto res = engine.HandleChar('s');
        Check(res.action == ebf::KeyAction::UpdateUI && engine.IsComposing(),
              "'a,s' stays composing because 'a,sg' exists");
        res = engine.HandleChar('g');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"媪" && !engine.IsComposing(),
              "'a,sg' auto-commits unique terminal candidate '媪'");

        // ao,z auto-commits 安
        engine.HandleChar('a');
        engine.HandleChar('o');
        engine.HandleChar(',');
        res = engine.HandleChar('z');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"安" && !engine.IsComposing(),
              "'ao,z' auto-commits unique terminal candidate '安'");

        // abr stays composing; '/' (abr/) auto-commits 艾绒
        engine.HandleChar('a');
        engine.HandleChar('b');
        res = engine.HandleChar('r');
        Check(res.action == ebf::KeyAction::UpdateUI && engine.IsComposing(),
              "'abr' stays composing because 'abr/' and 'abrs' exist");
        res = engine.HandleChar('/');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"艾绒" && !engine.IsComposing(),
              "'abr/' auto-commits unique terminal candidate '艾绒'");

        // aoxp has multiple 4-code candidates (安心 / 安详) -> stays composing
        engine.HandleChar('a');
        engine.HandleChar('o');
        engine.HandleChar('x');
        res = engine.HandleChar('p');
        Check(res.action == ebf::KeyAction::UpdateUI && engine.IsComposing() && engine.GetCandidates().size() >= 2,
              "'aoxp' with multiple candidates stays composing");
    }

    // 4d. Shift + Space full-width text mode (independent of Ctrl + . punctuation mode)
    {
        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);
        engine.SetFullWidthPunct(false); // half-width punctuation

        Check(!engine.IsFullWidthChar(), "Default full-width char mode is false (half-width)");
        Check(engine.WillEatKey(VK_SPACE, ' ', false, false, false, true),
              "WillEatKey Shift+Space is true");
        auto res = engine.HandleKey(VK_SPACE, ' ', false, false, false, true);
        Check(res.action == ebf::KeyAction::Consume && engine.IsFullWidthChar(),
              "Shift+Space toggles full-width char mode ON");
        Check(!engine.IsFullWidthPunct(),
              "Shift+Space does not affect Ctrl+. punctuation mode");

        // Chinese mode + full-width text + half-width punct
        res = engine.HandleKey(VK_SPACE, ' ', false, false, false, false);
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"\x3000",
              "Full-width Space commits U+3000");
        Check(engine.HandleChar('1').commitText == L"１", "Full-width '1' commits '１'");
        Check(engine.HandleChar('0').commitText == L"０", "Full-width '0' commits '０'");
        Check(engine.HandleChar('A').commitText == L"Ａ", "Full-width 'A' commits 'Ａ'");
        Check(engine.HandleChar(',').action == ebf::KeyAction::PassThrough,
              "Half-width ',' remains PassThrough even when full-width text is ON");

        // Composing 'a' + Enter commits full-width 'ａ'
        engine.HandleChar('a');
        res = engine.HandleChar('\r');
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"ａ",
              "Composing 'a' + Enter commits full-width 'ａ'");

        // Composing 'a' + uppercase 'A' commits '安Ａ'
        engine.HandleChar('a');
        res = engine.HandleKey('A', 'A', false, false, false, true);
        Check(res.action == ebf::KeyAction::Commit && res.commitText == L"安Ａ",
              "Composing 'a' + 'A' commits '安Ａ' in full-width text mode");

        // English mode + full-width text
        engine.ToggleEnglishMode();
        Check(engine.HandleChar('a').commitText == L"ａ", "English full-width 'a' -> 'ａ'");
        Check(engine.HandleChar('Z').commitText == L"Ｚ", "English full-width 'Z' -> 'Ｚ'");
        Check(engine.HandleChar('5').commitText == L"５", "English full-width '5' -> '５'");
        Check(engine.HandleKey(VK_SPACE, ' ', false, false, false, false).commitText == L"\x3000",
              "English full-width Space -> U+3000");
        Check(engine.HandleChar(',').action == ebf::KeyAction::PassThrough,
              "English full-width mode leaves ',' PassThrough");

        // Toggle back OFF via Shift+Space in English mode
        res = engine.HandleKey(VK_SPACE, ' ', false, false, false, true);
        Check(res.action == ebf::KeyAction::Consume && !engine.IsFullWidthChar(),
              "Shift+Space toggles full-width char mode OFF in English mode");
        Check(engine.HandleChar('a').action == ebf::KeyAction::PassThrough,
              "English half-width 'a' returns PassThrough");
    }

    // 4e. Settings persistence & autoCommitUnique toggle
    {
        constexpr wchar_t kTestKey[] = L"Software\\EBFIME_UnitTest";
        ebf::EbfSettings ws;
        ws.defaultEnglish = true;
        ws.defaultFullWidthPunct = false;
        ws.defaultFullWidthChar = true;
        ws.autoCommitUnique = false;
        ws.pageSize = 7;
        Check(ebf::SaveSettings(ws, kTestKey), "SaveSettings to test registry key succeeds");
        const ebf::EbfSettings rs = ebf::LoadSettings(kTestKey);
        Check(rs.defaultEnglish && !rs.defaultFullWidthPunct && rs.defaultFullWidthChar &&
              !rs.autoCommitUnique && rs.pageSize == 7 && rs.configVersion >= 1,
              "LoadSettings round-trips all fields accurately");
        RegDeleteKeyW(HKEY_CURRENT_USER, kTestKey);

        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);
        engine.SetAutoCommitUnique(false);
        engine.HandleChar('a');
        engine.HandleChar('o');
        engine.HandleChar(',');
        auto res = engine.HandleChar('z');
        Check(res.action == ebf::KeyAction::UpdateUI && engine.IsComposing(),
              "When autoCommitUnique is false, 'ao,z' stays composing");
    }

    // 4f. InputEngine UI-less helpers: SetSelectedIndex, FinalizeSelection, AbortComposition, ShrinkBuffers
    {
        ebf::InputEngine engine;
        engine.SetDicts(&erbi, &qp, &punct);

        Check(!engine.SetSelectedIndex(0), "SetSelectedIndex returns false when idle");
        Check(engine.FinalizeSelection().action == ebf::KeyAction::PassThrough,
              "FinalizeSelection returns PassThrough when idle");
        Check(engine.AbortComposition().action == ebf::KeyAction::PassThrough,
              "AbortComposition returns PassThrough when idle");

        engine.HandleChar('a');
        Check(engine.GetCandidates().size() >= 3, "Erbi 'a' has at least 3 candidates");
        Check(!engine.SetSelectedIndex(9999), "SetSelectedIndex rejects out-of-range index");
        Check(engine.SetSelectedIndex(2) && engine.GetSelectedIndex() == 2,
              "SetSelectedIndex selects valid candidate index");
        const std::wstring expected = engine.GetCandidates()[2].word;
        auto res = engine.FinalizeSelection();
        Check(res.action == ebf::KeyAction::Commit && res.commitText == expected && !engine.IsComposing(),
              "FinalizeSelection commits currently selected candidate");

        engine.HandleChar('a');
        res = engine.AbortComposition();
        Check(res.action == ebf::KeyAction::Cancel && !engine.IsComposing(),
              "AbortComposition cancels active composition");

        engine.HandleChar('`');
        res = engine.FinalizeSelection();
        Check(res.action == ebf::KeyAction::Cancel && !engine.IsComposing(),
              "FinalizeSelection on bare QuanPin cancels composition");

        engine.ShrinkBuffers();
        Check(!engine.IsComposing() && engine.GetCodeBuffer().empty() && engine.GetCandidates().empty(),
              "ShrinkBuffers clears composition cleanly");
    }

    // 5. Speed benchmark: 10,000 queries
    {
        const std::vector<std::string> probes = {
            "a", "a,", "ao", "b", "ba", "c", "d", "e", "f", "g",
            "h", "i", "j", "k", "l", "m", "n", "o", "p", "q",
            "r", "s", "t", "u", "v", "w", "x", "y", "z", "zh"
        };
        volatile size_t sink = 0;
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 10000; ++i) {
            const auto& p = probes[static_cast<size_t>(i) % probes.size()];
            sink += erbi.HasAnyMatch(p) ? 1 : 0;
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double msHas = std::chrono::duration<double, std::milli>(t1 - t0).count();

        const auto t2 = std::chrono::steady_clock::now();
        for (int i = 0; i < 1000; ++i) {
            const auto& p = probes[static_cast<size_t>(i) % probes.size()];
            auto res = erbi.Query(p, 9);
            sink += res.size();
        }
        const auto t3 = std::chrono::steady_clock::now();
        const double msQuery = std::chrono::duration<double, std::milli>(t3 - t2).count();

        std::printf("Benchmark: 10,000 HasAnyMatch = %.2f ms (%.3f us/op); 1,000 Query(9) = %.2f ms (%.2f us/op)\n",
                    msHas, (msHas * 1000.0) / 10000.0, msQuery, (msQuery * 1000.0) / 1000.0);
        Check(msHas < 50.0, "10,000 HasAnyMatch under 50 ms");
        (void)sink;
    }

    // 6. Memory, Handle, and COM Reference-Count Leak Stress Tests
    {
        // 6a. MBDict Load/Unload handle leak check (300 cycles)
        {
            ebf::MBDict tmp;
            if (tmp.Load(erbiPath)) {
                (void)tmp.Query("a,", 9);
                tmp.Unload();
            }
            DWORD hBefore = 0;
            GetProcessHandleCount(GetCurrentProcess(), &hBefore);
            for (int i = 0; i < 300; ++i) {
                if (tmp.Load(erbiPath)) {
                    (void)tmp.Query("a,", 9);
                    (void)tmp.HasLongerMatch("a,s");
                    tmp.Unload();
                }
            }
            DWORD hAfter = 0;
            GetProcessHandleCount(GetCurrentProcess(), &hAfter);
            std::printf("Leak Check [MBDict Handles]: before=%lu, after=%lu, delta=%ld\n",
                        hBefore, hAfter, static_cast<long>(hAfter) - static_cast<long>(hBefore));
            Check(hAfter == hBefore, "MBDict 300 Load/Unload cycles leak 0 handles");
        }

        // 6b. COM RefCount (DllCanUnloadNow) & Heap (PrivateUsage) stress test
        wchar_t exePath[MAX_PATH * 2]{};
        GetModuleFileNameW(nullptr, exePath, static_cast<DWORD>(sizeof(exePath) / sizeof(exePath[0])));
        std::wstring dllPath(exePath);
        const size_t slash = dllPath.find_last_of(L"\\/");
        dllPath = (slash != std::wstring::npos ? dllPath.substr(0, slash) : L".") + L"\\EBFIME64.dll";

        const HRESULT hrCo = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        const bool needCoUninit = SUCCEEDED(hrCo);

        HMODULE hIme = LoadLibraryW(dllPath.c_str());
        if (hIme) {
            using DllGetClassObjectFn = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, void**);
            using DllCanUnloadNowFn = HRESULT(STDAPICALLTYPE*)();
            auto pfnGetClassObj = reinterpret_cast<DllGetClassObjectFn>(GetProcAddress(hIme, "DllGetClassObject"));
            auto pfnCanUnload = reinterpret_cast<DllCanUnloadNowFn>(GetProcAddress(hIme, "DllCanUnloadNow"));
            Check(pfnGetClassObj && pfnCanUnload, "Resolved DllGetClassObject and DllCanUnloadNow");
            Check(pfnCanUnload && pfnCanUnload() == S_OK, "Initial DllCanUnloadNow() == S_OK");

            static const CLSID kClsidEbfIme = {
                0x8d6d8f3a, 0x6e1e, 0x4b8a, {0x9c, 0x3f, 0x2b, 0x7f, 0x4e, 0x1a, 0x90, 0xd1}
            };
            static const GUID kGuidDisplayAttrInput = {
                0xc4b8e2d1, 0x5f7a, 0x4c9e, {0x8b, 0x3d, 0x1a, 0x6e, 0x9f, 0x2c, 0x73, 0xd4}
            };

            auto runComCycle = [&]() -> bool {
                IClassFactory* factory = nullptr;
                if (FAILED(pfnGetClassObj(kClsidEbfIme, IID_IClassFactory, reinterpret_cast<void**>(&factory))) || !factory) {
                    return false;
                }
                if (pfnCanUnload() != S_FALSE) {
                    factory->Release();
                    return false;
                }
                ITfTextInputProcessorEx* tip = nullptr;
                if (FAILED(factory->CreateInstance(nullptr, IID_ITfTextInputProcessorEx, reinterpret_cast<void**>(&tip))) || !tip) {
                    factory->Release();
                    return false;
                }

                const IID* sinkIids[] = {
                    &IID_ITfKeyEventSink,
                    &IID_ITfThreadMgrEventSink,
                    &IID_ITfCompositionSink,
                    &IID_ITfCompartmentEventSink,
                };
                for (const IID* iid : sinkIids) {
                    IUnknown* unk = nullptr;
                    if (SUCCEEDED(tip->QueryInterface(*iid, reinterpret_cast<void**>(&unk))) && unk) {
                        unk->Release();
                    }
                }

                ITfDisplayAttributeProvider* dap = nullptr;
                if (SUCCEEDED(tip->QueryInterface(IID_ITfDisplayAttributeProvider, reinterpret_cast<void**>(&dap))) && dap) {
                    IEnumTfDisplayAttributeInfo* en = nullptr;
                    if (SUCCEEDED(dap->EnumDisplayAttributeInfo(&en)) && en) {
                        ITfDisplayAttributeInfo* info = nullptr;
                        ULONG fetched = 0;
                        if (en->Next(1, &info, &fetched) == S_OK && info) {
                            BSTR desc = nullptr;
                            if (SUCCEEDED(info->GetDescription(&desc)) && desc) {
                                SysFreeString(desc);
                            }
                            info->Release();
                        }
                        IEnumTfDisplayAttributeInfo* clone = nullptr;
                        if (SUCCEEDED(en->Clone(&clone)) && clone) {
                            clone->Release();
                        }
                        en->Release();
                    }
                    ITfDisplayAttributeInfo* info2 = nullptr;
                    if (SUCCEEDED(dap->GetDisplayAttributeInfo(kGuidDisplayAttrInput, &info2)) && info2) {
                        BSTR desc = nullptr;
                        if (SUCCEEDED(info2->GetDescription(&desc)) && desc) {
                            SysFreeString(desc);
                        }
                        info2->Release();
                    }
                    dap->Release();
                }

                // Query ITfFunctionProvider & ITfFnConfigure (Windows 11 Settings -> Options)
                ITfFunctionProvider* fp = nullptr;
                if (SUCCEEDED(tip->QueryInterface(IID_ITfFunctionProvider, reinterpret_cast<void**>(&fp))) && fp) {
                    GUID typeGuid{};
                    fp->GetType(&typeGuid);
                    BSTR fpDesc = nullptr;
                    if (SUCCEEDED(fp->GetDescription(&fpDesc)) && fpDesc) {
                        SysFreeString(fpDesc);
                    }
                    IUnknown* fnUnk = nullptr;
                    if (SUCCEEDED(fp->GetFunction(GUID_NULL, IID_ITfFnConfigure, &fnUnk)) && fnUnk) {
                        ITfFnConfigure* cfg = nullptr;
                        if (SUCCEEDED(fnUnk->QueryInterface(IID_ITfFnConfigure, reinterpret_cast<void**>(&cfg))) && cfg) {
                            BSTR cfgName = nullptr;
                            if (SUCCEEDED(cfg->GetDisplayName(&cfgName)) && cfgName) {
                                SysFreeString(cfgName);
                            }
                            cfg->Release();
                        }
                        fnUnk->Release();
                    }
                    fp->Release();
                }

                tip->Release();
                factory->Release();
                return true;
            };

            // Warm-up
            Check(runComCycle(), "COM cycle warm-up succeeded");

            // Warm-up mode icon loading (IDI_MODE_CN = 102, IDI_MODE_EN = 103)
            {
                HICON h1 = static_cast<HICON>(LoadImageW(hIme, MAKEINTRESOURCEW(102), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
                HICON h2 = static_cast<HICON>(LoadImageW(hIme, MAKEINTRESOURCEW(103), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
                Check(h1 != nullptr && h2 != nullptr, "Taskbar mode icons IDI_MODE_CN (102) and IDI_MODE_EN (103) exist");
                if (h1) DestroyIcon(h1);
                if (h2) DestroyIcon(h2);
            }

            const DWORD gdiBefore = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
            const DWORD userBefore = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);

            PROCESS_MEMORY_COUNTERS_EX pmcBefore{};
            pmcBefore.cb = sizeof(pmcBefore);
            K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmcBefore), sizeof(pmcBefore));

            for (int i = 0; i < 1000; ++i) {
                if (!runComCycle()) {
                    Check(false, "COM cycle failed during stress test");
                    break;
                }
                const int iconId = (i & 1) ? 103 : 102;
                HICON hIcon = static_cast<HICON>(LoadImageW(hIme, MAKEINTRESOURCEW(iconId), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
                if (hIcon) {
                    DestroyIcon(hIcon);
                }
            }

            // 20,000 typing cycles in InputEngine
            {
                ebf::InputEngine eng;
                eng.SetDicts(&erbi, &qp, &punct);
                for (int i = 0; i < 20000; ++i) {
                    eng.HandleChar('a');
                    eng.HandleChar(',');
                    eng.HandleChar('s');
                    eng.HandleChar('g'); // auto-commit 媪
                    eng.HandleChar('`');
                    eng.HandleChar('a');
                    eng.HandleChar(','); // commit 啊，
                    eng.HandleChar('a');
                    eng.HandleChar('\b'); // cancel
                }
            }

            const DWORD gdiAfter = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
            const DWORD userAfter = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);

            PROCESS_MEMORY_COUNTERS_EX pmcAfter{};
            pmcAfter.cb = sizeof(pmcAfter);
            K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmcAfter), sizeof(pmcAfter));

            const long long memDelta = static_cast<long long>(pmcAfter.PrivateUsage) -
                                       static_cast<long long>(pmcBefore.PrivateUsage);
            std::printf("Leak Check [GDI Objects]: before=%lu, after=%lu, delta=%ld\n",
                        gdiBefore, gdiAfter, static_cast<long>(gdiAfter) - static_cast<long>(gdiBefore));
            std::printf("Leak Check [USER Objects/HICON]: before=%lu, after=%lu, delta=%ld\n",
                        userBefore, userAfter, static_cast<long>(userAfter) - static_cast<long>(userBefore));
            std::printf("Leak Check [COM+Engine PrivateUsage]: before=%zu KB, after=%zu KB, delta=%lld KB\n",
                        pmcBefore.PrivateUsage / 1024, pmcAfter.PrivateUsage / 1024, memDelta / 1024);

            Check(gdiAfter == gdiBefore, "0 leaked GDI objects after 1,000 icon + COM cycles");
            Check(userAfter == userBefore, "0 leaked USER/HICON objects after 1,000 icon + COM cycles");
            Check(pfnCanUnload() == S_OK, "After 1,000 COM cycles DllCanUnloadNow() == S_OK (0 leaked objects)");
            Check(memDelta < 512 * 1024, "PrivateUsage delta < 512 KB after 1,000 COM + 20,000 typing cycles");

            // 6c. Strict TSF UI-less (TF_TMF_UIELEMENTENABLEDONLY) & ITfCandidateListUIElementBehavior tests
            {
                IClassFactory* factory = nullptr;
                Check(SUCCEEDED(pfnGetClassObj(kClsidEbfIme, IID_IClassFactory, reinterpret_cast<void**>(&factory))) && factory,
                      "GetClassObject for UI-less tests");

                auto createTip = [&]() -> ITfTextInputProcessorEx* {
                    ITfTextInputProcessorEx* tip = nullptr;
                    if (factory && SUCCEEDED(factory->CreateInstance(nullptr, IID_ITfTextInputProcessorEx,
                                                                     reinterpret_cast<void**>(&tip)))) {
                        return tip;
                    }
                    return nullptr;
                };

                auto ensureChineseMode = [&](ITfKeyEventSink* ks, ITfContext* ctx) {
                    BOOL eaten = FALSE;
                    ks->OnTestKeyDown(ctx, 'A', 0, &eaten);
                    if (!eaten) {
                        BOOL shiftEaten = FALSE;
                        ks->OnTestKeyDown(ctx, VK_SHIFT, 0, &shiftEaten);
                        ks->OnTestKeyUp(ctx, VK_SHIFT, 0, &shiftEaten);
                    }
                };

                // Test A: Strict UI-less mode suppresses LangBar, CandidateWindow (0 USER/GDI), and ConfigDialog
                {
                    MockTsfContext mockCtx;
                    MockTsfDocMgr mockDoc(&mockCtx);
                    MockTsfThreadMgr mockTim(&mockDoc);
                    mockTim.forceKeepShowTrue = true; // Simulate game that doesn't clear *pbShow

                    ITfTextInputProcessorEx* tip = createTip();
                    Check(tip != nullptr, "Created TIP for strict UI-less test");
                    if (tip) {
                        const DWORD gdi0 = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
                        const DWORD user0 = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);

                        Check(SUCCEEDED(tip->ActivateEx(&mockTim, 1, TF_TMF_UIELEMENTENABLEDONLY)),
                              "ActivateEx with TF_TMF_UIELEMENTENABLEDONLY succeeds");
                        Check(mockTim.langBarAddCount == 0,
                              "UI-less mode does NOT add LangBar item");

                        // ITfFnConfigure::Show must return S_OK immediately without opening any window
                        ITfFnConfigure* cfg = nullptr;
                        if (SUCCEEDED(tip->QueryInterface(IID_ITfFnConfigure, reinterpret_cast<void**>(&cfg))) && cfg) {
                            Check(cfg->Show(nullptr, 0x0804, GUID_NULL) == S_OK,
                                  "UI-less ITfFnConfigure::Show returns S_OK without dialog");
                            cfg->Release();
                        }

                        ITfKeyEventSink* keySink = nullptr;
                        Check(SUCCEEDED(tip->QueryInterface(IID_ITfKeyEventSink, reinterpret_cast<void**>(&keySink))) && keySink,
                              "Queried ITfKeyEventSink in UI-less mode");
                        if (keySink) {
                            ensureChineseMode(keySink, &mockCtx);
                            BOOL eaten = FALSE;
                            keySink->OnTestKeyDown(&mockCtx, 'A', 0, &eaten);
                            Check(eaten == TRUE, "UI-less OnTestKeyDown('a') eats key");
                            eaten = FALSE;
                            keySink->OnKeyDown(&mockCtx, 'A', 0, &eaten);
                            Check(eaten == TRUE, "UI-less OnKeyDown('a') eats key");
                            Check(mockTim.beginCount == 1, "UI-less typing invokes BeginUIElement");

                            const DWORD gdi1 = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
                            const DWORD user1 = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
                            Check(gdi1 == gdi0 && user1 == user0,
                                  "UI-less mode with forceKeepShowTrue creates 0 GDI/USER objects (no CandidateWindow)");

                            // Query ITfCandidateListUIElementBehavior and exercise all methods
                            ITfCandidateListUIElementBehavior* beh = nullptr;
                            if (mockTim.activeElem &&
                                SUCCEEDED(mockTim.activeElem->QueryInterface(
                                    __uuidof(ITfCandidateListUIElementBehavior),
                                    reinterpret_cast<void**>(&beh))) && beh) {
                                BSTR desc = nullptr;
                                Check(SUCCEEDED(beh->GetDescription(&desc)) && desc != nullptr,
                                      "Behavior::GetDescription succeeds");
                                if (desc) SysFreeString(desc);

                                ITfDocumentMgr* dm = nullptr;
                                Check(SUCCEEDED(beh->GetDocumentMgr(&dm)) && dm == &mockDoc,
                                      "Behavior::GetDocumentMgr returns focused docMgr");
                                if (dm) dm->Release();

                                UINT count = 0;
                                Check(SUCCEEDED(beh->GetCount(&count)) && count >= 6,
                                      "Behavior::GetCount returns >= 6 candidates for 'a'");

                                BSTR cand3 = nullptr;
                                Check(SUCCEEDED(beh->GetString(3, &cand3)) && cand3 != nullptr,
                                      "Behavior::GetString(3) succeeds");
                                const std::wstring cand3Full = cand3 ? std::wstring(cand3) : L"";
                                if (cand3) SysFreeString(cand3);

                                UINT customPages[] = {0, 2, 5};
                                Check(SUCCEEDED(beh->SetPageIndex(customPages, 3)),
                                      "Behavior::SetPageIndex accepts valid custom page breaks");
                                UINT outPages[3]{};
                                UINT outPageCnt = 0;
                                Check(SUCCEEDED(beh->GetPageIndex(outPages, 3, &outPageCnt)) &&
                                      outPageCnt == 3 && outPages[1] == 2 && outPages[2] == 5,
                                      "Behavior::GetPageIndex returns custom page breaks");

                                const int updBefore = mockTim.updateCount;
                                Check(SUCCEEDED(beh->SetSelection(3)),
                                      "Behavior::SetSelection(3) succeeds");
                                Check(mockTim.updateCount == updBefore + 1,
                                      "Behavior::SetSelection triggers UpdateUIElement");
                                UINT selIdx = 0;
                                Check(SUCCEEDED(beh->GetSelection(&selIdx)) && selIdx == 3,
                                      "Behavior::GetSelection returns 3");
                                UINT curPage = 0;
                                Check(SUCCEEDED(beh->GetCurrentPage(&curPage)) && curPage == 1,
                                      "Behavior::GetCurrentPage returns 1 for index 3 with breaks {0,2,5}");

                                // Invalid index must fail cleanly
                                Check(beh->SetSelection(9999) == E_INVALIDARG,
                                      "Behavior::SetSelection rejects out-of-range index");

                                // Finalize commits candidate 3 and ends UIElement
                                Check(SUCCEEDED(beh->Finalize()), "Behavior::Finalize succeeds");
                                Check(mockTim.endCount == 1, "Behavior::Finalize triggers EndUIElement");
                                Check(!mockCtx.committedText.empty() &&
                                      cand3Full.rfind(mockCtx.committedText, 0) == 0,
                                      "Behavior::Finalize commits selected candidate text");

                                // Type 'a' again and Abort
                                mockCtx.committedText.clear();
                                keySink->OnTestKeyDown(&mockCtx, 'A', 0, &eaten);
                                keySink->OnKeyDown(&mockCtx, 'A', 0, &eaten);
                                Check(mockTim.beginCount == 2, "Second typing invokes BeginUIElement");
                                Check(SUCCEEDED(beh->Abort()), "Behavior::Abort succeeds");
                                Check(mockTim.endCount == 2, "Behavior::Abort triggers EndUIElement");
                                Check(mockCtx.committedText.empty(), "Behavior::Abort does not commit text");

                                // Test B: Hold extra ref across Deactivate() -> no dangling crash & docMgr released immediately
                                beh->AddRef();
                                ITfCandidateListUIElementBehavior* held = beh;
                                beh->Release();
                                keySink->Release();
                                keySink = nullptr;

                                tip->Deactivate();
                                tip->Release();
                                tip = nullptr;

                                Check(pfnCanUnload() == S_FALSE,
                                      "DllCanUnloadNow is S_FALSE while external UIElement ref is held");
                                ITfDocumentMgr* dmAfter = nullptr;
                                Check(held->GetDocumentMgr(&dmAfter) == E_FAIL && dmAfter == nullptr,
                                      "Held UIElement released docMgr immediately on Deactivate");
                                Check(mockDoc.refCount == 1,
                                      "MockTsfDocMgr refCount returned to 1 immediately on Deactivate");
                                Check(SUCCEEDED(held->Finalize()) && SUCCEEDED(held->Abort()),
                                      "Held UIElement Finalize/Abort after Deactivate are safe no-ops");
                                held->Release();
                            } else {
                                Check(false, "QI ITfCandidateListUIElementBehavior failed");
                                keySink->Release();
                                tip->Deactivate();
                                tip->Release();
                            }
                        } else {
                            tip->Deactivate();
                            tip->Release();
                        }

                        Check(mockCtx.refCount == 1, "MockTsfContext refCount == 1 after UI-less test");
                        Check(mockDoc.refCount == 1, "MockTsfDocMgr refCount == 1 after UI-less test");
                        Check(mockTim.refCount == 1, "MockTsfThreadMgr refCount == 1 after UI-less test");
                    }
                }

                // Test C: Failed RequestEditSession must not leak composition/context/docMgr refs
                {
                    MockTsfContext mockCtx;
                    mockCtx.failEditSession = true;
                    MockTsfDocMgr mockDoc(&mockCtx);
                    MockTsfThreadMgr mockTim(&mockDoc);

                    ITfTextInputProcessorEx* tip = createTip();
                    if (tip) {
                        tip->ActivateEx(&mockTim, 1, TF_TMF_UIELEMENTENABLEDONLY);
                        ITfKeyEventSink* keySink = nullptr;
                        if (SUCCEEDED(tip->QueryInterface(IID_ITfKeyEventSink, reinterpret_cast<void**>(&keySink))) && keySink) {
                            ensureChineseMode(keySink, &mockCtx);
                            BOOL eaten = FALSE;
                            keySink->OnTestKeyDown(&mockCtx, 'A', 0, &eaten);
                            keySink->OnKeyDown(&mockCtx, 'A', 0, &eaten);
                            keySink->OnTestKeyDown(&mockCtx, VK_SPACE, 0, &eaten);
                            keySink->OnKeyDown(&mockCtx, VK_SPACE, 0, &eaten);
                            keySink->OnTestKeyDown(&mockCtx, 'A', 0, &eaten);
                            keySink->OnKeyDown(&mockCtx, 'A', 0, &eaten);
                            keySink->OnTestKeyDown(&mockCtx, VK_ESCAPE, 0, &eaten);
                            keySink->OnKeyDown(&mockCtx, VK_ESCAPE, 0, &eaten);
                            keySink->Release();
                        }
                        tip->Deactivate();
                        tip->Release();
                    }
                    Check(mockCtx.refCount == 1, "Failed EditSession leaks 0 ITfContext refs");
                    Check(mockDoc.refCount == 1, "Failed EditSession leaks 0 ITfDocumentMgr refs");
                    Check(mockTim.refCount == 1, "Failed EditSession leaks 0 ITfThreadMgr refs");
                }

                // Test D: 1,000-cycle full UI-less ActivateEx -> type -> Behavior -> Deactivate leak stress
                {
                    MockTsfContext mockCtx;
                    MockTsfDocMgr mockDoc(&mockCtx);
                    MockTsfThreadMgr mockTim(&mockDoc);
                    mockTim.forceKeepShowTrue = true;

                    // Warm-up 1 cycle
                    {
                        ITfTextInputProcessorEx* tip = createTip();
                        if (tip) {
                            tip->ActivateEx(&mockTim, 1, TF_TMF_UIELEMENTENABLEDONLY);
                            ITfKeyEventSink* ks = nullptr;
                            if (SUCCEEDED(tip->QueryInterface(IID_ITfKeyEventSink, reinterpret_cast<void**>(&ks))) && ks) {
                                ensureChineseMode(ks, &mockCtx);
                                BOOL eaten = FALSE;
                                ks->OnTestKeyDown(&mockCtx, 'A', 0, &eaten);
                                ks->OnKeyDown(&mockCtx, 'A', 0, &eaten);
                                ks->Release();
                            }
                            if (mockTim.activeElem) {
                                ITfCandidateListUIElementBehavior* b = nullptr;
                                if (SUCCEEDED(mockTim.activeElem->QueryInterface(
                                        __uuidof(ITfCandidateListUIElementBehavior),
                                        reinterpret_cast<void**>(&b))) && b) {
                                    b->SetSelection(1);
                                    b->Finalize();
                                    b->Release();
                                }
                            }
                            tip->Deactivate();
                            tip->Release();
                        }
                    }

                    DWORD h0 = 0, h1 = 0;
                    GetProcessHandleCount(GetCurrentProcess(), &h0);
                    const DWORD gdi0 = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
                    const DWORD user0 = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
                    PROCESS_MEMORY_COUNTERS_EX pmc0{};
                    pmc0.cb = sizeof(pmc0);
                    K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc0), sizeof(pmc0));

                    const int beginStart = mockTim.beginCount;
                    const int endStart = mockTim.endCount;

                    for (int i = 0; i < 1000; ++i) {
                        ITfTextInputProcessorEx* tip = createTip();
                        if (!tip) {
                            Check(false, "createTip failed during UI-less stress test");
                            break;
                        }
                        tip->ActivateEx(&mockTim, 1, TF_TMF_UIELEMENTENABLEDONLY);
                        ITfKeyEventSink* ks = nullptr;
                        if (SUCCEEDED(tip->QueryInterface(IID_ITfKeyEventSink, reinterpret_cast<void**>(&ks))) && ks) {
                            ensureChineseMode(ks, &mockCtx);
                            BOOL eaten = FALSE;
                            ks->OnTestKeyDown(&mockCtx, 'A', 0, &eaten);
                            ks->OnKeyDown(&mockCtx, 'A', 0, &eaten);
                            ks->Release();
                        }
                        if (mockTim.activeElem) {
                            ITfCandidateListUIElementBehavior* b = nullptr;
                            if (SUCCEEDED(mockTim.activeElem->QueryInterface(
                                    __uuidof(ITfCandidateListUIElementBehavior),
                                    reinterpret_cast<void**>(&b))) && b) {
                                b->SetSelection(1);
                                if ((i & 1) == 0) {
                                    b->Finalize();
                                } else {
                                    b->Abort();
                                }
                                b->Release();
                            }
                        }
                        tip->Deactivate();
                        tip->Release();
                    }

                    GetProcessHandleCount(GetCurrentProcess(), &h1);
                    const DWORD gdi1 = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
                    const DWORD user1 = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
                    PROCESS_MEMORY_COUNTERS_EX pmc1{};
                    pmc1.cb = sizeof(pmc1);
                    K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc1), sizeof(pmc1));
                    const long long uiDelta = static_cast<long long>(pmc1.PrivateUsage) -
                                              static_cast<long long>(pmc0.PrivateUsage);

                    std::printf("Leak Check [UI-less 1000x]: handles=%+ld, gdi=%+ld, user=%+ld, privateDelta=%+lld KB\n",
                                static_cast<long>(h1) - static_cast<long>(h0),
                                static_cast<long>(gdi1) - static_cast<long>(gdi0),
                                static_cast<long>(user1) - static_cast<long>(user0),
                                uiDelta / 1024);

                    Check(mockTim.beginCount - beginStart == 1000, "UI-less 1,000 cycles fired BeginUIElement 1,000 times");
                    Check(mockTim.endCount - endStart == 1000, "UI-less 1,000 cycles fired EndUIElement 1,000 times");
                    Check(h1 == h0, "UI-less 1,000 cycles leak 0 process handles");
                    Check(gdi1 == gdi0, "UI-less 1,000 cycles leak 0 GDI objects");
                    Check(user1 == user0, "UI-less 1,000 cycles leak 0 USER objects");
                    Check(uiDelta < 512 * 1024, "UI-less 1,000 cycles PrivateUsage delta < 512 KB");
                    Check(mockCtx.refCount == 1 && mockDoc.refCount == 1 && mockTim.refCount == 1,
                          "UI-less 1,000 cycles leak 0 mock TSF refs");
                }

                if (factory) factory->Release();
                Check(pfnCanUnload() == S_OK, "After UI-less stress tests DllCanUnloadNow() == S_OK");
            }

            FreeLibrary(hIme);

            // Verify clean dynamic reload/unload after DllMain UnregisterClassW
            HMODULE hReload = LoadLibraryW(dllPath.c_str());
            Check(hReload != nullptr, "Reload EBFIME64.dll after FreeLibrary succeeds");
            if (hReload) {
                FreeLibrary(hReload);
            }
        } else {
            std::printf("[INFO] Skipped EBFIME64.dll COM leak test (DLL not found next to ebf_tests.exe)\n");
        }
        if (needCoUninit) {
            CoUninitialize();
        }
    }

    std::printf("Tests Passed: %d, Failed: %d\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
