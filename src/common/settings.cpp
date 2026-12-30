#include "common/settings.h"

#include <windows.h>

#include <algorithm>

namespace ebf {

namespace {

bool ReadDword(HKEY hKey, const wchar_t* name, DWORD& outVal) {
    DWORD type = 0;
    DWORD data = 0;
    DWORD size = sizeof(data);
    if (RegQueryValueExW(hKey, name, nullptr, &type, reinterpret_cast<BYTE*>(&data), &size) == ERROR_SUCCESS &&
        type == REG_DWORD) {
        outVal = data;
        return true;
    }
    return false;
}

void WriteDword(HKEY hKey, const wchar_t* name, DWORD val) {
    RegSetValueExW(hKey, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(val));
}

} // namespace

EbfSettings LoadSettings(const wchar_t* subKey) {
    EbfSettings s;
    if (!subKey || !*subKey) {
        return s;
    }

    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return s;
    }

    DWORD val = 0;
    if (ReadDword(hKey, L"DefaultEnglish", val))        s.defaultEnglish = (val != 0);
    if (ReadDword(hKey, L"DefaultFullWidthPunct", val)) s.defaultFullWidthPunct = (val != 0);
    if (ReadDword(hKey, L"DefaultFullWidthChar", val))  s.defaultFullWidthChar = (val != 0);
    if (ReadDword(hKey, L"AutoCommitUnique", val))      s.autoCommitUnique = (val != 0);
    if (ReadDword(hKey, L"PageSize", val)) {
        s.pageSize = std::clamp<uint32_t>(val, 5, 9);
    }
    if (ReadDword(hKey, L"ConfigVersion", val))         s.configVersion = val;

    RegCloseKey(hKey);
    return s;
}

bool SaveSettings(const EbfSettings& settings, const wchar_t* subKey) {
    if (!subKey || !*subKey) {
        return false;
    }

    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subKey, 0, nullptr, REG_OPTION_NON_VOLATILE,
                        KEY_READ | KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }

    DWORD version = 0;
    ReadDword(hKey, L"ConfigVersion", version);
    ++version;

    const DWORD pageSize = std::clamp<uint32_t>(settings.pageSize, 5, 9);
    WriteDword(hKey, L"DefaultEnglish", settings.defaultEnglish ? 1 : 0);
    WriteDword(hKey, L"DefaultFullWidthPunct", settings.defaultFullWidthPunct ? 1 : 0);
    WriteDword(hKey, L"DefaultFullWidthChar", settings.defaultFullWidthChar ? 1 : 0);
    WriteDword(hKey, L"AutoCommitUnique", settings.autoCommitUnique ? 1 : 0);
    WriteDword(hKey, L"PageSize", pageSize);
    WriteDword(hKey, L"ConfigVersion", version);

    RegCloseKey(hKey);
    return true;
}

} // namespace ebf
