// Golden tests: python detect._find_spans, _parse_json and _norm_category.
#include "DetectInternal.h"
#include "Golden.h"

#include <QtTest>

using namespace aa;
using namespace aa::detail;

namespace {
std::u32string u32(const char32_t* s) { return std::u32string(s); }
}  // namespace

class TestSpans : public QObject {
    Q_OBJECT
private slots:
    void findSpansGolden() {
        const QJsonArray cases = golden::load(QStringLiteral("find_spans.json")).value(QStringLiteral("cases")).toArray();
        QVERIFY(!cases.isEmpty());
        for (const QJsonValue& cv : cases) {
            const QJsonObject c = cv.toObject();
            const QString line = c.value(QStringLiteral("line")).toString();
            const QString needle = c.value(QStringLiteral("needle")).toString();
            const auto got = findSpans(line, needle);
            const QJsonArray exp = c.value(QStringLiteral("spans")).toArray();
            QVERIFY2(got.size() == exp.size(), qPrintable(line + QStringLiteral(" / ") + needle));
            for (int i = 0; i < got.size(); ++i) {
                QCOMPARE(toCodePointIndex(line, got[i].first), exp[i].toArray()[0].toInt());
                QCOMPARE(toCodePointIndex(line, got[i].second), exp[i].toArray()[1].toInt());
            }
        }
    }

    void sequenceMatcher() {
        // Values checked with difflib.SequenceMatcher(None, a, b, autojunk=False).
        auto blocks = matchingBlocks(u32(U"abxcd"), u32(U"abcd"));
        QCOMPARE(blocks.size(), 3);
        QCOMPARE(blocks[0].a, 0);
        QCOMPARE(blocks[0].size, 2);
        QCOMPARE(blocks[1].a, 3);
        QCOMPARE(blocks[1].b, 2);
        QCOMPARE(blocks[1].size, 2);
        QCOMPARE(blocks[2].a, 5);
        QCOMPARE(blocks[2].b, 4);
        QCOMPARE(blocks[2].size, 0);
        // ties: the earliest match in `a` wins
        blocks = matchingBlocks(u32(U"xab_ab"), u32(U"ab"));
        QCOMPARE(blocks[0].a, 1);
        QCOMPARE(blocks[0].size, 2);
    }

    void parseJsonGolden() {
        const QJsonArray cases = golden::load(QStringLiteral("parse_json.json")).value(QStringLiteral("cases")).toArray();
        QVERIFY(!cases.isEmpty());
        for (const QJsonValue& cv : cases) {
            const QJsonObject c = cv.toObject();
            QJsonObject out;
            QString err;
            const bool ok = parseJson(c.value(QStringLiteral("input")).toString(), &out, &err);
            QCOMPARE(ok, c.value(QStringLiteral("ok")).toBool());
            if (ok) QCOMPARE(out, c.value(QStringLiteral("data")).toObject());
            else QVERIFY(!err.isEmpty());
        }
    }

    void normCategoryGolden() {
        const QJsonArray cases = golden::load(QStringLiteral("norm_category.json")).value(QStringLiteral("cases")).toArray();
        QVERIFY(!cases.isEmpty());
        for (const QJsonValue& cv : cases) {
            const QJsonObject c = cv.toObject();
            QCOMPARE(normCategory(c.value(QStringLiteral("input")).toString()), c.value(QStringLiteral("output")).toString());
        }
        QCOMPARE(normCategory(QStringLiteral("   ")), QStringLiteral("other"));
    }
};

QTEST_GUILESS_MAIN(TestSpans)
#include "test_spans.moc"
