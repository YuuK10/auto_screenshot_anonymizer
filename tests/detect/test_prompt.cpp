// Golden test: python detect.build_prompt / build_schema (tests/golden/prompt.json).
#include "DetectInternal.h"
#include "Golden.h"

#include <QtTest>

using namespace aa;
using namespace aa::detail;

class TestPrompt : public QObject {
    Q_OBJECT
private slots:
    void promptsAreByteIdentical() {
        const QJsonObject g = golden::load(QStringLiteral("prompt.json"));
        const QVector<OcrLine> lines = golden::lines(g.value(QStringLiteral("lines")).toArray());
        QVERIFY(!lines.isEmpty());
        QCOMPARE(buildPrompt(&lines).toUtf8(), g.value(QStringLiteral("prompt_with_ocr")).toString().toUtf8());
        QCOMPARE(buildPrompt(nullptr).toUtf8(), g.value(QStringLiteral("prompt_without_ocr")).toString().toUtf8());
        // all categories enabled explicitly = same text
        QCOMPARE(buildPrompt(&lines, sensitiveCategories()), buildPrompt(&lines));
    }

    void schemas() {
        const QJsonObject g = golden::load(QStringLiteral("prompt.json"));
        QJsonParseError e;
        const QJsonDocument withOcr = QJsonDocument::fromJson(buildSchemaJson(true), &e);
        QCOMPARE(e.error, QJsonParseError::NoError);
        QCOMPARE(withOcr.object(), g.value(QStringLiteral("schema_with_ocr")).toObject());
        const QJsonDocument withoutOcr = QJsonDocument::fromJson(buildSchemaJson(false), &e);
        QCOMPARE(e.error, QJsonParseError::NoError);
        QCOMPARE(withoutOcr.object(), g.value(QStringLiteral("schema_without_ocr")).toObject());
        // Python key order is kept (it drives the order of the generated fields).
        const QByteArray s = buildSchemaJson(true);
        QVERIFY(s.indexOf("\"line_id\"") < s.indexOf("\"text\""));
        QVERIFY(s.indexOf("\"text\"") < s.indexOf("\"category\""));
    }

    void disabledCategoriesAreRemoved() {
        QStringList enabled = sensitiveCategories();
        enabled.removeAll(QStringLiteral("cookie"));
        enabled.removeAll(QStringLiteral("signature"));
        const QString p = buildPrompt(nullptr, enabled);
        QVERIFY(!p.contains(QStringLiteral("- cookie:")));
        QVERIFY(p.contains(QStringLiteral("- face, qr_code: pictures of faces")));
        QVERIFY(p.contains(QStringLiteral("- email: email addresses.")));
    }
};

QTEST_GUILESS_MAIN(TestPrompt)
#include "test_prompt.moc"
