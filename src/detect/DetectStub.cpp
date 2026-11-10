// M0 stub of the DetectApi.h functions so the app links. Agent C replaces this file.
#include "DetectApi.h"

#include <QPainter>

#include <algorithm>

namespace aa {

Detection detect(const QImage&, const DetectOptions&, const CancelToken& cancel,
                 const ProgressCallback& progress) {
    Detection d;
    d.cancelled = cancel.isCancelled();
    d.warnings << QStringLiteral("Detection not implemented yet (M0 stub).");
    if (progress) progress(DetectStage::Done, QStringLiteral("Done"));
    return d;
}

QVector<Box> mergeBoxes(const QVector<Box>& boxes) { return boxes; }

QVector<Box> finalizeBoxes(const QVector<Box>& boxes, int padding, int width, int height) {
    QVector<Box> out;
    for (const Box& b : boxes) out << b.padded(padding, width, height);
    return mergeBoxes(out);
}

void pixelateRect(QImage& image, const QRect& rect, int pixelSize) {
    const QRect r = rect.intersected(image.rect());
    if (r.isEmpty()) return;
    const int sw = std::max(1, r.width() / std::max(1, pixelSize));
    const int sh = std::max(1, r.height() / std::max(1, pixelSize));
    const QImage small = image.copy(r).scaled(sw, sh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    QPainter p(&image);
    p.drawImage(r, small.scaled(r.size(), Qt::IgnoreAspectRatio, Qt::FastTransformation));
}

QImage applyRedaction(const QImage& image, const QVector<Box>& boxes, RedactionStyle style,
                      int pixelSize, const QColor& boxColor) {
    QImage out = image.convertToFormat(QImage::Format_ARGB32);
    for (const Box& b : boxes) {
        if (!b.enabled) continue;
        if (style == RedactionStyle::SolidBox) {
            QPainter p(&out);
            p.fillRect(b.rect(), boxColor);
        } else {
            pixelateRect(out, b.rect(), pixelSize);
        }
    }
    return out;
}

QStringList ollamaModels(const QString&, QString* error) {
    if (error) *error = QStringLiteral("Not implemented yet (M0 stub).");
    return {};
}

int runDetectJsonCli(const QStringList&) { return 2; }

}  // namespace aa
