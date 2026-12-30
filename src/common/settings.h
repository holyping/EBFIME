#pragma once

#include <cstdint>

namespace ebf {

constexpr wchar_t kDefaultSettingsSubKey[] = L"Software\\EBFIME";

struct EbfSettings {
    bool defaultEnglish = false;
    bool defaultFullWidthPunct = true;
    bool defaultFullWidthChar = false;
    bool autoCommitUnique = true;
    uint32_t pageSize = 9;
    uint32_t configVersion = 0;
};

EbfSettings LoadSettings(const wchar_t* subKey = kDefaultSettingsSubKey);
bool SaveSettings(const EbfSettings& settings, const wchar_t* subKey = kDefaultSettingsSubKey);

} // namespace ebf
