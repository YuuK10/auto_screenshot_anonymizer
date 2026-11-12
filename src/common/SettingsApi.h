#pragma once
// Settings dialog. Declared here, implemented by the settings module (src/settings, agent E).
// FROZEN CONTRACT (M0): only the orchestrator changes this file.
// Changed 2026-11-12: the dialog is non-modal (docs/PLAN.md §3.14). An application-modal dialog
// blocked the capture overlay and the editors while it was open.

#include "AppSettings.h"

#include <functional>

namespace aa {

// Shows the settings window (tabs: General, Hotkeys, Output, Editor, Detection) and returns at
// once. The window is NOT modal: captures, editors and the tray keep working while it is open.
// Only one settings window exists: if it is already open, it is brought to the front and
// `settings` / `onAccepted` of this call are ignored.
// On OK: saves the edited copy of `settings` (AppSettings::save()) and calls `onAccepted` with
// it on the GUI thread; the caller applies side effects (hotkeys, start with Windows).
// On Cancel / close: nothing is saved and `onAccepted` is not called.
void showSettingsDialog(const AppSettings& settings, std::function<void(const AppSettings&)> onAccepted);

}  // namespace aa
