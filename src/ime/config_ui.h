#pragma once

#include <windows.h>

namespace ebf {

// Opens the modal native Win32 settings dialog for 超强两笔输入法.
// Returns true if the user saved changes, false if cancelled.
bool ShowConfigDialog(HWND hwndParent);

} // namespace ebf
