#include "HotkeyMatcher.h"

#include <QKeySequence>

#include <windows.h>

namespace aa::capture {

unsigned qtKeyToVirtualKey(int k) {
    if (k >= Qt::Key_A && k <= Qt::Key_Z) return 'A' + (k - Qt::Key_A);
    if (k >= Qt::Key_0 && k <= Qt::Key_9) return '0' + (k - Qt::Key_0);
    if (k >= Qt::Key_F1 && k <= Qt::Key_F24) return VK_F1 + (k - Qt::Key_F1);
    switch (k) {
    case Qt::Key_Print: return VK_SNAPSHOT;
    case Qt::Key_Pause: return VK_PAUSE;
    case Qt::Key_ScrollLock: return VK_SCROLL;
    case Qt::Key_Insert: return VK_INSERT;
    case Qt::Key_Delete: return VK_DELETE;
    case Qt::Key_Home: return VK_HOME;
    case Qt::Key_End: return VK_END;
    case Qt::Key_PageUp: return VK_PRIOR;
    case Qt::Key_PageDown: return VK_NEXT;
    case Qt::Key_Left: return VK_LEFT;
    case Qt::Key_Right: return VK_RIGHT;
    case Qt::Key_Up: return VK_UP;
    case Qt::Key_Down: return VK_DOWN;
    case Qt::Key_Space: return VK_SPACE;
    case Qt::Key_Escape: return VK_ESCAPE;
    case Qt::Key_Tab: return VK_TAB;
    case Qt::Key_Backspace: return VK_BACK;
    case Qt::Key_Return:
    case Qt::Key_Enter: return VK_RETURN;
    case Qt::Key_NumLock: return VK_NUMLOCK;
    case Qt::Key_CapsLock: return VK_CAPITAL;
    case Qt::Key_Menu: return VK_APPS;
    case Qt::Key_Plus: return VK_OEM_PLUS;
    case Qt::Key_Minus: return VK_OEM_MINUS;
    case Qt::Key_Comma: return VK_OEM_COMMA;
    case Qt::Key_Period: return VK_OEM_PERIOD;
    default: return 0;
    }
}

std::optional<Hotkey> parseHotkey(const QString& text, QString* error) {
    auto fail = [&](const QString& msg) -> std::optional<Hotkey> {
        if (error) *error = msg;
        return std::nullopt;
    };
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) return fail(QStringLiteral("Empty key sequence."));
    const QKeySequence seq = QKeySequence::fromString(trimmed, QKeySequence::PortableText);
    if (seq.count() != 1 || seq[0].key() == Qt::Key_unknown)
        return fail(QStringLiteral("\"%1\" is not a valid single key combination.").arg(trimmed));

    const QKeyCombination combo = seq[0];
    const unsigned vk = qtKeyToVirtualKey(combo.key());
    if (vk == 0) return fail(QStringLiteral("Key \"%1\" cannot be used as a global hotkey.").arg(trimmed));

    Hotkey hk;
    hk.vk = vk;
    const Qt::KeyboardModifiers m = combo.keyboardModifiers();
    if (m & Qt::ControlModifier) hk.modifiers |= ModCtrl;
    if (m & Qt::ShiftModifier) hk.modifiers |= ModShift;
    if (m & Qt::AltModifier) hk.modifiers |= ModAlt;
    if (m & Qt::MetaModifier) hk.modifiers |= ModWin;
    return hk;
}

void HotkeyMatcher::setBindings(const QList<Binding>& bindings) {
    bindings_ = bindings;
    held_.clear();
}

HotkeyDecision HotkeyMatcher::keyDown(unsigned vk, unsigned modifiers) {
    HotkeyDecision d;
    if (held_.contains(vk)) {  // auto-repeat of a hotkey that already fired
        d.swallow = true;
        return d;
    }
    for (const Binding& b : bindings_) {
        if (b.key.vk == vk && b.key.modifiers == modifiers) {
            held_.append(vk);
            d.swallow = true;
            d.trigger = b.mode;
            return d;
        }
    }
    return d;
}

HotkeyDecision HotkeyMatcher::keyUp(unsigned vk) {
    HotkeyDecision d;
    d.swallow = held_.removeOne(vk);
    return d;
}

}  // namespace aa::capture
