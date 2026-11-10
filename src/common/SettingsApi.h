#pragma once
// Settings dialog. Declared here, implemented by the settings module (src/settings, agent E).
// FROZEN CONTRACT (M0): only the orchestrator changes this file.

#include "AppSettings.h"

class QWidget;

namespace aa {

// Modal settings dialog (tabs: General, Hotkeys, Output, Editor, Detection).
// On OK: writes the new values into `settings`, calls settings.save() and returns true.
// On Cancel: leaves `settings` unchanged and returns false.
// The caller applies side effects (hotkeys, start with Windows).
bool openSettingsDialog(QWidget* parent, AppSettings& settings);

}  // namespace aa
