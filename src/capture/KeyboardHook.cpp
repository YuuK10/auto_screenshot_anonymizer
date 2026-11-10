// installHotkeys / uninstallHotkeys: a WH_KEYBOARD_LL hook on the GUI thread.
// The hook procedure only matches the event and posts a queued call: Windows silently removes
// low-level hooks that exceed LowLevelHooksTimeout, so no real work is done inside it.
#include "CaptureApi.h"
#include "HotkeyMatcher.h"

#include <QCoreApplication>
#include <QMetaObject>
#include <QStringList>

#include <windows.h>

namespace aa {
namespace {

HHOOK g_hook = nullptr;
capture::HotkeyMatcher g_matcher;
std::function<void(CaptureMode)> g_onHotkey;
// Incremented by every install/uninstall: a hotkey posted under an older generation is dropped,
// so nothing fires after uninstallHotkeys() or with stale bindings.
unsigned g_generation = 0;

bool isDown(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

unsigned currentModifiers() {
    unsigned m = capture::ModNone;
    if (isDown(VK_CONTROL)) m |= capture::ModCtrl;
    if (isDown(VK_SHIFT)) m |= capture::ModShift;
    if (isDown(VK_MENU)) m |= capture::ModAlt;
    if (isDown(VK_LWIN) || isDown(VK_RWIN)) m |= capture::ModWin;
    return m;
}

LRESULT CALLBACK hookProc(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION) {
        const auto* k = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        capture::HotkeyDecision d;
        if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)
            d = g_matcher.keyDown(k->vkCode, currentModifiers());
        else if (wParam == WM_KEYUP || wParam == WM_SYSKEYUP)
            d = g_matcher.keyUp(k->vkCode);
        if (d.trigger && g_onHotkey && qApp) {
            const CaptureMode mode = *d.trigger;
            const unsigned generation = g_generation;
            QMetaObject::invokeMethod(
                qApp,
                [mode, generation] {
                    if (generation == g_generation && g_onHotkey) g_onHotkey(mode);
                },
                Qt::QueuedConnection);
        }
        if (d.swallow) return 1;
    }
    return CallNextHookEx(g_hook, code, wParam, lParam);
}

}  // namespace

bool installHotkeys(const HotkeyBindings& bindings, std::function<void(CaptureMode)> onHotkey,
                    QString* error) {
    QList<capture::HotkeyMatcher::Binding> list;
    QStringList problems;
    const std::pair<const QString*, CaptureMode> entries[] = {
        {&bindings.region, CaptureMode::Region},
        {&bindings.fullScreen, CaptureMode::FullScreen},
        {&bindings.allMonitors, CaptureMode::AllMonitors},
    };
    for (const auto& [text, mode] : entries) {
        if (text->trimmed().isEmpty()) continue;  // disabled
        QString why;
        if (const auto hk = capture::parseHotkey(*text, &why)) {
            bool duplicate = false;
            for (const auto& b : list) duplicate = duplicate || b.key == *hk;
            if (duplicate) problems << QStringLiteral("\"%1\" is bound twice.").arg(*text);
            else list.append({*hk, mode});
        } else {
            problems << why;
        }
    }

    if (list.isEmpty()) {
        uninstallHotkeys();
        if (error) *error = problems.join(QLatin1Char(' '));
        return problems.isEmpty();
    }

    ++g_generation;
    g_matcher.setBindings(list);
    g_onHotkey = std::move(onHotkey);
    if (!g_hook) {
        g_hook = SetWindowsHookExW(WH_KEYBOARD_LL, hookProc, GetModuleHandleW(nullptr), 0);
        if (!g_hook) {
            problems << QStringLiteral("SetWindowsHookEx failed (error %1).").arg(GetLastError());
        }
    }

    if (error) *error = problems.join(QLatin1Char(' '));
    return problems.isEmpty();
}

void uninstallHotkeys() {
    if (g_hook) {
        UnhookWindowsHookEx(g_hook);
        g_hook = nullptr;
    }
    ++g_generation;
    g_matcher.setBindings({});
    g_onHotkey = nullptr;
}

}  // namespace aa
