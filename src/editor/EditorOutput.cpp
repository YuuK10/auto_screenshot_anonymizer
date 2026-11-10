#include "EditorOutput.h"

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QImageWriter>
#include <QMimeData>
#include <QPainter>

#include <algorithm>

namespace aa::editor {

QString uniqueFilePath(const QString& folder, const QString& baseName, const QString& extension) {
    const QDir dir(folder);
    QString path = dir.filePath(baseName + QLatin1Char('.') + extension);
    for (int i = 1; QFileInfo::exists(path); ++i) {
        path = dir.filePath(QStringLiteral("%1_%2.%3").arg(baseName).arg(i).arg(extension));
    }
    return path;
}

bool writeImage(const QImage& image, const QString& path, int jpgQuality) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    const bool jpg = suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg");
    if (suffix == QLatin1String("webp")) {
        // Qt's WebP writer is lossless at quality 100: no compression artifacts on text.
        QImageWriter webp(path, QByteArrayLiteral("webp"));
        webp.setQuality(100);
        return webp.write(image);
    }
    QImageWriter writer(path, jpg ? QByteArrayLiteral("jpg") : QByteArrayLiteral("png"));
    if (jpg) {
        writer.setQuality(std::clamp(jpgQuality, 1, 100));
        QImage flat(image.size(), QImage::Format_RGB32);
        flat.fill(Qt::white);
        QPainter p(&flat);
        p.drawImage(0, 0, image);
        p.end();
        return writer.write(flat);
    }
    return writer.write(image);
}

QMimeData* makeImageMimeData(const QImage& image) {
    auto* data = new QMimeData;
    data->setImageData(image);
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    data->setData(QStringLiteral("PNG"), png);
    return data;
}

}  // namespace aa::editor
