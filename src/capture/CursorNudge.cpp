#include "CursorNudge.h"

#include <QtGlobal>

namespace aa::capture {

std::optional<QPoint> nudgeCursor(const QPoint& pos, int key, Qt::KeyboardModifiers modifiers,
                                  const QRect& bounds) {
    const int step = modifiers.testFlag(Qt::ShiftModifier) ? kNudgeShiftStep : kNudgeStep;
    QPoint delta;
    switch (key) {
    case Qt::Key_Left: delta = QPoint(-step, 0); break;
    case Qt::Key_Right: delta = QPoint(step, 0); break;
    case Qt::Key_Up: delta = QPoint(0, -step); break;
    case Qt::Key_Down: delta = QPoint(0, step); break;
    default: return std::nullopt;
    }
    if (bounds.isEmpty()) return pos;
    const QPoint p = pos + delta;
    return QPoint(qBound(bounds.left(), p.x(), bounds.right()), qBound(bounds.top(), p.y(), bounds.bottom()));
}

}  // namespace aa::capture
