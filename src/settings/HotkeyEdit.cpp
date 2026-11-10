#include "HotkeyEdit.h"

#include <QKeyEvent>
#include <QKeySequence>
#include <QMetaObject>
#include <QPointer>

#include <windows.h>

namespace aa::settings {

namespace {

HHOOK g_hook = nullptr;
QPointer<HotkeyEdit> g_target;

Qt::KeyboardModifiers asyncModifiers() {
    Qt::KeyboardModifiers m;
    if (GetAsyncKeyState(VK_CONTROL) & 0x8000) m |= Qt::ControlModifier;
    if (GetAsyncKeyState(VK_SHIFT) & 0x8000) m |= Qt::ShiftModifier;
    if (GetAsyncKeyState(VK_MENU) & 0x8000) m |= Qt::AltModifier;
    if ((GetAsyncKeyState(VK_LWIN) & 0x8000) || (GetAsyncKeyState(VK_RWIN) & 0x8000)) m |= Qt::MetaModifier;
    return m;
}

LRESULT CALLBACK keyboardProc(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION && g_target) {
        const auto* info = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        if (info->vkCode == VK_SNAPSHOT) {
            if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN) {
                const Qt::KeyboardModifiers mods = asyncModifiers();
                QPointer<HotkeyEdit> target = g_target;
                // The hook runs on the GUI thread, but leave the hook procedure quickly.
                QMetaObject::invokeMethod(
                    target.data(), [target, mods] { if (target) target->recordKey(Qt::Key_Print, mods); },
                    Qt::QueuedConnection);
            }
            return 1;  // swallow: neither the app hotkey hook nor Windows sees it
        }
    }
    return CallNextHookEx(g_hook, code, wParam, lParam);
}

bool isModifierKey(int key) {
    return key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt || key == Qt::Key_Meta ||
           key == Qt::Key_AltGr || key == Qt::Key_Super_L || key == Qt::Key_Super_R;
}

QString modifierText(Qt::KeyboardModifiers mods) {
    QString out;
    if (mods & Qt::ControlModifier) out += QStringLiteral("Ctrl+");
    if (mods & Qt::AltModifier) out += QStringLiteral("Alt+");
    if (mods & Qt::ShiftModifier) out += QStringLiteral("Shift+");
    if (mods & Qt::MetaModifier) out += QStringLiteral("Meta+");
    return out;
}

}  // namespace

HotkeyEdit::HotkeyEdit(QWidget* parent) : QLineEdit(parent) {
    setReadOnly(true);  // text comes from key presses only
    setPlaceholderText(QStringLiteral("Click and press a key (none = disabled)"));
}

HotkeyEdit::~HotkeyEdit() {
    if (g_target == this) removeHook();
}

void HotkeyEdit::setSequence(const QString& portableText) {
    const QString normalized =
        portableText.isEmpty()
            ? QString()
            : QKeySequence::fromString(portableText, QKeySequence::PortableText).toString(QKeySequence::PortableText);
    const bool changed = normalized != sequence_;
    sequence_ = normalized;
    showSequence();
    if (changed) emit sequenceChanged(sequence_);
}

void HotkeyEdit::recordKey(int key, Qt::KeyboardModifiers modifiers) {
    modifiers &= (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier);
    setSequence(QKeySequence(QKeyCombination(modifiers, static_cast<Qt::Key>(key)))
                    .toString(QKeySequence::PortableText));
}

void HotkeyEdit::showSequence() { setText(sequence_); }

void HotkeyEdit::keyPressEvent(QKeyEvent* event) {
    const int key = event->key();
    if (key == 0 || key == Qt::Key_unknown) return;
    if (isModifierKey(key)) {
        setText(modifierText(event->modifiers()));  // live feedback while holding modifiers
        return;
    }
    if (event->modifiers() == Qt::NoModifier &&
        (key == Qt::Key_Backspace || key == Qt::Key_Delete || key == Qt::Key_Escape)) {
        if (key == Qt::Key_Escape) showSequence();
        else clearSequence();
        return;
    }
    recordKey(key, event->modifiers());
}

void HotkeyEdit::keyReleaseEvent(QKeyEvent* event) {
    // Fallback when the hook is not installed: Windows delivers PrintScreen as a release only.
    if (event->key() == Qt::Key_Print) {
        recordKey(Qt::Key_Print, event->modifiers());
        return;
    }
    if (isModifierKey(event->key())) showSequence();
}

void HotkeyEdit::focusInEvent(QFocusEvent* event) {
    QLineEdit::focusInEvent(event);
    installHook();
}

void HotkeyEdit::focusOutEvent(QFocusEvent* event) {
    removeHook();
    showSequence();
    QLineEdit::focusOutEvent(event);
}

void HotkeyEdit::hideEvent(QHideEvent* event) {
    removeHook();
    QLineEdit::hideEvent(event);
}

void HotkeyEdit::installHook() {
    g_target = this;
    if (!g_hook) g_hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboardProc, GetModuleHandleW(nullptr), 0);
}

void HotkeyEdit::removeHook() {
    if (g_target == this) g_target = nullptr;
    if (!g_target && g_hook) {
        UnhookWindowsHookEx(g_hook);
        g_hook = nullptr;
    }
}

}  // namespace aa::settings
