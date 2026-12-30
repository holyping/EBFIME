#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shobjidl.h>

#include <string>
#include <vector>

#include "setup/resource.h"

#pragma comment(linker, "/manifestdependency:\"type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace {

constexpr wchar_t kAppName[] = L"超强两笔输入法";
constexpr wchar_t kAppVersion[] = L"1.0.0";
constexpr wchar_t kAppPublisher[] = L"超强两笔";
constexpr wchar_t kUninstallKey[] = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\EBFIME";
constexpr wchar_t kDefaultInstallDir[] = L"C:\\Program Files\\EBFIME";
constexpr wchar_t kWndClass[] = L"EBFIMESetupWindow";
constexpr wchar_t kUninstallExeName[] = L"EBFIME_Uninstall.exe";

struct AppState {
    HWND hwnd = nullptr;
    HWND hwndStatus = nullptr;
    HWND hwndEditDir = nullptr;
    HWND hwndBrowse = nullptr;
    HWND hwndLog = nullptr;
    HWND hwndInstall = nullptr;
    HWND hwndUninstall = nullptr;
    HWND hwndClose = nullptr;
    HFONT font = nullptr;
    HFONT titleFont = nullptr;
    HICON headerIcon = nullptr;
    int dpi = 96;
};

AppState g_app;

int Scale(int px) {
    return MulDiv(px, g_app.dpi, 96);
}

std::wstring TrimBackslash(std::wstring path) {
    while (!path.empty() && (path.back() == L' ' || path.back() == L'\t')) {
        path.pop_back();
    }
    while (path.size() > 3 && (path.back() == L'\\' || path.back() == L'/')) {
        path.pop_back();
    }
    return path;
}

std::wstring ReadInstalledDir() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, kUninstallKey, 0, KEY_READ | KEY_WOW64_64KEY, &hKey) != ERROR_SUCCESS) {
        return {};
    }
    wchar_t buf[MAX_PATH * 2]{};
    DWORD size = sizeof(buf);
    DWORD type = 0;
    const LONG ret = RegQueryValueExW(hKey, L"InstallLocation", nullptr, &type, reinterpret_cast<BYTE*>(buf), &size);
    RegCloseKey(hKey);
    if (ret == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ)) {
        return TrimBackslash(buf);
    }
    return {};
}

std::wstring GetCurrentExePath() {
    wchar_t buf[MAX_PATH * 2]{};
    const DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(sizeof(buf) / sizeof(buf[0])));
    return len > 0 ? std::wstring(buf, len) : std::wstring();
}

std::wstring GetSystemDirPath(bool wow64) {
    wchar_t buf[MAX_PATH]{};
    UINT len = 0;
    if (wow64) {
        len = GetSystemWow64DirectoryW(buf, MAX_PATH);
    } else {
        len = GetSystemDirectoryW(buf, MAX_PATH);
    }
    return len > 0 ? std::wstring(buf, len) : std::wstring();
}

void AppendLog(HWND hwndLog, const std::wstring& line) {
    if (!hwndLog) return;
    std::wstring text = line + L"\r\n";
    const int len = GetWindowTextLengthW(hwndLog);
    SendMessageW(hwndLog, EM_SETSEL, len, len);
    SendMessageW(hwndLog, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(text.c_str()));
    SendMessageW(hwndLog, EM_SCROLLCARET, 0, 0);
}

void RefreshStatus() {
    const std::wstring installed = ReadInstalledDir();
    if (!installed.empty()) {
        std::wstring msg = L"当前状态：已安装于 " + installed;
        SetWindowTextW(g_app.hwndStatus, msg.c_str());
        EnableWindow(g_app.hwndUninstall, TRUE);
    } else {
        SetWindowTextW(g_app.hwndStatus, L"当前状态：未安装");
        EnableWindow(g_app.hwndUninstall, FALSE);
    }
}

bool RunHiddenProcess(const std::wstring& cmdLine, DWORD& exitCode) {
    exitCode = 1;
    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};

    if (!CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }

    WaitForSingleObject(pi.hProcess, 30000);
    GetExitCodeProcess(pi.hProcess, &exitCode);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

