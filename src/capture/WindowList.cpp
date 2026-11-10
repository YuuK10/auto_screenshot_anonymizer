#include "WindowList.h"

#include <windows.h>
#include <dwmapi.h>

namespace aa::capture {
namespace {

QRect toQRect(const RECT& r) { return QRect(r.left, r.top, r.right - r.left, r.bottom - r.top); }

struct EnumState {
    QList<SnapWindow>* out;
    DWORD ownPid;
    int topLevel;
    HWND topHwnd;
    QRect topRect;  // DWM frame bounds of the current top-level window
    int children;   // child windows added so far, all top-levels together
};

bool isCloaked(HWND hwnd) {
    DWORD cloaked = 0;
    return SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked;
}

BOOL CALLBACK childProc(HWND hwnd, LPARAM data) {
    auto* s = reinterpret_cast<EnumState*>(data);
    if (s->children >= kMaxSnapChildren) return FALSE;  // stop enumerating
    if (!IsWindowVisible(hwnd)) return TRUE;  // also false when an ancestor is hidden
    RECT r{};
    if (!GetWindowRect(hwnd, &r) || r.right <= r.left || r.bottom <= r.top) return TRUE;

    // Clip to the parent chain, so controls scrolled out of a container are not snap targets.
    QList<QRect> ancestors;
    for (HWND p = GetParent(hwnd); p && p != s->topHwnd; p = GetParent(p)) {
        RECT pr{};
        if (GetWindowRect(p, &pr)) ancestors.append(toQRect(pr));
    }
    ancestors.append(s->topRect);
    const QRect rect = clipToAncestors(toQRect(r), ancestors);
    if (rect.isEmpty()) return TRUE;
    s->out->append({rect, s->topLevel, true});
    ++s->children;
    return TRUE;
}

BOOL CALLBACK topLevelProc(HWND hwnd, LPARAM data) {
    auto* s = reinterpret_cast<EnumState*>(data);
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd) || isCloaked(hwnd)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == s->ownPid) return TRUE;
    // Click-through overlays (e.g. GPU or recording HUDs) are not snap targets.
    if (GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & WS_EX_TRANSPARENT) return TRUE;

    RECT r{};
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r))) &&
        !GetWindowRect(hwnd, &r))
        return TRUE;
    const QRect rect = toQRect(r);
    if (rect.isEmpty()) return TRUE;

    s->out->append({rect, s->topLevel, false});
    if (s->children < kMaxSnapChildren) {
        s->topHwnd = hwnd;
        s->topRect = rect;
        EnumChildWindows(hwnd, childProc, data);
    }
    ++s->topLevel;
    return TRUE;
}

}  // namespace

QList<SnapWindow> snapshotWindows() {
    QList<SnapWindow> list;
    EnumState state{&list, GetCurrentProcessId(), 0, nullptr, {}, 0};
    EnumWindows(topLevelProc, reinterpret_cast<LPARAM>(&state));  // top-most first
    return list;
}

QRect clipToAncestors(const QRect& rect, const QList<QRect>& ancestors) {
    QRect clipped = rect;
    for (const QRect& a : ancestors) clipped = clipped.intersected(a);
    return clipped;
}

std::optional<QRect> snapHitTest(const QList<SnapWindow>& windows, const QPoint& pt) {
    int top = -1;
    for (const SnapWindow& w : windows) {
        if (!w.isChild && w.rect.contains(pt) && (top < 0 || w.topLevel < top)) top = w.topLevel;
    }
    if (top < 0) return std::nullopt;

    std::optional<QRect> best;
    qint64 bestArea = 0;
    for (const SnapWindow& w : windows) {
        if (w.topLevel != top || !w.rect.contains(pt)) continue;
        const qint64 area = qint64(w.rect.width()) * w.rect.height();
        if (!best || area < bestArea) {
            best = w.rect;
            bestArea = area;
        }
    }
    return best;
}

}  // namespace aa::capture
