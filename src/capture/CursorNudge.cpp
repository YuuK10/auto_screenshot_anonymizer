#include "CursorNudge.h"

#include <QtGlobal>

#include <limits>

namespace aa::capture {
namespace {

QPoint clampTo(const QPoint& p, const QRect& r) {
    return QPoint(qBound(r.left(), p.x(), r.right()), qBound(r.top(), p.y(), r.bottom()));
}

// Squared distance from `p` to the nearest pixel of `r`.
qint64 distance2(const QPoint& p, const QRect& r) {
    const QPoint d = p - clampTo(p, r);
    return qint64(d.x()) * d.x() + qint64(d.y()) * d.y();
}

}  // namespace

std::optional<QPoint> nudgeDelta(int key, Qt::KeyboardModifiers modifiers) {
    if (modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier)) return std::nullopt;
    const int step = modifiers.testFlag(Qt::ShiftModifier) ? kNudgeShiftStep : kNudgeStep;
    switch (key) {
    case Qt::Key_Left: return QPoint(-step, 0);
    case Qt::Key_Right: return QPoint(step, 0);
    case Qt::Key_Up: return QPoint(0, -step);
    case Qt::Key_Down: return QPoint(0, step);
    default: return std::nullopt;
    }
}

std::optional<QPoint> nudgeCursor(const QPoint& pos, int key, Qt::KeyboardModifiers modifiers,
                                  const QRect& bounds) {
    const auto delta = nudgeDelta(key, modifiers);
    if (!delta) return std::nullopt;
    if (bounds.isEmpty()) return pos;
    return clampTo(pos + *delta, bounds);
}

std::optional<QPoint> nudgeOnMonitors(const QPoint& cursor, int key, Qt::KeyboardModifiers modifiers,
                                      const QList<QRect>& monitors, const std::optional<QRect>& dragMonitor) {
    const auto delta = nudgeDelta(key, modifiers);
    if (!delta) return std::nullopt;

    if (dragMonitor && !dragMonitor->isEmpty())
        return clampTo(clampTo(cursor, *dragMonitor) + *delta, *dragMonitor);

    const QPoint target = cursor + *delta;
    const QRect* current = nullptr;
    qint64 best = std::numeric_limits<qint64>::max();
    for (const QRect& m : monitors) {
        if (m.isEmpty()) continue;
        if (m.contains(target)) return target;
        const qint64 d = distance2(cursor, m);
        if (d < best) {
            best = d;
            current = &m;
        }
    }
    if (!current) return cursor;
    return clampTo(target, *current);
}

}  // namespace aa::capture
