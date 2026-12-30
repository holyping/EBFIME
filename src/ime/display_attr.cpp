#include "ime/display_attr.h"

#include "ime/globals.h"

namespace ebf {

namespace {

TF_DISPLAYATTRIBUTE DefaultInputAttribute() {
    TF_DISPLAYATTRIBUTE da{};
    da.crText.type = TF_CT_NONE;
    da.crBk.type = TF_CT_NONE;
    da.lsStyle = TF_LS_DOT;
    da.fBoldLine = FALSE;
    da.crLine.type = TF_CT_NONE;
    da.bAttr = TF_ATTR_INPUT;
    return da;
}

} // namespace

// ============================================================================
// EbfDisplayAttributeInfo
// ============================================================================

EbfDisplayAttributeInfo::EbfDisplayAttributeInfo()
    : attr_(DefaultInputAttribute()) {
    DllAddRef();
}

EbfDisplayAttributeInfo::~EbfDisplayAttributeInfo() {
    DllRelease();
}

STDMETHODIMP EbfDisplayAttributeInfo::QueryInterface(REFIID riid, void** ppvObj) {
    if (!ppvObj) return E_INVALIDARG;
    *ppvObj = nullptr;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfDisplayAttributeInfo)) {
        *ppvObj = static_cast<ITfDisplayAttributeInfo*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) EbfDisplayAttributeInfo::AddRef() {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
}

STDMETHODIMP_(ULONG) EbfDisplayAttributeInfo::Release() {
    const LONG c = InterlockedDecrement(&refCount_);
    if (c == 0) {
        delete this;
    }
    return static_cast<ULONG>(c);
}

STDMETHODIMP EbfDisplayAttributeInfo::GetGUID(GUID* pguid) {
    if (!pguid) return E_INVALIDARG;
    *pguid = GUID_EBFIME_DISPLAY_ATTR_INPUT;
    return S_OK;
}

STDMETHODIMP EbfDisplayAttributeInfo::GetDescription(BSTR* pbstrDesc) {
    if (!pbstrDesc) return E_INVALIDARG;
    *pbstrDesc = SysAllocString(L"超强两笔输入组合");
    return *pbstrDesc ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP EbfDisplayAttributeInfo::GetAttributeInfo(TF_DISPLAYATTRIBUTE* pda) {
    if (!pda) return E_INVALIDARG;
    *pda = attr_;
    return S_OK;
}

STDMETHODIMP EbfDisplayAttributeInfo::SetAttributeInfo(const TF_DISPLAYATTRIBUTE* pda) {
    if (!pda) return E_INVALIDARG;
    attr_ = *pda;
    return S_OK;
}

STDMETHODIMP EbfDisplayAttributeInfo::Reset() {
    attr_ = DefaultInputAttribute();
    return S_OK;
}

// ============================================================================
// EbfEnumDisplayAttributeInfo
// ============================================================================

EbfEnumDisplayAttributeInfo::EbfEnumDisplayAttributeInfo() {
    DllAddRef();
}

EbfEnumDisplayAttributeInfo::~EbfEnumDisplayAttributeInfo() {
    DllRelease();
}

STDMETHODIMP EbfEnumDisplayAttributeInfo::QueryInterface(REFIID riid, void** ppvObj) {
    if (!ppvObj) return E_INVALIDARG;
    *ppvObj = nullptr;
    if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IEnumTfDisplayAttributeInfo)) {
        *ppvObj = static_cast<IEnumTfDisplayAttributeInfo*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) EbfEnumDisplayAttributeInfo::AddRef() {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
}

STDMETHODIMP_(ULONG) EbfEnumDisplayAttributeInfo::Release() {
    const LONG c = InterlockedDecrement(&refCount_);
    if (c == 0) {
        delete this;
    }
    return static_cast<ULONG>(c);
}

STDMETHODIMP EbfEnumDisplayAttributeInfo::Clone(IEnumTfDisplayAttributeInfo** ppEnum) {
    if (!ppEnum) return E_INVALIDARG;
    *ppEnum = nullptr;
    auto* clone = new (std::nothrow) EbfEnumDisplayAttributeInfo();
    if (!clone) return E_OUTOFMEMORY;
    clone->index_ = index_;
    *ppEnum = clone;
    return S_OK;
}

STDMETHODIMP EbfEnumDisplayAttributeInfo::Next(ULONG ulCount,
                                               ITfDisplayAttributeInfo** rgInfo,
                                               ULONG* pcFetched) {
    if (ulCount > 0 && !rgInfo) return E_INVALIDARG;
    if (ulCount > 1 && !pcFetched) return E_INVALIDARG;
    ULONG fetched = 0;
    while (fetched < ulCount && index_ == 0) {
        auto* info = new (std::nothrow) EbfDisplayAttributeInfo();
        if (!info) return E_OUTOFMEMORY;
        rgInfo[fetched] = info;
        ++fetched;
        ++index_;
    }
    if (pcFetched) *pcFetched = fetched;
    return (fetched == ulCount) ? S_OK : S_FALSE;
}

STDMETHODIMP EbfEnumDisplayAttributeInfo::Reset() {
    index_ = 0;
    return S_OK;
}

STDMETHODIMP EbfEnumDisplayAttributeInfo::Skip(ULONG ulCount) {
    const ULONG avail = (index_ < 1) ? (1 - index_) : 0;
    if (ulCount <= avail) {
        index_ += ulCount;
        return S_OK;
    }
    index_ = 1;
    return S_FALSE;
}

} // namespace ebf
