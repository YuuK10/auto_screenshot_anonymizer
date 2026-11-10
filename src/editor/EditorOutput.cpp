#include "EditorOutput.h"

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QImageWriter>
#include <QMimeData>
#include <QPainter>

#include <algorithm>

namespace aa::editor {

QString expandFilenamePattern(const QString& pattern, const QDateTime& time) {
    const QDate d = time.date();
    const QTime t = time.time();
    auto two = [](int v) { return QStringLiteral("%1").arg(v, 2, 10, QLatin1Char('0')); };
    QString out = pattern;
    out.replace(QLatin1String("{yyyy}"), QStringLiteral("%1").arg(d.year(), 4, 10, QLatin1Char('0')));
    out.replace(QLatin1String("{MM}"), two(d.month()));
    out.replace(QLatin1String("{dd}"), two(d.day()));
    out.replace(QLatin1String("{HH}"), two(t.hour()));
    out.replace(QLatin1String("{mm}"), two(t.minute()));
    out.replace(QLatin1String("{ss}"), two(t.second()));
    static const QString forbidden = QStringLiteral("\\/:*?\"<>|");
    for (QChar& c : out) {
        if (forbidden.contains(c) || c.unicode() < 32) c = QLatin1Char('_');
    }
    if (out.trimmed().isEmpty()) out = QStringLiteral("screenshot");
    return out;
}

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
