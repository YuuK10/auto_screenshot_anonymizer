#pragma once
// Screen capture and global hotkeys. Declared here, implemented by the capture module
// (src/capture, agent A).
// FROZEN CONTRACT (M0): only the orchestrator changes this file.

#include <QImage>
#include <QString>

#include <functional>

namespace aa {

enum class CaptureMode {
    Region,       // overlay: drag a region, or click a snapped window/control; Esc cancels
    FullScreen,   // the monitor under the cursor, no overlay
    AllMonitors,  // the whole virtual desktop, no overlay
};

struct CaptureOptions {
    bool showMagnifier = true;        // AppSettings::showMagnifier
    bool arrowKeysMoveCursor = true;  // AppSettings::arrowKeysMoveCursor
};

// Starts a capture. Returns immediately; `onCaptured` is called later on the GUI thread with
// the image in physical pixels, or never if the user cancels. Ignored if a capture is
// already in progress.
void startCapture(CaptureMode mode, const CaptureOptions& options,
                  std::function<void(const QImage&)> onCaptured);

// Global hotkeys through a low-level keyboard hook (WH_KEYBOARD_LL) that swallows the
// configured key combinations (e.g. PrintScreen, so the Windows Snipping Tool does not open).
// Key sequences use QKeySequence portable text ("Print", "Ctrl+Print", ...); an empty string
// disables that hotkey. Calling it again replaces the previous bindings.
struct HotkeyBindings {
    QString region;
    QString fullScreen;
    QString allMonitors;
};
bool installHotkeys(const HotkeyBindings& bindings, std::function<void(CaptureMode)> onHotkey,
                    QString* error = nullptr);
void uninstallHotkeys();

}  // namespace aa
