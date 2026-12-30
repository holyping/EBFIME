#include "ime/candidate_ui.h"

#include <algorithm>
#include <cstdio>
#include <cwchar>

#include "ime/globals.h"
#include "ime/text_service.h"

namespace ebf {

namespace {

std::wstring AsciiToWide(const std::string& s) {
    std::wstring out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        out.push_back(static_cast<wchar_t>(c));
    }
    return out;
}

void EnsureWindowClass(HINSTANCE hInst, WNDPROC wndProc) {
    WNDCLASSEXW existing{};
    if (GetClassInfoExW(hInst, kCandidateWndClass, &existing)) {
        return;
    }
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW | CS_DROPSHADOW;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kCandidateWndClass;
    RegisterClassExW(&wc);
}

int QueryMonitorDpi(HMONITOR hMon) {
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static GetDpiForMonitorFn s_getDpiForMonitor = []() -> GetDpiForMonitorFn {
        HMODULE shcore = GetModuleHandleW(L"shcore.dll");
        if (!shcore) {
            shcore = LoadLibraryW(L"shcore.dll");
        }
        return shcore
                   ? reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(shcore, "GetDpiForMonitor"))
                   : nullptr;
    }();
    if (hMon && s_getDpiForMonitor) {
        UINT dpiX = 96;
        UINT dpiY = 96;
        if (SUCCEEDED(s_getDpiForMonitor(hMon, 0 /* MDT_EFFECTIVE_DPI */, &dpiX, &dpiY)) && dpiY > 0) {
            return static_cast<int>(dpiY);
        }
    }
    HDC hdc = GetDC(nullptr);
    const int dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
    if (hdc) ReleaseDC(nullptr, hdc);
    return dpi > 0 ? dpi : 96;
}

} // namespace

// ============================================================================
// CandidateListUIElement (TSF UILess / DirectX support)
// ============================================================================

CandidateListUIElement::CandidateListUIElement(EbfTextService* service)
    : service_(service) {
    DllAddRef();
}

CandidateListUIElement::~CandidateListUIElement() {
    DetachService();
    DllRelease();
}

void CandidateListUIElement::DetachService() {
    service_ = nullptr;
    SetDocumentMgr(nullptr);
    uiElementId_ = TF_INVALID_UIELEMENTID;
    shown_ = FALSE;
    ClearData();
}

