#pragma once

#include <windows.h>
#include <msctf.h>

#include <string>
#include <vector>

#include "common/mb_dict.h"

namespace ebf {

class EbfTextService;

inline constexpr wchar_t kCandidateWndClass[] = L"EBFIMECandidateWindow";

class CandidateListUIElement final : public ITfCandidateListUIElementBehavior {
public:
    explicit CandidateListUIElement(EbfTextService* service = nullptr);
    ~CandidateListUIElement();

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITfUIElement
    STDMETHODIMP GetDescription(BSTR* pbstrDescription) override;
    STDMETHODIMP GetGUID(GUID* pguid) override;
    STDMETHODIMP Show(BOOL bShow) override;
    STDMETHODIMP IsShown(BOOL* pbShow) override;

    // ITfCandidateListUIElement
    STDMETHODIMP GetUpdatedFlags(DWORD* pdwFlags) override;
    STDMETHODIMP GetDocumentMgr(ITfDocumentMgr** ppdim) override;
    STDMETHODIMP GetCount(UINT* puCount) override;
    STDMETHODIMP GetSelection(UINT* puIndex) override;
    STDMETHODIMP GetString(UINT uIndex, BSTR* pstr) override;
    STDMETHODIMP GetPageIndex(UINT* pIndex, UINT uSize, UINT* puPageCnt) override;
    STDMETHODIMP SetPageIndex(UINT* pIndex, UINT uPageCnt) override;
    STDMETHODIMP GetCurrentPage(UINT* puPage) override;

    // ITfCandidateListUIElementBehavior
    STDMETHODIMP SetSelection(UINT nIndex) override;
    STDMETHODIMP Finalize() override;
    STDMETHODIMP Abort() override;

    // Data update & lifecycle helpers
    void DetachService();
    void SetDocumentMgr(ITfDocumentMgr* pDocMgr);
    void UpdateData(const std::wstring& preedit,
                    bool isQuanPin,
                    const std::vector<CandidateItem>& candidates,
                    size_t selectedIndex,
                    size_t pageSize);
    void UpdateSelection(size_t selectedIndex);
    void ClearData();
    void SetUIElementId(DWORD id) { uiElementId_ = id; }
    DWORD GetUIElementId() const { return uiElementId_; }
    bool IsShownInternal() const { return shown_ != FALSE; }
    void SetShownInternal(BOOL bShow) { shown_ = (bShow != FALSE) ? TRUE : FALSE; }

private:
    LONG refCount_ = 1;
    EbfTextService* service_ = nullptr; // non-owning; cleared in DetachService()
    DWORD uiElementId_ = TF_INVALID_UIELEMENTID;
    BOOL shown_ = FALSE;
    DWORD updatedFlags_ = 0;

    ITfDocumentMgr* docMgr_ = nullptr;
    std::wstring preedit_;
    bool isQuanPin_ = false;
    bool isFullWidthChar_ = false;
    std::vector<CandidateItem> candidates_;
    std::vector<UINT> customPageIndices_;
    size_t selectedIndex_ = 0;
    size_t pageSize_ = 9;
};

class CandidateWindow {
public:
    CandidateWindow() = default;
    ~CandidateWindow();

    CandidateWindow(const CandidateWindow&) = delete;
    CandidateWindow& operator=(const CandidateWindow&) = delete;

    bool Create(HINSTANCE hInst);
    void Destroy();

    void UpdateAndShow(const std::wstring& preedit,
                       bool isQuanPin,
                       bool isFullWidthChar,
                       const std::vector<CandidateItem>& candidates,
                       size_t selectedIndex,
                       size_t pageSize,
                       const RECT& anchorRect);
    void Hide();
    void ClearData();
    bool IsVisible() const { return hwnd_ != nullptr && IsWindowVisible(hwnd_) != FALSE; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    int Scale(int px) const;
    void RecreateFonts(int dpi);
    void EnsureDpiForMonitor(HMONITOR hMon);
    void OnPaint(HDC hdc);
    SIZE MeasureContent(HDC hdc);

    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    HFONT smallFont_ = nullptr;
    int dpi_ = 96;

    std::wstring preedit_;
    bool isQuanPin_ = false;
    bool isFullWidthChar_ = false;
    std::vector<CandidateItem> candidates_;
    size_t selectedIndex_ = 0;
    size_t pageSize_ = 9;
};

} // namespace ebf
