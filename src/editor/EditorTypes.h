#pragma once
// Plain data types shared by the editor items, commands and window.

#include "Models.h"

#include <QColor>
#include <QLineF>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <QString>

namespace aa::editor {

// Toolbar tools.
enum class Tool { Select, Frame, Rectangle, Ellipse, Line, Arrow, Pen, Text, Redaction, Crop };

// Kinds of annotation objects.
enum class ItemKind { Frame, Rectangle, Ellipse, Line, Arrow, Pen, Text, Redaction };

enum class ArrowHeads { None, End, Both };

// Visual properties of an annotation. Every item carries the full set; each kind uses only the
// fields that apply to it (e.g. a frame ignores the font).
struct ItemProps {
    QColor stroke = QColor(0xe5, 0x39, 0x35);
    QColor fill = QColor(0xe5, 0x39, 0x35);  // alpha 0 = no fill
    int width = 3;
    ArrowHeads arrows = ArrowHeads::End;
    QString fontFamily = QStringLiteral("Segoe UI");
    int fontSize = 14;  // pixels
    bool bold = false;
    QColor textBackground = QColor(0, 0, 0, 0);  // alpha 0 = no background
    RedactionStyle redactionStyle = RedactionStyle::Pixelate;
    int pixelSize = 12;
    QColor redactionColor = Qt::black;

    bool operator==(const ItemProps&) const = default;
};

// Complete, copyable state of one annotation: used by undo commands, copy/paste and the image
// operations. Geometry (rect/line/points) is in item coordinates; scene = pos + geometry.
struct ItemState {
    ItemKind kind = ItemKind::Frame;
    QPointF pos;
    qreal z = 0;
    QRectF rect;       // Frame, Rectangle, Ellipse, Redaction
    QLineF line;       // Line, Arrow
    QPolygonF points;  // Pen
    QString text;      // Text
    ItemProps props;
    // Detection metadata (Redaction only; empty for manual redactions).
    QString category;
    QString matchText;
    QString source;
    QString reason;

    bool operator==(const ItemState&) const = default;
};

}  // namespace aa::editor
