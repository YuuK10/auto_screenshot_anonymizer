#pragma once
// Arrow-key cursor nudging for the region capture overlay (pure logic, testable headless).

#include <QList>
#include <QPoint>
#include <QRect>
#include <Qt>

#include <optional>

namespace aa::capture {

// Step sizes in physical screen pixels.
constexpr int kNudgeStep = 1;
constexpr int kNudgeShiftStep = 10;

// The move for `key` with `modifiers`: Left/Right/Up/Down by kNudgeStep pixels, kNudgeShiftStep
// with Shift. KeypadModifier is allowed (numeric keypad arrows). Returns std::nullopt for any
// other key and for Ctrl, Alt or Meta combinations (they are not handled).
std::optional<QPoint> nudgeDelta(int key, Qt::KeyboardModifiers modifiers);

// Returns `pos` moved by nudgeDelta(), clamped inside `bounds`, or std::nullopt if the key is
// not handled. A `pos` outside `bounds` is clamped too. Physical virtual-desktop pixels.
std::optional<QPoint> nudgeCursor(const QPoint& pos, int key, Qt::KeyboardModifiers modifiers,
                                  const QRect& bounds);

// Monitor-aware nudge (physical virtual-desktop pixels):
// - while dragging (`dragMonitor` set): the cursor is clamped into the drag's start monitor,
//   moved, then clamped to that monitor again, so the result always stays on it;
// - idle: the moved position is kept if it is inside any of `monitors`; otherwise (gap of an
//   L-shaped or staggered layout, outer edge) it is clamped to the monitor the cursor is on
//   (the nearest monitor if the cursor is on none).
// Returns std::nullopt if the key is not handled; `cursor` unchanged if `monitors` is empty.
std::optional<QPoint> nudgeOnMonitors(const QPoint& cursor, int key, Qt::KeyboardModifiers modifiers,
                                      const QList<QRect>& monitors,
                                      const std::optional<QRect>& dragMonitor = std::nullopt);

}  // namespace aa::capture
