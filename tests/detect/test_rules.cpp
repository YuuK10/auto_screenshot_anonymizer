// Golden test: python rules.find_matches (tests/golden/rules.json) + custom rules.
#include "DetectInternal.h"
#include "Golden.h"

#include <QtTest>

using namespace aa;
using namespace aa::detail;

class TestRules : public QObject {
    Q_OBJECT
private slots:
    void golden() {
        const Rules rules;
        QVERIFY(rules.warnings().isEmpty());
        const QJsonArray cases = golden::load(QStringLiteral("rules.json")).value(QStringLiteral("cases")).toArray();
        QVERIFY(cases.size() > 20);
        for (const QJsonValue& cv : cases) {
            const QJsonObject c = cv.toObject();
            const QString text = c.value(QStringLiteral("text")).toString();
            const QVector<RuleMatch> got = rules.findMatches(text);
            const QJsonArray exp = c.value(QStringLiteral("matches")).toArray();
            QVERIFY2(got.size() == exp.size(),
                     qPrintable(QStringLiteral("'%1': %2 matches, expected %3").arg(text).arg(got.size()).arg(exp.size())));
            for (int i = 0; i < got.size(); ++i) {
                const QJsonObject e = exp[i].toObject();
                QCOMPARE(got[i].category, e.value(QStringLiteral("category")).toString());
                QCOMPARE(toCodePointIndex(text, got[i].start), e.value(QStringLiteral("start")).toInt());
                QCOMPARE(toCodePointIndex(text, got[i].end), e.value(QStringLiteral("end")).toInt());
                QCOMPARE(text.mid(got[i].start, got[i].end - got[i].start), e.value(QStringLiteral("value")).toString());
            }
        }
    }

    void customRules() {
        const Rules rules({CustomRule{QStringLiteral(R"(ticket-(\d+))"), QStringLiteral("other"), 1},
                           CustomRule{QStringLiteral("([unclosed"), QStringLiteral("other"), 0},
                           CustomRule{QStringLiteral("abc"), QStringLiteral("other"), 3}});
        QCOMPARE(rules.warnings().size(), 2);
        const QVector<RuleMatch> m = rules.findMatches(QStringLiteral("see ticket-4242 now"));
        QCOMPARE(m.size(), 1);
        QCOMPARE(m[0].category, QStringLiteral("other"));
        QCOMPARE(m[0].start, 11);
        QCOMPARE(m[0].end, 15);
    }

    void nonBmpIndices() {
        // U+1F600 is two UTF-16 units but one Python code point.
        const QString s = QString::fromUtf8("\xF0\x9F\x98\x80 mail a@b.co");
        const QVector<RuleMatch> m = Rules().findMatches(s);
        QCOMPARE(m.size(), 1);
        QCOMPARE(toCodePointIndex(s, m[0].start), 7);
        QCOMPARE(toUtf16Index(s, 7), m[0].start);
    }
};

QTEST_GUILESS_MAIN(TestRules)
#include "test_rules.moc"
