// Golden test: python ocr.span_to_box (tests/golden/span_to_box.json) on the golden OCR lines.
#include "DetectInternal.h"
#include "Golden.h"

#include <QFileInfo>
#include <QHash>
#include <QtTest>

using namespace aa;
using namespace aa::detail;

class TestSpanToBox : public QObject {
    Q_OBJECT
private slots:
    void golden() {
        const QJsonArray cases = golden::load(QStringLiteral("span_to_box.json")).value(QStringLiteral("cases")).toArray();
        QVERIFY(!cases.isEmpty());
        QHash<QString, QVector<OcrLine>> linesByImage;
        for (const QJsonValue& cv : cases) {
            const QJsonObject c = cv.toObject();
            const QString image = c.value(QStringLiteral("image")).toString();
            if (!linesByImage.contains(image)) {
                const QString file = QStringLiteral("ocr_") + QFileInfo(image).completeBaseName() + QStringLiteral(".json");
                linesByImage.insert(image, golden::lines(golden::load(file).value(QStringLiteral("lines")).toArray()));
            }
            const QVector<OcrLine>& lines = linesByImage[image];
            const int id = c.value(QStringLiteral("line_id")).toInt();
            QVERIFY(id >= 0 && id < lines.size());
            const OcrLine& line = lines[id];
            const int s = c.value(QStringLiteral("start")).toInt(), e = c.value(QStringLiteral("end")).toInt();
            const RectF r = spanToBoxCp(line, s, e);
            const QJsonArray exp = c.value(QStringLiteral("box")).toArray();
            QCOMPARE(r.x0, exp[0].toDouble());
            QCOMPARE(r.y0, exp[1].toDouble());
            QCOMPARE(r.x1, exp[2].toDouble());
            QCOMPARE(r.y1, exp[3].toDouble());
            // the UTF-16 entry point gives the same result
            const RectF u = spanToBox(line, toUtf16Index(line.text, s), toUtf16Index(line.text, e));
            QCOMPARE(u.x0, r.x0);
            QCOMPARE(u.x1, r.x1);
        }
    }
};

QTEST_GUILESS_MAIN(TestSpanToBox)
#include "test_span_to_box.moc"
