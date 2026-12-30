#pragma once

#include <windows.h>

namespace ebf {

inline constexpr wchar_t kConfigWndClass[] = L"EBFIMEConfigWindow";

// Opens the modal native Win32 settings dialog for 超强两笔输入法.
// Returns true if the user saved changes, false if cancelled.
bool ShowConfigDialog(HWND hwndParent);

} // namespace ebf
