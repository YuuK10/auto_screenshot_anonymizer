#pragma once
// Arrow-key cursor nudging for the region capture overlay (pure logic, testable headless).

#include <QPoint>
#include <QRect>
#include <Qt>

#include <optional>

namespace aa::capture {

// Step sizes in physical screen pixels.
constexpr int kNudgeStep = 1;
constexpr int kNudgeShiftStep = 10;

// Returns the cursor position after pressing `key` with `modifiers`: Left/Right/Up/Down move
// by kNudgeStep pixels (kNudgeShiftStep with Shift), clamped inside `bounds`. Returns
// std::nullopt for any other key (the key is not handled). `pos` and `bounds` are in physical
// virtual-desktop pixels; a `pos` outside `bounds` is clamped too.
std::optional<QPoint> nudgeCursor(const QPoint& pos, int key, Qt::KeyboardModifiers modifiers,
                                  const QRect& bounds);

}  // namespace aa::capture
