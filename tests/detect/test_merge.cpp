// Golden test: python redact.merge_boxes (tests/golden/merge_boxes.json) and finalizeBoxes.
#include "DetectApi.h"
#include "Golden.h"

#include <QtTest>

using namespace aa;

class TestMerge : public QObject {
    Q_OBJECT
private slots:
    void golden() {
        const QJsonArray cases = golden::load(QStringLiteral("merge_boxes.json")).value(QStringLiteral("cases")).toArray();
        QVERIFY(!cases.isEmpty());
        for (const QJsonValue& cv : cases) {
            const QJsonObject c = cv.toObject();
            const QVector<Box> got = mergeBoxes(golden::boxes(c.value(QStringLiteral("input")).toArray()));
            const QVector<Box> exp = golden::boxes(c.value(QStringLiteral("output")).toArray());
            QCOMPARE(got.size(), exp.size());
            for (int i = 0; i < got.size(); ++i) QCOMPARE(golden::describe(got[i]), golden::describe(exp[i]));
        }
    }

    void finalizePadsAndMerges() {
        const QVector<Box> in = {Box{1, 1, 10, 10}, Box{12, 2, 20, 9}};
        const QVector<Box> out = finalizeBoxes(in, 4, 22, 12);
        QCOMPARE(out.size(), 1);
        QCOMPARE(out[0].rect(), QRect(0, 0, 22, 12));
    }
};

QTEST_GUILESS_MAIN(TestMerge)
#include "test_merge.moc"
