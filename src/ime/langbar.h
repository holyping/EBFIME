#pragma once

#include <windows.h>
#include <msctf.h>
#include <ctfutb.h>
#include <ctffunc.h>

namespace ebf {

class EbfTextService;

// Windows 11 taskbar input mode toggle button (GUID_LBI_INPUTMODE).
// Holds a NON-OWNING pointer to EbfTextService to avoid COM reference cycles.
class EbfLangBarItemButton final : public ITfLangBarItemButton,
                                   public ITfSource {
public:
    explicit EbfLangBarItemButton(EbfTextService* service);
    ~EbfLangBarItemButton();

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITfLangBarItem
    STDMETHODIMP GetInfo(TF_LANGBARITEMINFO* pInfo) override;
    STDMETHODIMP GetStatus(DWORD* pdwStatus) override;
    STDMETHODIMP Show(BOOL fShow) override;
    STDMETHODIMP GetTooltipString(BSTR* pbstrToolTip) override;

    // ITfLangBarItemButton
    STDMETHODIMP OnClick(TfLBIClick click, POINT pt, const RECT* prcArea) override;
    STDMETHODIMP InitMenu(ITfMenu* pMenu) override;
    STDMETHODIMP OnMenuSelect(UINT wID) override;
    STDMETHODIMP GetIcon(HICON* phIcon) override;
    STDMETHODIMP GetText(BSTR* pbstrText) override;

    // ITfSource
    STDMETHODIMP AdviseSink(REFIID riid, IUnknown* punk, DWORD* pdwCookie) override;
    STDMETHODIMP UnadviseSink(DWORD dwCookie) override;

    void NotifyUpdate(DWORD flags = TF_LBI_ICON | TF_LBI_TEXT | TF_LBI_TOOLTIP | TF_LBI_STATUS);
    void DetachService();

private:
    static constexpr DWORD kSinkCookie = 1;

    LONG refCount_ = 1;
    DWORD status_ = 0;
    EbfTextService* service_ = nullptr; // non-owning; cleared in DetachService()
    ITfLangBarItemSink* sink_ = nullptr;
};

} // namespace ebf
