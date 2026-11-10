// Window snapping hit test on a synthetic window list.
#include <algorithm>
#include "WindowList.h"

#include <QTest>

using namespace aa::capture;

class TestSnapping : public QObject {
    Q_OBJECT

private:
    // z-order: 0 = editor on top, 1 = browser below it, 2 = desktop-sized window at the bottom.
    static QList<SnapWindow> sample() {
        return {
            {QRect(100, 100, 400, 300), 0, false},  // editor
            {QRect(110, 140, 380, 200), 0, true},   //   text area
            {QRect(120, 150, 50, 20), 0, true},     //     button inside the text area
            {QRect(300, 200, 800, 600), 1, false},  // browser, partly under the editor
            {QRect(300, 200, 800, 40), 1, true},    //   toolbar
            {QRect(0, 0, 1920, 1080), 2, false},    // desktop
        };
    }

private slots:
    void smallestChildOfTopMost() {
        QCOMPARE(snapHitTest(sample(), QPoint(130, 160)), std::optional(QRect(120, 150, 50, 20)));
        QCOMPARE(snapHitTest(sample(), QPoint(300, 250)), std::optional(QRect(110, 140, 380, 200)));
    }

    void topLevelWhenNoChild() {
        QCOMPARE(snapHitTest(sample(), QPoint(105, 105)), std::optional(QRect(100, 100, 400, 300)));
    }

    void upperWindowHidesLowerChildren() {
        // (350, 210) is inside the browser toolbar but also inside the editor, which is on top.
        QCOMPARE(snapHitTest(sample(), QPoint(350, 210)), std::optional(QRect(110, 140, 380, 200)));
    }

    void lowerWindowWhereUncovered() {
        QCOMPARE(snapHitTest(sample(), QPoint(700, 220)), std::optional(QRect(300, 200, 800, 40)));
        QCOMPARE(snapHitTest(sample(), QPoint(700, 500)), std::optional(QRect(300, 200, 800, 600)));
    }

    void bottomWindowAndOutside() {
        QCOMPARE(snapHitTest(sample(), QPoint(10, 10)), std::optional(QRect(0, 0, 1920, 1080)));
        QVERIFY(!snapHitTest(sample(), QPoint(-5, 10)).has_value());
        QVERIFY(!snapHitTest({}, QPoint(0, 0)).has_value());
    }

    void orderInListDoesNotMatter() {
        QList<SnapWindow> list = sample();
        std::reverse(list.begin(), list.end());
        QCOMPARE(snapHitTest(list, QPoint(130, 160)), std::optional(QRect(120, 150, 50, 20)));
        QCOMPARE(snapHitTest(list, QPoint(350, 210)), std::optional(QRect(110, 140, 380, 200)));
    }
};

QTEST_GUILESS_MAIN(TestSnapping)
#include "test_snapping.moc"
