#pragma once

#include <windows.h>
#include <msctf.h>

#include <string>

namespace ebf {

class EbfTextService;

enum class EditOp {
    UpdateComposition,
    CommitText,
    CancelComposition,
    GetTextExtOnly,
};

class EbfEditSession final : public ITfEditSession {
public:
    EbfEditSession(EbfTextService* pService,
                   ITfContext* pContext,
                   EditOp op,
                   std::wstring text = {},
                   std::wstring nextPreedit = {},
                   ITfComposition* targetComp = nullptr);
    ~EbfEditSession();

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppvObj) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // ITfEditSession
    STDMETHODIMP DoEditSession(TfEditCookie ec) override;

private:
    LONG refCount_ = 1;
    EbfTextService* service_ = nullptr;
    ITfContext* context_ = nullptr;
    ITfComposition* targetComp_ = nullptr;
    EditOp op_;
    std::wstring text_;
    std::wstring nextPreedit_;
};

} // namespace ebf
