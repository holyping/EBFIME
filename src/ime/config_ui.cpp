#include "ime/config_ui.h"

#include <algorithm>
#include <cwchar>

#include "common/settings.h"
#include "ime/globals.h"
#include "ime/resource.h"

namespace ebf {

namespace {

constexpr int IDC_CFG_MODE_CN     = 2001;
constexpr int IDC_CFG_MODE_EN     = 2002;
constexpr int IDC_CFG_PUNCT_FULL  = 2003;
constexpr int IDC_CFG_PUNCT_HALF  = 2004;
constexpr int IDC_CFG_CHAR_HALF   = 2005;
constexpr int IDC_CFG_CHAR_FULL   = 2006;
constexpr int IDC_CFG_AUTOCOMMIT  = 2007;
constexpr int IDC_CFG_PAGESIZE    = 2008;
constexpr int IDC_CFG_OK          = IDOK;
constexpr int IDC_CFG_CANCEL      = IDCANCEL;

struct ConfigDlgState {
    HWND hwnd = nullptr;
    HWND hwndParent = nullptr;
    HWND radioModeCn = nullptr;
    HWND radioModeEn = nullptr;
    HWND radioPunctFull = nullptr;
    HWND radioPunctHalf = nullptr;
    HWND radioCharHalf = nullptr;
    HWND radioCharFull = nullptr;
    HWND chkAutoCommit = nullptr;
    HWND comboPageSize = nullptr;
    HFONT font = nullptr;
    HFONT titleFont = nullptr;
    int dpi = 96;
    bool saved = false;
    bool closed = false;
    EbfSettings settings{};

    int Scale(int px) const { return MulDiv(px, dpi, 96); }
};

void EnsureConfigClass(HINSTANCE hInst, WNDPROC wndProc) {
    WNDCLASSEXW existing{};
    if (GetClassInfoExW(hInst, kConfigWndClass, &existing)) {
        return;
    }
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = wndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = static_cast<HICON>(LoadImageW(
        hInst, MAKEINTRESOURCEW(IDI_EBFIME_ICON),
        IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON),
        LR_DEFAULTCOLOR | LR_SHARED));
    wc.hIconSm = static_cast<HICON>(LoadImageW(
        hInst, MAKEINTRESOURCEW(IDI_EBFIME_ICON),
        IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR | LR_SHARED));
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.lpszClassName = kConfigWndClass;
    RegisterClassExW(&wc);
}

void CreateConfigControls(HWND hwnd, ConfigDlgState* st) {
    HDC hdc = GetDC(hwnd);
    st->dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
    if (hdc) ReleaseDC(hwnd, hdc);

    st->font = CreateFontW(-MulDiv(9, st->dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    st->titleFont = CreateFontW(-MulDiv(12, st->dpi, 72), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");

    auto setFont = [](HWND h, HFONT f) {
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
    };

    const int x0 = st->Scale(20);
    int y = st->Scale(16);

    HWND hTitle = CreateWindowExW(0, L"STATIC", L"超强两笔输入法 设置",
                                  WS_CHILD | WS_VISIBLE,
                                  x0, y, st->Scale(340), st->Scale(24),
                                  hwnd, nullptr, nullptr, nullptr);
    setFont(hTitle, st->titleFont);
    y += st->Scale(34);

    // Group 1: Default input mode (Chinese / English)
    HWND hLblMode = CreateWindowExW(0, L"STATIC", L"默认输入模式：",
                                    WS_CHILD | WS_VISIBLE,
                                    x0, y, st->Scale(106), st->Scale(22),
                                    hwnd, nullptr, nullptr, nullptr);
    setFont(hLblMode, st->font);
    st->radioModeCn = CreateWindowExW(0, L"BUTTON", L"中文模式",
                                      WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | WS_GROUP,
                                      x0 + st->Scale(110), y - st->Scale(2), st->Scale(100), st->Scale(24),
                                      hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CFG_MODE_CN)), nullptr, nullptr);
    st->radioModeEn = CreateWindowExW(0, L"BUTTON", L"英文模式",
                                      WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON,
                                      x0 + st->Scale(220), y - st->Scale(2), st->Scale(100), st->Scale(24),
                                      hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CFG_MODE_EN)), nullptr, nullptr);
    setFont(st->radioModeCn, st->font);
    setFont(st->radioModeEn, st->font);
    SendMessageW(st->settings.defaultEnglish ? st->radioModeEn : st->radioModeCn, BM_SETCHECK, BST_CHECKED, 0);
    y += st->Scale(34);

