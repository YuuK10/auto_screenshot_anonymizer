#pragma once

namespace aa {

// Adds or removes the HKCU\Software\Microsoft\Windows\CurrentVersion\Run value
// "AutoAnonymizer" pointing to the current executable (quoted path).
void setStartWithWindows(bool enabled);
bool isStartWithWindowsEnabled();

}  // namespace aa
