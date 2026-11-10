// Golden test: python detect.detect mapping of a (fake) model answer onto OCR lines
// (tests/golden/detect_*.json): rules + findings + repeated values + regions, then
// finalizeBoxes (padding 4 + merge_boxes).
#include "DetectInternal.h"
#include "Golden.h"
#include "OllamaClient.h"

#include <QDir>
#include <QtTest>

#include <algorithm>

using namespace aa;
using namespace aa::detail;

namespace {

QStringList described(const QVector<Box>& boxes) {
    QStringList out;
    for (const Box& b : boxes) out << golden::describe(b);
    return out;
}

// Python collects the repeated values in a set: the order of the "repeated value" boxes depends
// on string hashing. Sort that contiguous block so both sides can be compared.
QStringList canonical(const QVector<Box>& boxes) {
    QStringList out = described(boxes);
    int first = -1, last = -1;
    for (int i = 0; i < boxes.size(); ++i) {
        if (boxes[i].reason == QLatin1String("repeated value")) {
            if (first < 0) first = i;
            last = i;
        }
    }
    if (first >= 0) std::sort(out.begin() + first, out.begin() + last + 1);
    return out;
}

}  // namespace

class TestDetectMapping : public QObject {
    Q_OBJECT
private slots:
    void golden_data() {
        QTest::addColumn<QString>("file");
        const QStringList files = QDir(QStringLiteral(AA_GOLDEN_DIR)).entryList({QStringLiteral("detect_*.json")}, QDir::Files, QDir::Name);
        QVERIFY(!files.isEmpty());
        for (const QString& f : files) QTest::newRow(qPrintable(f)) << f;
    }

    void golden() {
        QFETCH(QString, file);
        const QJsonObject g = golden::load(file);
        const int W = g.value(QStringLiteral("width")).toInt(), H = g.value(QStringLiteral("height")).toInt();
        const QVector<OcrLine> lines = golden::lines(g.value(QStringLiteral("lines")).toArray());
        QJsonObject data;
        QVERIFY(parseJson(g.value(QStringLiteral("model_answer")).toString(), &data));

        QVector<Box> raw = runRules(lines, Rules());
        mapModelAnswer(data, lines, W, H, raw);
        const QVector<Box> boxes = normalizeBoxes(raw);
        const QVector<Box> expBoxes = golden::boxes(g.value(QStringLiteral("boxes")).toArray());
        const QStringList got = canonical(boxes), exp = canonical(expBoxes);
        for (int i = 0; i < std::max(got.size(), exp.size()); ++i) {
            const QString a = i < got.size() ? got[i] : QStringLiteral("<none>");
            const QString b = i < exp.size() ? exp[i] : QStringLiteral("<none>");
            if (a != b) qInfo("box %d:\n  C++    %s\n  Python %s", i, qPrintable(a), qPrintable(b));
        }
        QCOMPARE(got, exp);

        // Python merges in its own set order; ties in merge_boxes' sort keep that order, so the
        // final boxes are compared without order.
        QStringList fin = described(finalizeBoxes(boxes, 4, W, H));
        QStringList expFin = described(golden::boxes(g.value(QStringLiteral("final_boxes_padding4")).toArray()));
        fin.sort();
        expFin.sort();
        QCOMPARE(fin, expFin);
        qInfo("%s: %d boxes, %d final boxes", qPrintable(file), int(boxes.size()), int(fin.size()));
    }

    void disabledCategoriesAreFiltered() {
        QVector<Box> in = {Box{0, 0, 5, 5, QStringLiteral("cookie")}, Box{0, 0, 5, 5, QStringLiteral("email")},
                           Box{0, 0, 5, 5, QStringLiteral("weird")}};
        QStringList enabled = sensitiveCategories();
        enabled.removeAll(QStringLiteral("cookie"));
        const QVector<Box> out = filterByCategories(in, enabled);
        QCOMPARE(out.size(), 2);
        QCOMPARE(out[0].category, QStringLiteral("email"));
    }

    void ollamaPayload() {
        OllamaRequest r;
        r.host = QStringLiteral("http://localhost:11434");
        r.model = QStringLiteral("gemma4:e4b");
        r.prompt = QStringLiteral("hello \"x\"");
        r.imagePngBase64 = "AAAA";
        r.schemaJson = buildSchemaJson(true);
        const QByteArray body = ollamaChatBody(r);
        QJsonParseError e;
        const QJsonObject o = QJsonDocument::fromJson(body, &e).object();
        QCOMPARE(e.error, QJsonParseError::NoError);
        QCOMPARE(o.value(QStringLiteral("model")).toString(), r.model);
        QCOMPARE(o.value(QStringLiteral("think")).toBool(), true);
        QCOMPARE(o.value(QStringLiteral("stream")).toBool(), true);
        QCOMPARE(o.value(QStringLiteral("keep_alive")).toString(), QStringLiteral("5m"));
        QCOMPARE(o.value(QStringLiteral("options")).toObject().value(QStringLiteral("num_ctx")).toInt(), 32768);
        QCOMPARE(o.value(QStringLiteral("options")).toObject().value(QStringLiteral("temperature")).toInt(), 0);
        QCOMPARE(QJsonDocument(o.value(QStringLiteral("format")).toObject()).toJson(),
                 QJsonDocument::fromJson(buildSchemaJson(true)).toJson());
        const QJsonObject msg = o.value(QStringLiteral("messages")).toArray()[0].toObject();
        QCOMPARE(msg.value(QStringLiteral("content")).toString(), r.prompt);
        QCOMPARE(msg.value(QStringLiteral("images")).toArray()[0].toString(), QStringLiteral("AAAA"));
    }

    void unreachableHost() {
        QString err;
        const QStringList models = ollamaModels(QStringLiteral("http://127.0.0.1:9"), &err);
        QVERIFY(models.isEmpty());
        QVERIFY2(err.contains(QLatin1String("Cannot reach Ollama")), qPrintable(err));
    }
};

QTEST_GUILESS_MAIN(TestDetectMapping)
#include "test_detect_mapping.moc"
