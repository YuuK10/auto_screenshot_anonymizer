#pragma once
// Helpers to read the golden files written by python/make_golden.py.

#include "Models.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

namespace golden {

inline QString path(const QString& name) { return QStringLiteral(AA_GOLDEN_DIR "/") + name; }

inline QJsonObject load(const QString& name) {
    QFile f(path(name));
    if (!f.open(QIODevice::ReadOnly)) qFatal("Cannot open golden file %s", qPrintable(path(name)));
    return QJsonDocument::fromJson(f.readAll()).object();
}

inline aa::OcrLine line(const QJsonObject& o) {
    aa::OcrLine l;
    l.id = o.value(QStringLiteral("id")).toInt();
    l.text = o.value(QStringLiteral("text")).toString();
    l.x0 = o.value(QStringLiteral("x0")).toDouble();
    l.y0 = o.value(QStringLiteral("y0")).toDouble();
    l.x1 = o.value(QStringLiteral("x1")).toDouble();
    l.y1 = o.value(QStringLiteral("y1")).toDouble();
    for (const QJsonValue& wv : o.value(QStringLiteral("words")).toArray()) {
        const QJsonObject w = wv.toObject();
        l.words.append(aa::Word{w.value(QStringLiteral("text")).toString(), w.value(QStringLiteral("x0")).toDouble(),
                                w.value(QStringLiteral("y0")).toDouble(), w.value(QStringLiteral("x1")).toDouble(),
                                w.value(QStringLiteral("y1")).toDouble()});
    }
    return l;
}

inline QVector<aa::OcrLine> lines(const QJsonArray& a) {
    QVector<aa::OcrLine> out;
    for (const QJsonValue& v : a) out.append(line(v.toObject()));
    return out;
}

inline aa::Box box(const QJsonObject& o) {
    aa::Box b;
    b.x0 = o.value(QStringLiteral("x0")).toDouble();
    b.y0 = o.value(QStringLiteral("y0")).toDouble();
    b.x1 = o.value(QStringLiteral("x1")).toDouble();
    b.y1 = o.value(QStringLiteral("y1")).toDouble();
    b.category = o.value(QStringLiteral("category")).toString();
    b.text = o.value(QStringLiteral("text")).toString();
    b.source = o.value(QStringLiteral("source")).toString();
    b.reason = o.value(QStringLiteral("reason")).toString();
    b.enabled = o.value(QStringLiteral("enabled")).toBool(true);
    return b;
}

inline QVector<aa::Box> boxes(const QJsonArray& a) {
    QVector<aa::Box> out;
    for (const QJsonValue& v : a) out.append(box(v.toObject()));
    return out;
}

inline QString describe(const aa::Box& b) {
    return QStringLiteral("(%1,%2,%3,%4) %5 '%6' %7 '%8' %9")
        .arg(b.x0).arg(b.y0).arg(b.x1).arg(b.y1)
        .arg(b.category, b.text, b.source, b.reason)
        .arg(b.enabled ? 1 : 0);
}

}  // namespace golden
