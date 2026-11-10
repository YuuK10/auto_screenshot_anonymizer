#pragma once
// Output helpers of the editor: file names, image files, clipboard data.

#include <QDateTime>
#include <QImage>
#include <QString>

class QMimeData;

namespace aa::editor {

// Replaces {yyyy} {MM} {dd} {HH} {mm} {ss} with the fields of `time` (zero padded), then
// applies sanitizeFileName().
QString expandFilenamePattern(const QString& pattern, const QDateTime& time);

// Makes `name` a valid Windows file name: forbidden characters become '_', trailing dots and
// spaces are removed, reserved device names (CON, NUL, COM1...) get a '_' prefix, and an
// empty result becomes "screenshot".
QString sanitizeFileName(const QString& name);

// <folder>/<baseName>.<extension>, or with _1, _2... appended to the base name when the file
// already exists.
QString uniqueFilePath(const QString& folder, const QString& baseName, const QString& extension);

// Writes `image` as PNG or JPG (format from the extension; "jpg"/"jpeg" use `jpgQuality` and
// are composited on white). Returns false on error.
bool writeImage(const QImage& image, const QString& path, int jpgQuality);

// Clipboard data: the image itself plus a "PNG" entry with the PNG bytes.
QMimeData* makeImageMimeData(const QImage& image);

}  // namespace aa::editor
