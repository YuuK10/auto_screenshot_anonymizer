#pragma once
// Hotkey parsing and matching, kept separate from the Windows hook so it can be unit tested.

#include "CaptureApi.h"

#include <QList>
#include <QString>

#include <optional>

namespace aa::capture {

// Modifier flags of a hotkey (Windows key = Qt's Meta modifier).
enum HotkeyModifier : unsigned {
    ModNone = 0,
    ModCtrl = 1u << 0,
    ModShift = 1u << 1,
    ModAlt = 1u << 2,
    ModWin = 1u << 3,
};

struct Hotkey {
    unsigned vk = 0;         // Windows virtual-key code (never a modifier key)
    unsigned modifiers = 0;  // HotkeyModifier flags, matched exactly
    bool operator==(const Hotkey&) const = default;
};

// Parses QKeySequence portable text ("Print", "Ctrl+Print", "Ctrl+Alt+F5", "Shift+A").
// Returns std::nullopt and sets `error` when the text is not a single key with optional
// modifiers, or uses a key without a virtual-key equivalent. Empty text is not valid here:
// callers treat an empty binding as "disabled" before parsing.
std::optional<Hotkey> parseHotkey(const QString& text, QString* error = nullptr);

// Maps a Qt key code to a Windows virtual-key code, or 0 if there is none.
unsigned qtKeyToVirtualKey(int qtKey);

// What the hook must do with one keyboard event.
struct HotkeyDecision {
    bool swallow = false;                // return 1 from the hook
    std::optional<CaptureMode> trigger;  // hotkey to fire (only on the first key-down)
};

// Matches keyboard events against the configured hotkeys. Not thread safe: used only on the
// GUI thread, from the hook procedure.
class HotkeyMatcher {
public:
    struct Binding {
        Hotkey key;
        CaptureMode mode;
    };

    void setBindings(const QList<Binding>& bindings);
    const QList<Binding>& bindings() const { return bindings_; }

    // `vk` is the event's virtual-key code, `modifiers` the modifier keys held at that time.
    HotkeyDecision keyDown(unsigned vk, unsigned modifiers);
    HotkeyDecision keyUp(unsigned vk);

private:
    QList<Binding> bindings_;
    QList<unsigned> held_;  // keys whose key-down was swallowed and whose key-up is pending
};

}  // namespace aa::capture
