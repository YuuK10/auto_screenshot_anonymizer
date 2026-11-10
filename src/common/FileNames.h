#pragma once
// File-name helpers shared by the editor (quick save, Save as) and the settings dialog
// (file-name preview), so both expand the pattern the same way.

#include <QDateTime>
#include <QString>

namespace aa {

// Replaces {yyyy} {MM} {dd} {HH} {mm} {ss} with the fields of `time` (zero padded), then
// applies sanitizeFileName().
QString expandFilenamePattern(const QString& pattern, const QDateTime& time);

// Makes `name` a valid Windows file name: forbidden characters become '_', trailing dots and
// spaces are removed, reserved device names (CON, NUL, COM1...) get a '_' prefix, and an
// empty result becomes "screenshot".
QString sanitizeFileName(const QString& name);

}  // namespace aa
