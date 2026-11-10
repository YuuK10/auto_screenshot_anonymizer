#include "FileNames.h"

#include <QStringList>

namespace aa {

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
    return sanitizeFileName(out);
}

QString sanitizeFileName(const QString& name) {
    static const QString forbidden = QStringLiteral("\\/:*?\"<>|");
    QString out = name;
    for (QChar& c : out) {
        if (forbidden.contains(c) || c.unicode() < 32) c = QLatin1Char('_');
    }
    // Windows strips trailing dots and spaces.
    while (out.endsWith(QLatin1Char('.')) || out.endsWith(QLatin1Char(' '))) out.chop(1);
    if (out.trimmed().isEmpty()) return QStringLiteral("screenshot");
    // Reserved device names, also with an extension (e.g. "NUL.png").
    static const QStringList reserved = {
        QStringLiteral("CON"),  QStringLiteral("PRN"),  QStringLiteral("AUX"),  QStringLiteral("NUL"),
        QStringLiteral("COM1"), QStringLiteral("COM2"), QStringLiteral("COM3"), QStringLiteral("COM4"),
        QStringLiteral("COM5"), QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM8"),
        QStringLiteral("COM9"), QStringLiteral("LPT1"), QStringLiteral("LPT2"), QStringLiteral("LPT3"),
        QStringLiteral("LPT4"), QStringLiteral("LPT5"), QStringLiteral("LPT6"), QStringLiteral("LPT7"),
        QStringLiteral("LPT8"), QStringLiteral("LPT9")};
    const QString stem = out.section(QLatin1Char('.'), 0, 0).trimmed();
    if (reserved.contains(stem, Qt::CaseInsensitive)) out.prepend(QLatin1Char('_'));
    return out;
}

}  // namespace aa
