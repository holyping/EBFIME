#pragma once

#include <windows.h>
#include <msctf.h>
#include <ctffunc.h>

#include <string>

#include "common/input_engine.h"
#include "common/mb_dict.h"
#include "ime/candidate_ui.h"

namespace ebf {

enum class EditOp;
class EbfLangBarItemButton;

class EbfTextService final : public ITfTextInputProcessorEx,
                             public ITfThreadMgrEventSink,
                             public ITfKeyEventSink,
                             public ITfCompositionSink,
                             public ITfDisplayAttributeProvider,
                             public ITfCompartmentEventSink,
                             public ITfFnConfigure,
                             public ITfFunctionProvider {
public:
    EbfTextService();
    ~EbfTextService();

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITfTextInputProcessor
    STDMETHODIMP Activate(ITfThreadMgr* ptim, TfClientId tid) override;
    STDMETHODIMP Deactivate() override;

    // ITfTextInputProcessorEx
    STDMETHODIMP ActivateEx(ITfThreadMgr* ptim, TfClientId tid, DWORD dwFlags) override;

    // ITfThreadMgrEventSink
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr* pdim) override;
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr* pdim) override;
    STDMETHODIMP OnSetFocus(ITfDocumentMgr* pdimFocus, ITfDocumentMgr* pdimPrevFocus) override;
    STDMETHODIMP OnPushContext(ITfContext* pic) override;
    STDMETHODIMP OnPopContext(ITfContext* pic) override;

    // ITfKeyEventSink
    STDMETHODIMP OnSetFocus(BOOL fForeground) override;
    STDMETHODIMP OnTestKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) override;
    STDMETHODIMP OnKeyDown(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) override;
    STDMETHODIMP OnTestKeyUp(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) override;
    STDMETHODIMP OnKeyUp(ITfContext* pic, WPARAM wParam, LPARAM lParam, BOOL* pfEaten) override;
    STDMETHODIMP OnPreservedKey(ITfContext* pic, REFGUID rguid, BOOL* pfEaten) override;

    // ITfCompositionSink
    STDMETHODIMP OnCompositionTerminated(TfEditCookie ecWrite, ITfComposition* pComposition) override;

    // ITfDisplayAttributeProvider
    STDMETHODIMP EnumDisplayAttributeInfo(IEnumTfDisplayAttributeInfo** ppEnum) override;
    STDMETHODIMP GetDisplayAttributeInfo(REFGUID guid, ITfDisplayAttributeInfo** ppInfo) override;

    // ITfCompartmentEventSink
    STDMETHODIMP OnChange(REFGUID rguid) override;

    // ITfFunction / ITfFnConfigure (Windows 11 Settings -> Keyboards -> Options)
    STDMETHODIMP GetDisplayName(BSTR* pbstrName) override;
    STDMETHODIMP Show(HWND hwndParent, LANGID langid, REFGUID rguidProfile) override;

    // ITfFunctionProvider
    STDMETHODIMP GetType(GUID* pguid) override;
    STDMETHODIMP GetDescription(BSTR* pbstrDesc) override;
    STDMETHODIMP GetFunction(REFGUID rguid, REFIID riid, IUnknown** ppunk) override;

    // Called from EbfEditSession
    void DoUpdateComposition(TfEditCookie ec, ITfContext* pContext, const std::wstring& preedit);
    void DoCommitComposition(TfEditCookie ec,
                             ITfContext* pContext,
                             const std::wstring& commitText,
                             const std::wstring& nextPreedit,
                             ITfComposition* targetComp = nullptr);
    void DoCancelComposition(TfEditCookie ec, ITfContext* pContext, ITfComposition* targetComp = nullptr);
    void DoQueryTextExt(TfEditCookie ec, ITfContext* pContext);

    // Called from EbfLangBarItemButton (taskbar 中/英 button) & UIElement
    bool IsUILessMode() const { return (activateFlags_ & TF_TMF_UIELEMENTENABLEDONLY) != 0; }
    bool IsEnglishMode() const { return engine_.IsEnglishMode(); }
    bool IsFullWidthChar() const { return engine_.IsFullWidthChar(); }
    bool IsFullWidthPunct() const { return engine_.IsFullWidthPunct(); }
    void ToggleEnglishModeFromLangBar();
    void ToggleFullWidthCharFromLangBar();
    void ToggleFullWidthPunctFromLangBar();
    void OpenSettingsDialog(HWND hwndParent);

    // Called from CandidateListUIElement (ITfCandidateListUIElementBehavior)
    void OnUIElementShowChanged(BOOL bShow);
    HRESULT OnUIElementSetSelection(UINT nIndex);
    HRESULT OnUIElementFinalize();
    HRESULT OnUIElementAbort();

private:
    void LoadDictionaries();
    void ReloadSettingsIfChanged(bool applyInitialModes);
    void InitCompartments();
    void UninitCompartments();
    void SyncCompartmentsFromEngine();
    void InitLangBar();
    void UninitLangBar();
    void NotifyLangBarUpdate();
    void ApplyDisplayAttribute(TfEditCookie ec, ITfContext* pContext, ITfRange* pRange);
    void ClearDisplayAttribute(TfEditCookie ec, ITfContext* pContext, ITfRange* pRange);

    bool StartComposition(TfEditCookie ec, ITfContext* pContext);
    void CancelActiveComposition(ITfContext* fallbackContext = nullptr);
    void ReleaseCompositionRef();
    void EndComposition(TfEditCookie ec);
    void MoveCaretToEnd(TfEditCookie ec, ITfContext* pContext, ITfRange* pRange);
    void ShowOrUpdateCandidateUI(ITfContext* pContext);
    void HideCandidateUI();

    void RequestEditSession(ITfContext* pContext,
                            EditOp op,
                            const std::wstring& text = {},
                            const std::wstring& nextPreedit = {},
                            ITfComposition* targetComp = nullptr);

    bool TranslateKey(WPARAM wParam, LPARAM lParam, char& outCh,
                      bool& outCtrl, bool& outAlt, bool& outWin, bool& outShift) const;

    LONG refCount_ = 1;

    ITfThreadMgr* threadMgr_ = nullptr;
    TfClientId clientId_ = TF_CLIENTID_NULL;
    DWORD activateFlags_ = 0;

    DWORD threadMgrEventSinkCookie_ = TF_INVALID_COOKIE;
    DWORD openCloseSinkCookie_ = TF_INVALID_COOKIE;
    DWORD convModeSinkCookie_ = TF_INVALID_COOKIE;
    bool updatingCompartments_ = false;
    uint32_t lastConfigVersion_ = 0;
    TfGuidAtom inputAttrAtom_ = TF_INVALID_GUIDATOM;

    ITfComposition* composition_ = nullptr;
    ITfContext* compositionContext_ = nullptr;

    ITfUIElementMgr* uiElementMgr_ = nullptr;
    CandidateListUIElement* candUIElem_ = nullptr;
    EbfLangBarItemButton* langBarBtn_ = nullptr;
    CandidateWindow candWindow_;
    RECT anchorRect_{};

    MBDict erbiDict_;
    MBDict quanpinDict_;
    MBDict punctDict_;
    InputEngine engine_;

    // Shift-tap toggle detection
    bool shiftDownAlone_ = false;
};

HRESULT CreateTextService(REFIID riid, void** ppvObj);

} // namespace ebf
