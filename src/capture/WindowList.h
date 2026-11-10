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

// Visible, non-cloaked, non-minimized top-level windows in z-order (DWM extended frame
// bounds, so shadows are excluded), followed by their visible child windows clipped to the
// parent. Windows of the current process are excluded. Take it before showing the overlay.
QList<SnapWindow> snapshotWindows();

// The rectangle to highlight for `pt`: the top-most top-level window containing it, and inside
// it the smallest child containing it (or the top-level window itself if no child does).
std::optional<QRect> snapHitTest(const QList<SnapWindow>& windows, const QPoint& pt);

}  // namespace aa::capture