bool ExtractResourceToFile(int resId, const std::wstring& destPath, std::wstring& errMsg) {
    HRSRC hRes = FindResourceW(nullptr, MAKEINTRESOURCEW(resId), RT_RCDATA);
    if (!hRes) {
        errMsg = L"找不到内嵌资源 ID=" + std::to_wstring(resId);
        return false;
    }
    const DWORD size = SizeofResource(nullptr, hRes);
    HGLOBAL hData = LoadResource(nullptr, hRes);
    if (!hData || size == 0) {
        errMsg = L"加载内嵌资源失败 ID=" + std::to_wstring(resId);
        return false;
    }
    const void* pData = LockResource(hData);
    if (!pData) {
        errMsg = L"锁定内嵌资源失败 ID=" + std::to_wstring(resId);
        return false;
    }

    auto tryWrite = [&]() -> DWORD {
        HANDLE hFile = CreateFileW(destPath.c_str(), GENERIC_WRITE, 0, nullptr,
                                   CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hFile == INVALID_HANDLE_VALUE) {
            return GetLastError();
        }
        DWORD written = 0;
        const BOOL ok = WriteFile(hFile, pData, size, &written, nullptr);
        const DWORD err = ok ? ERROR_SUCCESS : GetLastError();
        CloseHandle(hFile);
        if (ok && written != size) {
            return ERROR_WRITE_FAULT;
        }
        return err;
    };

    DWORD err = tryWrite();
    if (err == ERROR_SHARING_VIOLATION || err == ERROR_ACCESS_DENIED) {
        // Rename locked DLL aside so upgrade succeeds without requiring reboot first.
        const std::wstring backupPath = destPath + L".old." + std::to_wstring(GetTickCount64());
        if (MoveFileExW(destPath.c_str(), backupPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
            MoveFileExW(backupPath.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
            err = tryWrite();
        }
    }

    if (err != ERROR_SUCCESS) {
        errMsg = L"写入失败 (错误码 " + std::to_wstring(err) + L")：" + destPath;
        return false;
    }
    return true;
}

bool WriteUninstallEntry(const std::wstring& installDir) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, kUninstallKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_WRITE | KEY_WOW64_64KEY, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }

    auto setSz = [&](const wchar_t* name, const std::wstring& val) {
        RegSetValueExW(hKey, name, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(val.c_str()),
                       static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
    };

    const std::wstring uninstallCmd = L"\"" + installDir + L"\\" + kUninstallExeName + L"\" --uninstall";
    const std::wstring displayIcon = installDir + L"\\" + kUninstallExeName;

    setSz(L"DisplayName", kAppName);
    setSz(L"DisplayVersion", kAppVersion);
    setSz(L"Publisher", kAppPublisher);
    setSz(L"InstallLocation", installDir);
    setSz(L"UninstallString", uninstallCmd);
    setSz(L"DisplayIcon", displayIcon);

    DWORD one = 1;
    RegSetValueExW(hKey, L"NoModify", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&one), sizeof(one));
    RegSetValueExW(hKey, L"NoRepair", 0, REG_DWORD, reinterpret_cast<const BYTE*>(&one), sizeof(one));

    RegCloseKey(hKey);
    return true;
}

std::wstring PickFolder(HWND owner, const std::wstring& initialDir) {
    std::wstring result;
    IFileOpenDialog* pDlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_IFileOpenDialog, reinterpret_cast<void**>(&pDlg))) || !pDlg) {
        return result;
    }

    DWORD opts = 0;
    pDlg->GetOptions(&opts);
    pDlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    pDlg->SetTitle(L"选择超强两笔输入法安装目录");

    if (!initialDir.empty()) {
        IShellItem* pInit = nullptr;
        if (SUCCEEDED(SHCreateItemFromParsingName(initialDir.c_str(), nullptr,
                                                  IID_IShellItem, reinterpret_cast<void**>(&pInit))) && pInit) {
            pDlg->SetFolder(pInit);
            pInit->Release();
        }
    }

    if (SUCCEEDED(pDlg->Show(owner))) {
        IShellItem* pItem = nullptr;
        if (SUCCEEDED(pDlg->GetResult(&pItem)) && pItem) {
            PWSTR pszPath = nullptr;
            if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszPath)) && pszPath) {
                result = pszPath;
                CoTaskMemFree(pszPath);
            }
            pItem->Release();
        }
    }

    pDlg->Release();
    return result;
}

