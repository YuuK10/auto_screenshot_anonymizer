#pragma once
// Snapshot of the windows the overlay can snap to, and the hit test used on hover.

#include <QList>
#include <QPoint>
#include <QRect>

#include <optional>

namespace aa::capture {

struct SnapWindow {
    QRect rect;        // physical pixels, virtual-desktop coordinates
    int topLevel = 0;  // z-order index of the top-level window (0 = top-most)
    bool isChild = false;  // a child window (control) of top-level `topLevel`
};

// Upper bound on child windows in one snapshot (Chrome/Electron can have thousands), so the
// snapshot and the per-mouse-move hit test stay fast.
constexpr int kMaxSnapChildren = 2000;

// Visible, non-cloaked, non-minimized top-level windows in z-order (DWM extended frame
// bounds, so shadows are excluded), followed by their visible child windows clipped to their
// whole parent chain (at most kMaxSnapChildren in total). Windows of the current process are
// excluded. Take it before showing the overlay.
QList<SnapWindow> snapshotWindows();

// `rect` clipped to every ancestor rectangle (nearest parent first, top-level last). Empty if
// the window is scrolled out of, or hidden by, any ancestor.
QRect clipToAncestors(const QRect& rect, const QList<QRect>& ancestors);

// The rectangle to highlight for `pt`: the top-most top-level window containing it, and inside
// it the smallest child containing it (or the top-level window itself if no child does).
std::optional<QRect> snapHitTest(const QList<SnapWindow>& windows, const QPoint& pt);

}  // namespace aa::capture
