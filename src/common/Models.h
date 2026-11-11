#pragma once
// Shared data types. Port of python/auto_anonymizer/models.py.
// FROZEN CONTRACT (M0): only the orchestrator changes this file.

#include <QColor>
#include <QRect>
#include <QString>
#include <QVector>

namespace aa {

// One OCR word with its pixel rectangle (full-resolution image coordinates).
struct Word {
    QString text;
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    // Tight-box extension (not in the Python model): x center of each code point of `text`
    // in image coordinates, taken from the recognizer's CTC time-step columns. Same length as
    // the code points of `text`, or empty when unknown (then positions are interpolated).
    QVector<double> charCenters;
};

// One OCR text line. `id` is the index after sorting by (round(y0 / 8), x0).
struct OcrLine {
    int id = 0;
    QString text;
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    QVector<Word> words;
};

// A rectangle to redact, in full-resolution pixel coordinates.
// Coordinates are doubles until normalized(), like the Python dataclass which receives floats.
struct Box {
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    QString category = QStringLiteral("other");  // may be "a+b" after merging
    QString text;                                // matched text, may be "a | b" after merging
    QString source = QStringLiteral("ai");       // ai | rules | manual, may be "ai+rules"
    QString reason;
    bool enabled = true;

    // Rounds with Python round() semantics (ties to even, i.e. std::nearbyint in the default
    // rounding mode) and orders the corners so x0 <= x1 and y0 <= y1.
    Box normalized() const;
    // normalized(), grown by `pad` on each side and clamped to [0, width] x [0, height].
    Box padded(int pad, int width, int height) const;
    // max(0, x1 - x0) * max(0, y1 - y0) on the current coordinates.
    double area() const;
    bool overlaps(const Box& other) const;
    bool containsPoint(double x, double y) const;
    // Integer rectangle of normalized(): QRect(x0, y0, x1 - x0, y1 - y0).
    QRect rect() const;
};

enum class RedactionStyle { Pixelate, SolidBox };

// What the editor needs to create a redaction object.
struct RedactionSpec {
    QRect rect;                                       // image pixel coordinates
    RedactionStyle style = RedactionStyle::Pixelate;
    int pixelSize = 12;                               // pixelate block size (>= 2)
    QColor color = Qt::black;                         // solid box color
    // Metadata shown in the editor tooltip for detected regions (empty for manual ones).
    QString category;
    QString text;
    QString source;                                   // ai | rules | manual
    QString reason;
};

}  // namespace aa