bool DoInstall(const std::wstring& rawDir, HWND hwndOwner, HWND hwndLog) {
    const std::wstring installDir = TrimBackslash(rawDir);
    if (installDir.empty()) {
        MessageBoxW(hwndOwner, L"请先指定有效的安装目录。", kAppName, MB_ICONWARNING | MB_OK);
        return false;
    }

    AppendLog(hwndLog, L"开始安装到：" + installDir);

    const int dirRet = SHCreateDirectoryExW(hwndOwner, installDir.c_str(), nullptr);
    if (dirRet != ERROR_SUCCESS && dirRet != ERROR_ALREADY_EXISTS && dirRet != ERROR_FILE_EXISTS) {
        AppendLog(hwndLog, L"[错误] 无法创建目录，错误码：" + std::to_wstring(dirRet));
        MessageBoxW(hwndOwner, L"无法创建安装目录，请检查路径或权限。", kAppName, MB_ICONERROR | MB_OK);
        return false;
    }

    struct PayloadFile {
        int resId;
        const wchar_t* name;
    };
    static const PayloadFile kPayloads[] = {
        {IDR_FILE_DLL64, L"EBFIME64.dll"},
        {IDR_FILE_DLL32, L"EBFIME32.dll"},
        {IDR_FILE_CQLB,  L"cqlb.mb"},
        {IDR_FILE_QP,    L"quanpin.mb"},
        {IDR_FILE_PUNCT, L"punct.mb"},
    };

    std::wstring errMsg;
    for (const auto& pf : kPayloads) {
        const std::wstring dest = installDir + L"\\" + pf.name;
        if (!ExtractResourceToFile(pf.resId, dest, errMsg)) {
            AppendLog(hwndLog, L"[错误] " + errMsg);
            MessageBoxW(hwndOwner, errMsg.c_str(), kAppName, MB_ICONERROR | MB_OK);
            return false;
        }
        AppendLog(hwndLog, L"已释放文件：" + std::wstring(pf.name));
    }

    // Copy self as uninstaller
    const std::wstring selfPath = GetCurrentExePath();
    const std::wstring uninstPath = installDir + L"\\" + kUninstallExeName;
    if (!selfPath.empty() && _wcsicmp(selfPath.c_str(), uninstPath.c_str()) != 0) {
        if (CopyFileW(selfPath.c_str(), uninstPath.c_str(), FALSE)) {
            AppendLog(hwndLog, L"已生成卸载程序：" + std::wstring(kUninstallExeName));
        } else {
            AppendLog(hwndLog, L"[警告] 复制卸载程序失败，错误码：" + std::to_wstring(GetLastError()));
        }
    }

    // Grant ALL APPLICATION PACKAGES (S-1-15-2-1) RX so UWP / AppContainer / Games can load the DLL and .mb files
    DWORD exitCode = 0;
    const std::wstring icaclsCmd = L"icacls.exe \"" + installDir + L"\" /grant \"*S-1-15-2-1:(OI)(CI)(RX)\" /T";
    if (RunHiddenProcess(icaclsCmd, exitCode) && exitCode == 0) {
        AppendLog(hwndLog, L"已配置 AppContainer (ALL APPLICATION PACKAGES) 读取权限。");
    } else {
        AppendLog(hwndLog, L"[警告] 配置 icacls 权限返回码：" + std::to_wstring(exitCode));
    }

    // Register 64-bit DLL
    const std::wstring sys64 = GetSystemDirPath(false);
    const std::wstring dll64 = installDir + L"\\EBFIME64.dll";
    const std::wstring reg64Cmd = L"\"" + sys64 + L"\\regsvr32.exe\" /s \"" + dll64 + L"\"";
    if (!RunHiddenProcess(reg64Cmd, exitCode) || exitCode != 0) {
        AppendLog(hwndLog, L"[错误] 注册 64 位 EBFIME64.dll 失败，返回码：" + std::to_wstring(exitCode));
        MessageBoxW(hwndOwner, L"注册 64 位输入法 DLL 失败。", kAppName, MB_ICONERROR | MB_OK);
        return false;
    }
    AppendLog(hwndLog, L"已注册 64 位输入法：EBFIME64.dll");

    // Register 32-bit DLL (for 32-bit DirectX games)
    const std::wstring sys32 = GetSystemDirPath(true);
    if (!sys32.empty()) {
        const std::wstring dll32 = installDir + L"\\EBFIME32.dll";
        const std::wstring reg32Cmd = L"\"" + sys32 + L"\\regsvr32.exe\" /s \"" + dll32 + L"\"";
        if (RunHiddenProcess(reg32Cmd, exitCode) && exitCode == 0) {
            AppendLog(hwndLog, L"已注册 32 位输入法：EBFIME32.dll");
        } else {
            AppendLog(hwndLog, L"[警告] 注册 32 位 EBFIME32.dll 返回码：" + std::to_wstring(exitCode));
        }
    }

    // Write Windows Uninstall entry
    if (WriteUninstallEntry(installDir)) {
        AppendLog(hwndLog, L"已写入系统「应用和功能」卸载信息。");
    } else {
        AppendLog(hwndLog, L"[警告] 写入卸载注册表项失败。");
    }

    AppendLog(hwndLog, L"安装完成！可使用 Win + Space 切换到「超强两笔输入法」。");
    MessageBoxW(hwndOwner,
                L"安装成功！\n\n请按 Win + Space 切换到「超强两笔输入法」。\n"
                L"提示：Shift 切换中/英，Shift + Space 切换全角/半角文字，Ctrl + . 切换全角/半角标点，` 进入全拼模式。",
                kAppName, MB_ICONINFORMATION | MB_OK);
    return true;
}

