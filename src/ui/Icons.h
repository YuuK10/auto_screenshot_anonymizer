#pragma once
// Vector icons drawn with QPainter on a 24-unit grid (1.8-unit round strokes), so they stay
// sharp at any DPI and take their colors from the current theme when they are painted:
// text color normally, accent color when the button is checked, muted when disabled.

#include <QColor>
#include <QIcon>

class QPainter;
class QRectF;

namespace aa::ui {

enum class Icon {
    // Editor tools
    Select, Frame, Rectangle, Ellipse, Line, Arrow, Pen, Text, Redact, Crop,
    // Editor actions
    Copy, Save, SaveAs, Undo, Redo, Scale, Expand, BringForward, SendBackward, Delete,
    Fit, ActualSize, Analyze, Cancel, More, Refresh, Bold, Check, Add, Remove,
    // Property choices
    ArrowNone, ArrowEnd, ArrowBoth, Pixelate, SolidBox,
    // Tray menu and settings
    CaptureRegion, CaptureScreen, CaptureAll, OpenImage, Clipboard, Settings, About, Exit,
    Keyboard, Folder,
};

// Icon following the theme (see above).
QIcon icon(Icon id);
// Icon always painted in `color` (e.g. white on the primary button).
QIcon icon(Icon id, const QColor& color);

// Paints `id` into `rect` with `color` (used by the icon engine and by the style).
void paintIcon(QPainter* painter, const QRectF& rect, Icon id, const QColor& color);

// Small color sample: rounded square with a border; a transparent color shows a red slash
// ("none"), a translucent one a checkerboard under the color.
QIcon swatchIcon(const QColor& color);

}  // namespace aa::ui
