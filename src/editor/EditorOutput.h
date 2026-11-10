#pragma once
// Output helpers of the editor: file names, image files, clipboard data.

#include "FileNames.h"

#include <QDateTime>
#include <QImage>
#include <QString>

class QMimeData;

namespace aa::editor {

// expandFilenamePattern() and sanitizeFileName() moved to src/common/FileNames.h (shared with
// the settings dialog); kept visible here under their old names.
using aa::expandFilenamePattern;
using aa::sanitizeFileName;

// <folder>/<baseName>.<extension>, or with _1, _2... appended to the base name when the file
// already exists.
QString uniqueFilePath(const QString& folder, const QString& baseName, const QString& extension);

// Writes `image` as PNG, JPG or WebP (format from the extension; "jpg"/"jpeg" use `jpgQuality`
// and are composited on white; "webp" is lossless). Returns false on error.
bool writeImage(const QImage& image, const QString& path, int jpgQuality);

// Clipboard data: the image itself plus a "PNG" entry with the PNG bytes.
QMimeData* makeImageMimeData(const QImage& image);

}  // namespace aa::editor