bool DoUninstall(const std::wstring& fallbackDir, HWND hwndOwner, HWND hwndLog) {
    std::wstring dir = ReadInstalledDir();
    if (dir.empty()) {
        dir = TrimBackslash(fallbackDir);
    }
    if (dir.empty()) {
        MessageBoxW(hwndOwner, L"未找到已安装目录。", kAppName, MB_ICONWARNING | MB_OK);
        return false;
    }

    AppendLog(hwndLog, L"开始卸载：" + dir);

    DWORD exitCode = 0;
    const std::wstring sys64 = GetSystemDirPath(false);
    const std::wstring dll64 = dir + L"\\EBFIME64.dll";
    if (GetFileAttributesW(dll64.c_str()) != INVALID_FILE_ATTRIBUTES) {
        const std::wstring cmd = L"\"" + sys64 + L"\\regsvr32.exe\" /u /s \"" + dll64 + L"\"";
        RunHiddenProcess(cmd, exitCode);
        AppendLog(hwndLog, L"已反注册 64 位 EBFIME64.dll（返回码 " + std::to_wstring(exitCode) + L"）");
    }

    const std::wstring sys32 = GetSystemDirPath(true);
    const std::wstring dll32 = dir + L"\\EBFIME32.dll";
    if (!sys32.empty() && GetFileAttributesW(dll32.c_str()) != INVALID_FILE_ATTRIBUTES) {
        const std::wstring cmd = L"\"" + sys32 + L"\\regsvr32.exe\" /u /s \"" + dll32 + L"\"";
        RunHiddenProcess(cmd, exitCode);
        AppendLog(hwndLog, L"已反注册 32 位 EBFIME32.dll（返回码 " + std::to_wstring(exitCode) + L"）");
    }

    RegDeleteKeyExW(HKEY_LOCAL_MACHINE, kUninstallKey, KEY_WOW64_64KEY, 0);
    AppendLog(hwndLog, L"已移除系统卸载注册表项。");

    static const wchar_t* const kFilesToDelete[] = {
        L"cqlb.mb",
        L"quanpin.mb",
        L"punct.mb",
        L"EBFIME64.dll",
        L"EBFIME32.dll",
        kUninstallExeName,
    };

    bool needsReboot = false;
    for (const wchar_t* name : kFilesToDelete) {
        const std::wstring file = dir + L"\\" + name;
        if (GetFileAttributesW(file.c_str()) == INVALID_FILE_ATTRIBUTES) {
            continue;
        }
        if (DeleteFileW(file.c_str())) {
            AppendLog(hwndLog, L"已删除：" + std::wstring(name));
        } else {
            MoveFileExW(file.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
            needsReboot = true;
            AppendLog(hwndLog, L"文件正在被占用，已标记重启后删除：" + std::wstring(name));
        }
    }

    if (!RemoveDirectoryW(dir.c_str())) {
        const DWORD err = GetLastError();
        if (err != ERROR_FILE_NOT_FOUND && err != ERROR_PATH_NOT_FOUND) {
            MoveFileExW(dir.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
            needsReboot = true;
        }
    } else {
        AppendLog(hwndLog, L"已删除安装目录：" + dir);
    }

    if (needsReboot) {
        AppendLog(hwndLog, L"卸载完成。部分正在使用的 DLL 将在重启电脑后自动清理。");
        MessageBoxW(hwndOwner,
                    L"卸载已完成！\n\n部分输入法 DLL 正被运行中的程序占用，将在下次重启电脑后自动删除。",
                    kAppName, MB_ICONINFORMATION | MB_OK);
    } else {
        AppendLog(hwndLog, L"卸载完成，所有文件已清理。");
        MessageBoxW(hwndOwner, L"卸载完成！", kAppName, MB_ICONINFORMATION | MB_OK);
    }
    return true;
}

void CreateControls(HWND hwnd) {
    HDC hdc = GetDC(hwnd);
    g_app.dpi = hdc ? GetDeviceCaps(hdc, LOGPIXELSY) : 96;
    if (hdc) ReleaseDC(hwnd, hdc);

    g_app.font = CreateFontW(-MulDiv(9, g_app.dpi, 72), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                             DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");
    g_app.titleFont = CreateFontW(-MulDiv(13, g_app.dpi, 72), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                  DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei UI");

    auto setFont = [](HWND h, HFONT f) {
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
    };

    HWND hIconCtrl = CreateWindowExW(0, L"STATIC", nullptr,
                                     WS_CHILD | WS_VISIBLE | SS_ICON | SS_REALSIZECONTROL,
                                     Scale(20), Scale(16), Scale(28), Scale(28),
                                     hwnd, reinterpret_cast<HMENU>(IDC_STATIC_ICON), nullptr, nullptr);
    g_app.headerIcon = static_cast<HICON>(LoadImageW(
        GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_SETUP_ICON),
        IMAGE_ICON, Scale(28), Scale(28), LR_DEFAULTCOLOR));
    if (g_app.headerIcon) {
        SendMessageW(hIconCtrl, STM_SETICON, reinterpret_cast<WPARAM>(g_app.headerIcon), 0);
    }

    HWND hTitle = CreateWindowExW(0, L"STATIC", L"超强两笔输入法 安装 / 卸载程序",
                                  WS_CHILD | WS_VISIBLE,
                                  Scale(56), Scale(18), Scale(444), Scale(28),
                                  hwnd, reinterpret_cast<HMENU>(IDC_STATIC_TITLE), nullptr, nullptr);
    setFont(hTitle, g_app.titleFont);

    g_app.hwndStatus = CreateWindowExW(0, L"STATIC", L"当前状态：检测中...",
                                       WS_CHILD | WS_VISIBLE | SS_PATHELLIPSIS,
                                       Scale(20), Scale(48), Scale(480), Scale(22),
                                       hwnd, reinterpret_cast<HMENU>(IDC_STATIC_STATUS), nullptr, nullptr);
    setFont(g_app.hwndStatus, g_app.font);

    HWND hDirLabel = CreateWindowExW(0, L"STATIC", L"安装目录：",
                                     WS_CHILD | WS_VISIBLE,
                                     Scale(20), Scale(82), Scale(74), Scale(22),
                                     hwnd, reinterpret_cast<HMENU>(IDC_STATIC_DIR), nullptr, nullptr);
    setFont(hDirLabel, g_app.font);

    const std::wstring existing = ReadInstalledDir();
    const std::wstring initDir = existing.empty() ? kDefaultInstallDir : existing;

    g_app.hwndEditDir = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", initDir.c_str(),
                                        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                        Scale(94), Scale(79), Scale(318), Scale(26),
                                        hwnd, reinterpret_cast<HMENU>(IDC_EDIT_DIR), nullptr, nullptr);
    setFont(g_app.hwndEditDir, g_app.font);

    g_app.hwndBrowse = CreateWindowExW(0, L"BUTTON", L"浏览...",
                                       WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                       Scale(420), Scale(78), Scale(80), Scale(28),
                                       hwnd, reinterpret_cast<HMENU>(IDC_BTN_BROWSE), nullptr, nullptr);
    setFont(g_app.hwndBrowse, g_app.font);

    g_app.hwndLog = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"",
                                    WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_AUTOVSCROLL |
                                    ES_READONLY | WS_VSCROLL,
                                    Scale(20), Scale(118), Scale(480), Scale(168),
                                    hwnd, reinterpret_cast<HMENU>(IDC_EDIT_LOG), nullptr, nullptr);
    setFont(g_app.hwndLog, g_app.font);

    g_app.hwndUninstall = CreateWindowExW(0, L"BUTTON", L"卸载",
                                          WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
                                          Scale(20), Scale(300), Scale(88), Scale(32),
                                          hwnd, reinterpret_cast<HMENU>(IDC_BTN_UNINSTALL), nullptr, nullptr);
    setFont(g_app.hwndUninstall, g_app.font);

    g_app.hwndInstall = CreateWindowExW(0, L"BUTTON", L"安装 / 更新",
                                        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
                                        Scale(306), Scale(300), Scale(100), Scale(32),
                                        hwnd, reinterpret_cast<HMENU>(IDC_BTN_INSTALL), nullptr, nullptr);
    setFont(g_app.hwndInstall, g_app.font);

    g_app.hwndClose = CreateWindowExW(0, L"BUTTON", L"关闭",
                                      WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                                      Scale(414), Scale(300), Scale(86), Scale(32),
                                      hwnd, reinterpret_cast<HMENU>(IDC_BTN_CLOSE), nullptr, nullptr);
    setFont(g_app.hwndClose, g_app.font);

    RefreshStatus();
    AppendLog(g_app.hwndLog, L"就绪。本安装程序内嵌 EBFIME64.dll、EBFIME32.dll 及全部 .mb 码表。");
    AppendLog(g_app.hwndLog, L"请选择安装目录后点击「安装 / 更新」。");
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        g_app.hwnd = hwnd;
        CreateControls(hwnd);
        return 0;

    case WM_CTLCOLORSTATIC: {
        HDC hdc = reinterpret_cast<HDC>(wParam);
        SetBkMode(hdc, TRANSPARENT);
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
    }

    case WM_DRAWITEM: {
        auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
        if (dis && dis->CtlID == IDC_BTN_UNINSTALL) {
            const bool disabled = (dis->itemState & ODS_DISABLED) != 0;
            const bool pressed = (dis->itemState & ODS_SELECTED) != 0;
            const bool focused = (dis->itemState & ODS_FOCUS) != 0;

            const COLORREF fillColor = disabled ? RGB(214, 184, 184)
                                     : pressed  ? RGB(172, 28, 28)
                                                : RGB(212, 46, 46);
            const COLORREF borderColor = disabled ? RGB(190, 160, 160)
                                       : pressed  ? RGB(135, 20, 20)
                                                  : RGB(176, 32, 32);
            const COLORREF textColor = disabled ? RGB(245, 245, 245) : RGB(255, 255, 255);

            HDC hdc = dis->hDC;
            RECT rc = dis->rcItem;

            // Clear background corners outside RoundRect
            FillRect(hdc, &rc, GetSysColorBrush(COLOR_WINDOW));

            HBRUSH hBrush = CreateSolidBrush(fillColor);
            HPEN hPen = CreatePen(PS_SOLID, 1, borderColor);
            HBRUSH oldBrush = static_cast<HBRUSH>(SelectObject(hdc, hBrush));
            HPEN oldPen = static_cast<HPEN>(SelectObject(hdc, hPen));

            const int radius = Scale(4);
            RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, radius, radius);

            SelectObject(hdc, oldBrush);
            SelectObject(hdc, oldPen);
            DeleteObject(hBrush);
            DeleteObject(hPen);

            HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, g_app.font));
            SetBkMode(hdc, TRANSPARENT);
            SetTextColor(hdc, textColor);
            DrawTextW(hdc, L"卸载", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            SelectObject(hdc, oldFont);

            if (focused && !disabled) {
                RECT focusRc = rc;
                InflateRect(&focusRc, -Scale(3), -Scale(3));
                DrawFocusRect(hdc, &focusRc);
            }
            return TRUE;
        }
        break;
    }

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDC_BTN_BROWSE: {
            wchar_t curDir[MAX_PATH * 2]{};
            GetWindowTextW(g_app.hwndEditDir, curDir, static_cast<int>(sizeof(curDir) / sizeof(curDir[0])));
            const std::wstring picked = PickFolder(hwnd, curDir);
            if (!picked.empty()) {
                SetWindowTextW(g_app.hwndEditDir, picked.c_str());
            }
            return 0;
        }

        case IDC_BTN_INSTALL: {
            wchar_t dirBuf[MAX_PATH * 2]{};
            GetWindowTextW(g_app.hwndEditDir, dirBuf, static_cast<int>(sizeof(dirBuf) / sizeof(dirBuf[0])));
            EnableWindow(g_app.hwndInstall, FALSE);
            EnableWindow(g_app.hwndUninstall, FALSE);
            DoInstall(dirBuf, hwnd, g_app.hwndLog);
            EnableWindow(g_app.hwndInstall, TRUE);
            RefreshStatus();
            return 0;
        }

        case IDC_BTN_UNINSTALL: {
            const int ans = MessageBoxW(hwnd,
                                        L"确定要卸载「超强两笔输入法」吗？",
                                        kAppName, MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2);
            if (ans == IDYES) {
                wchar_t dirBuf[MAX_PATH * 2]{};
                GetWindowTextW(g_app.hwndEditDir, dirBuf, static_cast<int>(sizeof(dirBuf) / sizeof(dirBuf[0])));
                EnableWindow(g_app.hwndInstall, FALSE);
                EnableWindow(g_app.hwndUninstall, FALSE);
                DoUninstall(dirBuf, hwnd, g_app.hwndLog);
                EnableWindow(g_app.hwndInstall, TRUE);
                RefreshStatus();
            }
            return 0;
        }

        case IDC_BTN_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        }
        break;

    case WM_DESTROY:
        if (g_app.headerIcon) { DestroyIcon(g_app.headerIcon); g_app.headerIcon = nullptr; }
        if (g_app.font) DeleteObject(g_app.font);
        if (g_app.titleFont) DeleteObject(g_app.titleFont);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR lpCmdLine, int nCmdShow) {
    // Enable Per-Monitor DPI awareness if available
    using SetDpiFn = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    if (HMODULE user32 = GetModuleHandleW(L"user32.dll")) {
        auto fn = reinterpret_cast<SetDpiFn>(GetProcAddress(user32, "SetProcessDpiAwarenessContext"));
        if (fn) {
            fn(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        }
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    InitCommonControls();

    // Direct uninstall flow when launched from Windows Settings -> Apps -> Uninstall
    if (lpCmdLine && wcsstr(lpCmdLine, L"--uninstall") != nullptr) {
        const int ans = MessageBoxW(nullptr,
                                    L"确定要卸载「超强两笔输入法」吗？",
                                    kAppName, MB_ICONQUESTION | MB_YESNO | MB_DEFBUTTON2);
        if (ans == IDYES) {
            DoUninstall(ReadInstalledDir(), nullptr, nullptr);
        }
        CoUninitialize();
        return 0;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_SETUP_ICON));
    wc.hIconSm = static_cast<HICON>(LoadImageW(
        hInstance, MAKEINTRESOURCEW(IDI_SETUP_ICON),
        IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR | LR_SHARED));
    wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    wc.lpszClassName = kWndClass;
    RegisterClassExW(&wc);

    HDC screenDC = GetDC(nullptr);
    g_app.dpi = screenDC ? GetDeviceCaps(screenDC, LOGPIXELSY) : 96;
    if (screenDC) ReleaseDC(nullptr, screenDC);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc{0, 0, Scale(520), Scale(350)};
    AdjustWindowRect(&rc, style, FALSE);
    const int winW = rc.right - rc.left;
    const int winH = rc.bottom - rc.top;
    const int posX = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    const int posY = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;

    HWND hwnd = CreateWindowExW(0, kWndClass, L"超强两笔输入法 安装程序",
                                style, posX, posY, winW, winH,
                                nullptr, nullptr, hInstance, nullptr);
    if (!hwnd) {
        CoUninitialize();
        return 1;
    }

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    CoUninitialize();
    return static_cast<int>(msg.wParam);
}