STDMETHODIMP CandidateListUIElement::QueryInterface(REFIID riid, void** ppvObj) {
    if (!ppvObj) return E_INVALIDARG;
    *ppvObj = nullptr;
    if (IsEqualIID(riid, IID_IUnknown) ||
        IsEqualIID(riid, IID_ITfUIElement) ||
        IsEqualIID(riid, IID_ITfCandidateListUIElement) ||
        IsEqualIID(riid, __uuidof(ITfCandidateListUIElementBehavior))) {
        *ppvObj = static_cast<ITfCandidateListUIElementBehavior*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) CandidateListUIElement::AddRef() {
    return static_cast<ULONG>(InterlockedIncrement(&refCount_));
}

STDMETHODIMP_(ULONG) CandidateListUIElement::Release() {
    const LONG c = InterlockedDecrement(&refCount_);
    if (c == 0) {
        delete this;
    }
    return static_cast<ULONG>(c);
}

STDMETHODIMP CandidateListUIElement::GetDescription(BSTR* pbstrDescription) {
    if (!pbstrDescription) return E_INVALIDARG;
    *pbstrDescription = SysAllocString(L"超强两笔候选列表");
    return *pbstrDescription ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP CandidateListUIElement::GetGUID(GUID* pguid) {
    if (!pguid) return E_INVALIDARG;
    *pguid = GUID_EBFIME_UIELEMENT_CANDIDATE;
    return S_OK;
}

STDMETHODIMP CandidateListUIElement::Show(BOOL bShow) {
    if (service_ && service_->IsUILessMode()) {
        shown_ = FALSE;
        return S_OK;
    }
    shown_ = (bShow != FALSE) ? TRUE : FALSE;
    if (service_) {
        service_->OnUIElementShowChanged(shown_);
    }
    return S_OK;
}

STDMETHODIMP CandidateListUIElement::IsShown(BOOL* pbShow) {
    if (!pbShow) return E_INVALIDARG;
    *pbShow = shown_;
    return S_OK;
}

STDMETHODIMP CandidateListUIElement::GetUpdatedFlags(DWORD* pdwFlags) {
    if (!pdwFlags) return E_INVALIDARG;
    *pdwFlags = updatedFlags_;
    return S_OK;
}

STDMETHODIMP CandidateListUIElement::GetDocumentMgr(ITfDocumentMgr** ppdim) {
    if (!ppdim) return E_INVALIDARG;
    *ppdim = docMgr_;
    if (docMgr_) {
        docMgr_->AddRef();
        return S_OK;
    }
    return E_FAIL;
}

STDMETHODIMP CandidateListUIElement::GetCount(UINT* puCount) {
    if (!puCount) return E_INVALIDARG;
    *puCount = static_cast<UINT>(candidates_.size());
    return S_OK;
}

STDMETHODIMP CandidateListUIElement::GetSelection(UINT* puIndex) {
    if (!puIndex) return E_INVALIDARG;
    *puIndex = static_cast<UINT>(selectedIndex_);
    return S_OK;
}

STDMETHODIMP CandidateListUIElement::GetString(UINT uIndex, BSTR* pstr) {
    if (!pstr) return E_INVALIDARG;
    *pstr = nullptr;
    if (uIndex >= candidates_.size()) return E_INVALIDARG;
    const auto& c = candidates_[uIndex];
    std::wstring text = c.word;
    if (!isQuanPin_ && !c.fullCode.empty()) {
        text.append(L" (");
        text.append(AsciiToWide(c.fullCode));
        text.push_back(L')');
    }
    *pstr = SysAllocString(text.c_str());
    return *pstr ? S_OK : E_OUTOFMEMORY;
}

STDMETHODIMP CandidateListUIElement::GetPageIndex(UINT* pIndex, UINT uSize, UINT* puPageCnt) {
    if (!puPageCnt) return E_INVALIDARG;
    if (!customPageIndices_.empty()) {
        const UINT pageCnt = candidates_.empty() ? 0 : static_cast<UINT>(customPageIndices_.size());
        *puPageCnt = pageCnt;
        if (pIndex && uSize > 0) {
            const UINT toCopy = std::min(uSize, pageCnt);
            for (UINT i = 0; i < toCopy; ++i) {
                pIndex[i] = customPageIndices_[i];
            }
        }
        return S_OK;
    }
    const UINT pageCnt = candidates_.empty()
                             ? 0
                             : static_cast<UINT>((candidates_.size() + pageSize_ - 1) / pageSize_);
    *puPageCnt = pageCnt;
    if (pIndex && uSize > 0) {
        const UINT toCopy = std::min(uSize, pageCnt);
        for (UINT i = 0; i < toCopy; ++i) {
            pIndex[i] = static_cast<UINT>(i * pageSize_);
        }
    }
    return S_OK;
}

STDMETHODIMP CandidateListUIElement::SetPageIndex(UINT* pIndex, UINT uPageCnt) {
    if (!pIndex || uPageCnt == 0) {
        return E_INVALIDARG;
    }
    if (candidates_.empty()) {
        if (uPageCnt != 1 || pIndex[0] != 0) {
            return E_INVALIDARG;
        }
    } else {
        if (pIndex[0] != 0) {
            return E_INVALIDARG;
        }
        for (UINT i = 0; i < uPageCnt; ++i) {
            if (pIndex[i] >= candidates_.size()) {
                return E_INVALIDARG;
            }
            if (i > 0 && pIndex[i] <= pIndex[i - 1]) {
                return E_INVALIDARG;
            }
        }
    }
    customPageIndices_.assign(pIndex, pIndex + uPageCnt);
    updatedFlags_ |= TF_CLUIE_PAGEINDEX | TF_CLUIE_CURRENTPAGE;
    return S_OK;
}

STDMETHODIMP CandidateListUIElement::GetCurrentPage(UINT* puPage) {
    if (!puPage) return E_INVALIDARG;
    if (candidates_.empty()) {
        *puPage = 0;
        return S_OK;
    }
    if (!customPageIndices_.empty()) {
        UINT page = 0;
        for (UINT i = 0; i < static_cast<UINT>(customPageIndices_.size()); ++i) {
            if (customPageIndices_[i] <= selectedIndex_) {
                page = i;
            } else {
                break;
            }
        }
        *puPage = page;
        return S_OK;
    }
    *puPage = static_cast<UINT>(selectedIndex_ / pageSize_);
    return S_OK;
}

STDMETHODIMP CandidateListUIElement::SetSelection(UINT nIndex) {
    if (nIndex >= candidates_.size()) {
        return E_INVALIDARG;
    }
    if (service_) {
        return service_->OnUIElementSetSelection(nIndex);
    }
    UpdateSelection(nIndex);
    return S_OK;
}

STDMETHODIMP CandidateListUIElement::Finalize() {
    if (service_) {
        return service_->OnUIElementFinalize();
    }
    ClearData();
    return S_OK;
}

STDMETHODIMP CandidateListUIElement::Abort() {
    if (service_) {
        return service_->OnUIElementAbort();
    }
    ClearData();
    return S_OK;
}

void CandidateListUIElement::SetDocumentMgr(ITfDocumentMgr* pDocMgr) {
    if (docMgr_ == pDocMgr) return;
    if (docMgr_) {
        docMgr_->Release();
    }
    docMgr_ = pDocMgr;
    if (docMgr_) {
        docMgr_->AddRef();
    }
    updatedFlags_ |= TF_CLUIE_DOCUMENTMGR;
}

void CandidateListUIElement::UpdateData(const std::wstring& preedit,
                                        bool isQuanPin,
                                        const std::vector<CandidateItem>& candidates,
                                        size_t selectedIndex,
                                        size_t pageSize) {
    preedit_ = preedit;
    isQuanPin_ = isQuanPin;
    candidates_ = candidates;
    customPageIndices_.clear();
    selectedIndex_ = selectedIndex;
    pageSize_ = pageSize > 0 ? pageSize : 9;
    updatedFlags_ = TF_CLUIE_COUNT | TF_CLUIE_SELECTION | TF_CLUIE_STRING |
                    TF_CLUIE_PAGEINDEX | TF_CLUIE_CURRENTPAGE;
}

void CandidateListUIElement::UpdateSelection(size_t selectedIndex) {
    selectedIndex_ = selectedIndex;
    updatedFlags_ = TF_CLUIE_SELECTION | TF_CLUIE_CURRENTPAGE;
}

void CandidateListUIElement::ClearData() {
    preedit_.clear();
    preedit_.shrink_to_fit();
    candidates_.clear();
    candidates_.shrink_to_fit();
    customPageIndices_.clear();
    customPageIndices_.shrink_to_fit();
    selectedIndex_ = 0;
    updatedFlags_ = 0;
}

// ============================================================================
// CandidateWindow (Desktop / Borderless Windowed DirectX popup)
// ============================================================================

CandidateWindow::~CandidateWindow() {
    Destroy();
}

int CandidateWindow::Scale(int px) const {
    return MulDiv(px, dpi_, 96);
}

void CandidateWindow::RecreateFonts(int dpi) {
    if (font_) {
        DeleteObject(font_);
        font_ = nullptr;
    }
    if (smallFont_) {
        DeleteObject(smallFont_);
        smallFont_ = nullptr;
    }
    dpi_ = dpi > 0 ? dpi : 96;
    font_ = CreateFontW(-MulDiv(12, dpi_, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                        CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    smallFont_ = CreateFontW(-MulDiv(9, dpi_, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
}

void CandidateWindow::EnsureDpiForMonitor(HMONITOR hMon) {
    const int newDpi = QueryMonitorDpi(hMon);
    if (newDpi != dpi_ || !font_ || !smallFont_) {
        RecreateFonts(newDpi);
    }
}

bool CandidateWindow::Create(HINSTANCE hInst) {
    if (hwnd_) return true;
    EnsureWindowClass(hInst, &CandidateWindow::WndProc);

    hwnd_ = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
        kCandidateWndClass,
        L"",
        WS_POPUP,
        0, 0, 1, 1,
        nullptr,
        nullptr,
        hInst,
        this);
    if (!hwnd_) {
        return false;
    }

    RecreateFonts(QueryMonitorDpi(nullptr));
    return true;
}

void CandidateWindow::Destroy() {
    if (hwnd_) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    if (font_) {
        DeleteObject(font_);
        font_ = nullptr;
    }
    if (smallFont_) {
        DeleteObject(smallFont_);
        smallFont_ = nullptr;
    }
}

SIZE CandidateWindow::MeasureContent(HDC hdc) {
    HFONT oldFont = font_ ? static_cast<HFONT>(SelectObject(hdc, font_)) : nullptr;

    const int padX = Scale(12);
    const int padY = Scale(8);
    const int gap = Scale(12);
    const int rowGap = Scale(6);
    const int pageReserve = Scale(68);

    std::wstring header = isQuanPin_
                              ? (isFullWidthChar_ ? L"[全拼·全] " : L"[全拼] ")
                              : (isFullWidthChar_ ? L"[全] " : L"");
    header += preedit_;
    SIZE hdrSize{};
    GetTextExtentPoint32W(hdc, header.c_str(), static_cast<int>(header.size()), &hdrSize);

    const int headerH = std::max(Scale(22), static_cast<int>(hdrSize.cy) + Scale(2));
    const int rowW = hdrSize.cx + pageReserve;

    const size_t page = candidates_.empty() ? 0 : (selectedIndex_ / pageSize_);
    const size_t start = page * pageSize_;
    const size_t end = std::min(candidates_.size(), start + pageSize_);

    int candW = 0;
    int candH = Scale(24);
    if (start < end) {
        for (size_t i = start; i < end; ++i) {
            const auto& c = candidates_[i];
            wchar_t numBuf[16]{};
            swprintf_s(numBuf, L"%u.", static_cast<unsigned>(i - start + 1));
            std::wstring label = numBuf;
            label += c.word;
            SIZE itemSz{};
            GetTextExtentPoint32W(hdc, label.c_str(), static_cast<int>(label.size()), &itemSz);
            candW += itemSz.cx;
            if (!isQuanPin_ && !c.fullCode.empty()) {
                if (smallFont_) SelectObject(hdc, smallFont_);
                std::wstring hint = L" " + AsciiToWide(c.fullCode);
                SIZE hintSz{};
                GetTextExtentPoint32W(hdc, hint.c_str(), static_cast<int>(hint.size()), &hintSz);
                candW += hintSz.cx;
                if (font_) SelectObject(hdc, font_);
            }
            candW += gap;
            candH = std::max(candH, static_cast<int>(itemSz.cy) + Scale(6));
        }
    } else {
        candW = Scale(120);
    }

    if (oldFont) SelectObject(hdc, oldFont);

    SIZE sz{};
    sz.cx = std::max(rowW, candW) + padX * 2;
    sz.cy = headerH + rowGap + candH + padY * 2;
    sz.cx = std::max<LONG>(sz.cx, Scale(180));
    return sz;
}

void CandidateWindow::UpdateAndShow(const std::wstring& preedit,
                                    bool isQuanPin,
                                    bool isFullWidthChar,
                                    const std::vector<CandidateItem>& candidates,
                                    size_t selectedIndex,
                                    size_t pageSize,
                                    const RECT& anchorRect) {
    if (!hwnd_ && !Create(g_hInst)) {
        return;
    }

    preedit_ = preedit;
    isQuanPin_ = isQuanPin;
    isFullWidthChar_ = isFullWidthChar;
    candidates_ = candidates;
    selectedIndex_ = selectedIndex;
    pageSize_ = pageSize > 0 ? pageSize : 9;

    int x = anchorRect.left;
    int y = anchorRect.bottom + Scale(6);
    bool hasValidAnchor = !(anchorRect.left == 0 && anchorRect.top == 0 &&
                            anchorRect.right == 0 && anchorRect.bottom == 0);

    if (!hasValidAnchor) {
        GUITHREADINFO gti{};
        gti.cbSize = sizeof(gti);
        if (GetGUIThreadInfo(0, &gti) && gti.hwndCaret) {
            POINT pt{gti.rcCaret.left, gti.rcCaret.bottom};
            ClientToScreen(gti.hwndCaret, &pt);
            x = pt.x;
            y = pt.y + Scale(6);
            hasValidAnchor = true;
        }
    }

    POINT ptRef{x, y};
    if (!hasValidAnchor) {
        HWND fg = GetForegroundWindow();
        RECT fgRect{};
        if (fg && GetWindowRect(fg, &fgRect)) {
            ptRef.x = fgRect.left + Scale(40);
            ptRef.y = fgRect.bottom - Scale(100);
        } else {
            ptRef.x = 100;
            ptRef.y = 100;
        }
    }

    HMONITOR hMon = MonitorFromPoint(ptRef, MONITOR_DEFAULTTONEAREST);
    EnsureDpiForMonitor(hMon);

    HDC hdc = GetDC(hwnd_);
    if (!hdc) return;
    SIZE sz = MeasureContent(hdc);
    ReleaseDC(hwnd_, hdc);

    if (!hasValidAnchor) {
        HWND fg = GetForegroundWindow();
        RECT fgRect{};
        if (fg && GetWindowRect(fg, &fgRect)) {
            x = fgRect.left + Scale(40);
            y = fgRect.bottom - sz.cy - Scale(60);
        } else {
            x = 100;
            y = 100;
        }
    }

    // Clamp to current monitor work area
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hMon, &mi)) {
        if (x + sz.cx > mi.rcWork.right) {
            x = mi.rcWork.right - sz.cx - Scale(4);
        }
        if (x < mi.rcWork.left) {
            x = mi.rcWork.left + Scale(4);
        }
        if (y + sz.cy > mi.rcWork.bottom) {
            y = (hasValidAnchor && anchorRect.top > mi.rcWork.top + sz.cy)
                    ? (anchorRect.top - sz.cy - Scale(6))
                    : (mi.rcWork.bottom - sz.cy - Scale(4));
        }
        if (y < mi.rcWork.top) {
            y = mi.rcWork.top + Scale(4);
        }
    }

    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, sz.cx, sz.cy,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hwnd_, nullptr, TRUE);
    UpdateWindow(hwnd_);
}

void CandidateWindow::Hide() {
    if (hwnd_ && IsWindowVisible(hwnd_)) {
        ShowWindow(hwnd_, SW_HIDE);
    }
    ClearData();
}

void CandidateWindow::ClearData() {
    preedit_.clear();
    preedit_.shrink_to_fit();
    candidates_.clear();
    candidates_.shrink_to_fit();
    selectedIndex_ = 0;
}

void CandidateWindow::OnPaint(HDC hdc) {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;

    // Double buffer
    HDC memDC = CreateCompatibleDC(hdc);
    if (!memDC) return;
    HBITMAP bmp = CreateCompatibleBitmap(hdc, rc.right, rc.bottom);
    if (!bmp) {
        DeleteDC(memDC);
        return;
    }
    HBITMAP oldBmp = static_cast<HBITMAP>(SelectObject(memDC, bmp));

    // Clean modern dark-slate theme for high readability in both apps and games
    HBRUSH bgBrush = CreateSolidBrush(RGB(30, 32, 38));
    FillRect(memDC, &rc, bgBrush);
    DeleteObject(bgBrush);

    HPEN borderPen = CreatePen(PS_SOLID, 1, RGB(82, 120, 200));
    HPEN oldPen = static_cast<HPEN>(SelectObject(memDC, borderPen));
    HBRUSH nullBrush = static_cast<HBRUSH>(GetStockObject(NULL_BRUSH));
    HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(memDC, nullBrush));
    Rectangle(memDC, rc.left, rc.top, rc.right, rc.bottom);
    SelectObject(memDC, oldBrush);
    SelectObject(memDC, oldPen);
    DeleteObject(borderPen);

    SetBkMode(memDC, TRANSPARENT);
    HFONT oldFont = font_ ? static_cast<HFONT>(SelectObject(memDC, font_)) : nullptr;

    const int padX = Scale(12);
    const int padY = Scale(8);
    const int gap = Scale(12);
    const int rowGap = Scale(6);
    const int pageW = Scale(56);

    // Header: mode badge + preedit + page indicator
    std::wstring badge = isQuanPin_
                             ? (isFullWidthChar_ ? L"[全拼·全] " : L"[全拼] ")
                             : (isFullWidthChar_ ? L"[全] " : L"");
    SIZE badgeSz{};
    if (!badge.empty()) {
        GetTextExtentPoint32W(memDC, badge.c_str(), static_cast<int>(badge.size()), &badgeSz);
    }
    SIZE lineMetricsSz{};
    GetTextExtentPoint32W(memDC, L"A", 1, &lineMetricsSz);
    const int headerH = std::max({Scale(22), static_cast<int>(badgeSz.cy) + Scale(2), static_cast<int>(lineMetricsSz.cy) + Scale(2)});

    if (!badge.empty()) {
        SetTextColor(memDC, isQuanPin_ ? RGB(255, 196, 84) : RGB(110, 190, 255));
        RECT hdrRc{padX, padY, rc.right - padX, padY + headerH};
        DrawTextW(memDC, badge.c_str(), -1, &hdrRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }

    SetTextColor(memDC, RGB(240, 242, 246));
    RECT preRc{padX + badgeSz.cx, padY, rc.right - padX - pageW - Scale(4), padY + headerH};
    DrawTextW(memDC, preedit_.c_str(), -1, &preRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    const size_t totalPages = candidates_.empty()
                                  ? 0
                                  : ((candidates_.size() + pageSize_ - 1) / pageSize_);
    const size_t page = candidates_.empty() ? 0 : (selectedIndex_ / pageSize_);
    if (totalPages > 0) {
        wchar_t pageBuf[32]{};
        swprintf_s(pageBuf, L"%u/%u",
                   static_cast<unsigned>(page + 1),
                   static_cast<unsigned>(totalPages));
        if (smallFont_) SelectObject(memDC, smallFont_);
        SetTextColor(memDC, RGB(150, 158, 174));
        RECT pgRc{rc.right - padX - pageW, padY, rc.right - padX, padY + headerH};
        DrawTextW(memDC, pageBuf, -1, &pgRc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        if (font_) SelectObject(memDC, font_);
    }

    // Candidate row
    int x = padX;
    const int y = padY + headerH + rowGap;
    const size_t start = page * pageSize_;
    const size_t end = std::min(candidates_.size(), start + pageSize_);

    if (start >= end) {
        SetTextColor(memDC, RGB(140, 146, 160));
        RECT emptyRc{x, y, rc.right - padX, rc.bottom - padY};
        DrawTextW(memDC, L"(无候选)", -1, &emptyRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    } else {
        for (size_t i = start; i < end; ++i) {
            const auto& c = candidates_[i];
            const bool selected = (i == selectedIndex_);

            wchar_t numBuf[16]{};
            swprintf_s(numBuf, L"%u.", static_cast<unsigned>(i - start + 1));
            std::wstring mainLabel = numBuf + c.word;
            SIZE mainSz{};
            GetTextExtentPoint32W(memDC, mainLabel.c_str(), static_cast<int>(mainLabel.size()), &mainSz);

            std::wstring hint;
            SIZE hintSz{};
            if (!isQuanPin_ && !c.fullCode.empty()) {
                hint = L" " + AsciiToWide(c.fullCode);
                if (smallFont_) SelectObject(memDC, smallFont_);
                GetTextExtentPoint32W(memDC, hint.c_str(), static_cast<int>(hint.size()), &hintSz);
                if (font_) SelectObject(memDC, font_);
            }

            const int itemW = mainSz.cx + hintSz.cx;
            if (selected) {
                RECT selRc{x - Scale(4), y - Scale(1), x + itemW + Scale(4), y + mainSz.cy + Scale(4)};
                HBRUSH selBrush = CreateSolidBrush(RGB(56, 98, 178));
                FillRect(memDC, &selRc, selBrush);
                DeleteObject(selBrush);
            }

            SetTextColor(memDC, selected ? RGB(255, 255, 255) : RGB(226, 230, 238));
            RECT itemRc{x, y, x + mainSz.cx + Scale(2), y + mainSz.cy + Scale(4)};
            DrawTextW(memDC, mainLabel.c_str(), -1, &itemRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

            if (!hint.empty()) {
                if (smallFont_) SelectObject(memDC, smallFont_);
                SetTextColor(memDC, selected ? RGB(210, 226, 255) : RGB(138, 152, 176));
                RECT hintRc{x + mainSz.cx, y + Scale(2), x + itemW + Scale(2), y + mainSz.cy + Scale(4)};
                DrawTextW(memDC, hint.c_str(), -1, &hintRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
                if (font_) SelectObject(memDC, font_);
            }

            x += itemW + gap;
        }
    }

    if (oldFont) SelectObject(memDC, oldFont);
    BitBlt(hdc, 0, 0, rc.right, rc.bottom, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(bmp);
    DeleteDC(memDC);
}

LRESULT CALLBACK CandidateWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    CandidateWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<CandidateWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<CandidateWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    switch (msg) {
    case WM_MOUSEACTIVATE:
        // Critical for DirectX games: never steal keyboard focus
        return MA_NOACTIVATE;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        if (self) {
            self->OnPaint(hdc);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }

    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace ebf