    // Group 2: Default punctuation mode (Full / Half)
    HWND hLblPunct = CreateWindowExW(0, L"STATIC", L"默认标点模式：",
                                     WS_CHILD | WS_VISIBLE,
                                     x0, y, st->Scale(106), st->Scale(22),
                                     hwnd, nullptr, nullptr, nullptr);
    setFont(hLblPunct, st->font);
    st->radioPunctFull = CreateWindowExW(0, L"BUTTON", L"中文全角标点",
                                         WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | WS_GROUP,
                                         x0 + st->Scale(110), y - st->Scale(2), st->Scale(110), st->Scale(24),
                                         hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CFG_PUNCT_FULL)), nullptr, nullptr);
    st->radioPunctHalf = CreateWindowExW(0, L"BUTTON", L"英文半角标点",
                                         WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON,
                                         x0 + st->Scale(220), y - st->Scale(2), st->Scale(120), st->Scale(24),
                                         hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CFG_PUNCT_HALF)), nullptr, nullptr);
    setFont(st->radioPunctFull, st->font);
    setFont(st->radioPunctHalf, st->font);
    SendMessageW(st->settings.defaultFullWidthPunct ? st->radioPunctFull : st->radioPunctHalf, BM_SETCHECK, BST_CHECKED, 0);
    y += st->Scale(34);

    // Group 3: Default character width (Half / Full)
    HWND hLblChar = CreateWindowExW(0, L"STATIC", L"默认文字宽度：",
                                    WS_CHILD | WS_VISIBLE,
                                    x0, y, st->Scale(106), st->Scale(22),
                                    hwnd, nullptr, nullptr, nullptr);
    setFont(hLblChar, st->font);
    st->radioCharHalf = CreateWindowExW(0, L"BUTTON", L"半角文字",
                                        WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | WS_GROUP,
                                        x0 + st->Scale(110), y - st->Scale(2), st->Scale(100), st->Scale(24),
                                        hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CFG_CHAR_HALF)), nullptr, nullptr);
    st->radioCharFull = CreateWindowExW(0, L"BUTTON", L"全角文字",
                                        WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON,
                                        x0 + st->Scale(220), y - st->Scale(2), st->Scale(100), st->Scale(24),
                                        hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CFG_CHAR_FULL)), nullptr, nullptr);
    setFont(st->radioCharHalf, st->font);
    setFont(st->radioCharFull, st->font);
    SendMessageW(st->settings.defaultFullWidthChar ? st->radioCharFull : st->radioCharHalf, BM_SETCHECK, BST_CHECKED, 0);
    y += st->Scale(38);

    // Checkbox: Auto-commit unique terminal candidate
    st->chkAutoCommit = CreateWindowExW(0, L"BUTTON", L"唯一终码自动上屏（无更长扩展编码时直接上屏）",
                                        WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                        x0, y, st->Scale(350), st->Scale(24),
                                        hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CFG_AUTOCOMMIT)), nullptr, nullptr);
    setFont(st->chkAutoCommit, st->font);
    SendMessageW(st->chkAutoCommit, BM_SETCHECK, st->settings.autoCommitUnique ? BST_CHECKED : BST_UNCHECKED, 0);
    y += st->Scale(36);

    // ComboBox: Candidates per page (5..9)
    HWND hLblPage = CreateWindowExW(0, L"STATIC", L"每页候选个数：",
                                    WS_CHILD | WS_VISIBLE,
                                    x0, y + st->Scale(3), st->Scale(106), st->Scale(22),
                                    hwnd, nullptr, nullptr, nullptr);
    setFont(hLblPage, st->font);
    st->comboPageSize = CreateWindowExW(0, L"COMBOBOX", nullptr,
                                        WS_CHILD | WS_VISIBLE | CBS_DROPDOWNLIST | WS_VSCROLL,
                                        x0 + st->Scale(110), y, st->Scale(80), st->Scale(160),
                                        hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CFG_PAGESIZE)), nullptr, nullptr);
    setFont(st->comboPageSize, st->font);
    for (int n = 5; n <= 9; ++n) {
        wchar_t num[8]{};
        swprintf_s(num, L"%d", n);
        SendMessageW(st->comboPageSize, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(num));
    }
    const int selIdx = static_cast<int>(std::clamp<uint32_t>(st->settings.pageSize, 5, 9)) - 5;
    SendMessageW(st->comboPageSize, CB_SETCURSEL, selIdx, 0);
    y += st->Scale(44);

    // Buttons: OK / Cancel
    HWND hOk = CreateWindowExW(0, L"BUTTON", L"确定",
                               WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON,
                               st->Scale(196), y, st->Scale(84), st->Scale(30),
                               hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CFG_OK)), nullptr, nullptr);
    HWND hCancel = CreateWindowExW(0, L"BUTTON", L"取消",
                                   WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                   st->Scale(288), y, st->Scale(84), st->Scale(30),
                                   hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_CFG_CANCEL)), nullptr, nullptr);
    setFont(hOk, st->font);
    setFont(hCancel, st->font);
}

