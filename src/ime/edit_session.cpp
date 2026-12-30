#include "ime/edit_session.h"

#include "ime/globals.h"
#include "ime/text_service.h"

namespace ebf {

EbfEditSession::EbfEditSession(EbfTextService* pService,
                               ITfContext* pContext,
                               EditOp op,
                               std::wstring text,
                               std::wstring nextPreedit,
                               ITfComposition* targetComp)
    : service_(pService),
      context_(pContext),
      targetComp_(targetComp),
      op_(op),
      text_(std::move(text)),
      nextPreedit_(std::move(nextPreedit)) {
    if (service_) service_->AddRef();
    if (context_) context_->AddRef();
    if (targetComp_) targetComp_->AddRef();
    DllAddRef();
}

EbfEditSession::~EbfEditSession() {
    if (targetComp_) {
        targetComp_->Release();
        targetComp_ = nullptr;
    }
    if (context_) {
        context_->Release();
        context_ = nullptr;
    }
    if (service_) {
        service_->Release();
        service_ = nullptr;
    }
    DllRelease();
}

STDMETHODIMP EbfEditSession::QueryInterface(REFIID riid, void** ppvObj) {
    if (!ppvObj) return E_INVALIDARG;
    *ppvObj = nullptr;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession)) {
        *ppvObj = static_cast<ITfEditSession*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) EbfEditSession::AddRef() {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
}

STDMETHODIMP_(ULONG) EbfEditSession::Release() {
    const LONG c = InterlockedDecrement(&refCount_);
    if (c == 0) {
        delete this;
    }
    return static_cast<ULONG>(c);
}

STDMETHODIMP EbfEditSession::DoEditSession(TfEditCookie ec) {
    if (!service_ || !context_) return E_FAIL;

    switch (op_) {
    case EditOp::UpdateComposition:
        service_->DoUpdateComposition(ec, context_, text_);
        break;
    case EditOp::CommitText:
        service_->DoCommitComposition(ec, context_, text_, nextPreedit_, targetComp_);
        break;
    case EditOp::CancelComposition:
        service_->DoCancelComposition(ec, context_, targetComp_);
        break;
    case EditOp::GetTextExtOnly:
        service_->DoQueryTextExt(ec, context_);
        break;
    }
    return S_OK;
}

} // namespace ebf