LRESULT CALLBACK ConfigWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ConfigDlgState* st = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        st = static_cast<ConfigDlgState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->hwnd = hwnd;
    } else {
        st = reinterpret_cast<ConfigDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    switch (msg) {
    case WM_CREATE:
        if (st) CreateConfigControls(hwnd, st);
        return 0;

    case WM_CTLCOLORSTATIC: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        SetBkMode(hdc, TRANSPARENT);
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
    }

    case WM_COMMAND:
        if (st) {
            const WORD id = LOWORD(wParam);
            if (id == IDC_CFG_OK) {
                st->settings.defaultEnglish = (SendMessageW(st->radioModeEn, BM_GETCHECK, 0, 0) == BST_CHECKED);
                st->settings.defaultFullWidthPunct = (SendMessageW(st->radioPunctFull, BM_GETCHECK, 0, 0) == BST_CHECKED);
                st->settings.defaultFullWidthChar = (SendMessageW(st->radioCharFull, BM_GETCHECK, 0, 0) == BST_CHECKED);
                st->settings.autoCommitUnique = (SendMessageW(st->chkAutoCommit, BM_GETCHECK, 0, 0) == BST_CHECKED);
                const LRESULT idx = SendMessageW(st->comboPageSize, CB_GETCURSEL, 0, 0);
                if (idx >= 0 && idx <= 4) {
                    st->settings.pageSize = static_cast<uint32_t>(idx + 5);
                }
                st->saved = SaveSettings(st->settings);
                st->closed = true;
                if (st->hwndParent && IsWindow(st->hwndParent)) {
                    EnableWindow(st->hwndParent, TRUE);
                }
                DestroyWindow(hwnd);
                return 0;
            }
            if (id == IDC_CFG_CANCEL) {
                st->closed = true;
                if (st->hwndParent && IsWindow(st->hwndParent)) {
                    EnableWindow(st->hwndParent, TRUE);
                }
                DestroyWindow(hwnd);
                return 0;
            }
        }
        break;

    case WM_CLOSE:
        if (st) {
            st->closed = true;
            if (st->hwndParent && IsWindow(st->hwndParent)) {
                EnableWindow(st->hwndParent, TRUE);
            }
        }
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        if (st) {
            if (st->font) { DeleteObject(st->font); st->font = nullptr; }
            if (st->titleFont) { DeleteObject(st->titleFont); st->titleFont = nullptr; }
            st->hwnd = nullptr;
            st->closed = true;
        }
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

bool ShowConfigDialog(HWND hwndParent) {
    EnsureConfigClass(g_hInst, ConfigWndProc);

    ConfigDlgState st;
    st.hwndParent = (hwndParent && IsWindow(hwndParent)) ? hwndParent : nullptr;
    st.settings = LoadSettings();

    HDC screenDC = GetDC(nullptr);
    st.dpi = screenDC ? GetDeviceCaps(screenDC, LOGPIXELSY) : 96;
    if (screenDC) ReleaseDC(nullptr, screenDC);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU;
    RECT rc{0, 0, st.Scale(392), st.Scale(286)};
    AdjustWindowRect(&rc, style, FALSE);
    const int winW = rc.right - rc.left;
    const int winH = rc.bottom - rc.top;

    int posX = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    int posY = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;
    if (st.hwndParent) {
        RECT prc{};
        if (GetWindowRect(st.hwndParent, &prc)) {
            posX = prc.left + ((prc.right - prc.left) - winW) / 2;
            posY = prc.top + ((prc.bottom - prc.top) - winH) / 2;
        }
    }

    HWND hwnd = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        kConfigWndClass,
        L"超强两笔输入法 设置",
        style,
        posX, posY, winW, winH,
        st.hwndParent,
        nullptr,
        g_hInst,
        &st);
    if (!hwnd) {
        return false;
    }

    if (st.hwndParent) {
        EnableWindow(st.hwndParent, FALSE);
    }

    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);

    MSG msg{};
    bool gotQuit = false;
    WPARAM quitCode = 0;
    while (!st.closed) {
        const BOOL ret = GetMessageW(&msg, nullptr, 0, 0);
        if (ret == 0) {
            gotQuit = true;
            quitCode = msg.wParam;
            break;
        }
        if (ret < 0) {
            break;
        }
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (st.hwnd && IsWindow(st.hwnd)) {
        DestroyWindow(st.hwnd);
        st.hwnd = nullptr;
    }
    if (st.font) {
        DeleteObject(st.font);
        st.font = nullptr;
    }
    if (st.titleFont) {
        DeleteObject(st.titleFont);
        st.titleFont = nullptr;
    }

    if (st.hwndParent && IsWindow(st.hwndParent)) {
        EnableWindow(st.hwndParent, TRUE);
        SetForegroundWindow(st.hwndParent);
    }

    if (gotQuit) {
        PostQuitMessage(static_cast<int>(quitCode));
    }

    return st.saved;
}

} // namespace ebf
