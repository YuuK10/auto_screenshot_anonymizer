// Arrow-key cursor nudging: step sizes, clamping to the bounds, unhandled keys.
#include "CursorNudge.h"

#include <QTest>

using namespace aa::capture;

class TestNudge : public QObject {
    Q_OBJECT

private:
    // Virtual desktop with a negative origin (a monitor left of the primary one).
    static QRect bounds() { return QRect(-1920, 0, 3840, 1080); }  // x in [-1920, 1919], y in [0, 1079]

private slots:
    void eachDirectionMovesOnePixel() {
        const QPoint p(100, 200);
        QCOMPARE(nudgeCursor(p, Qt::Key_Left, Qt::NoModifier, bounds()), std::optional(QPoint(99, 200)));
        QCOMPARE(nudgeCursor(p, Qt::Key_Right, Qt::NoModifier, bounds()), std::optional(QPoint(101, 200)));
        QCOMPARE(nudgeCursor(p, Qt::Key_Up, Qt::NoModifier, bounds()), std::optional(QPoint(100, 199)));
        QCOMPARE(nudgeCursor(p, Qt::Key_Down, Qt::NoModifier, bounds()), std::optional(QPoint(100, 201)));
    }

    void shiftMovesTenPixels() {
        const QPoint p(100, 200);
        QCOMPARE(nudgeCursor(p, Qt::Key_Left, Qt::ShiftModifier, bounds()), std::optional(QPoint(90, 200)));
        QCOMPARE(nudgeCursor(p, Qt::Key_Right, Qt::ShiftModifier, bounds()), std::optional(QPoint(110, 200)));
        QCOMPARE(nudgeCursor(p, Qt::Key_Up, Qt::ShiftModifier, bounds()), std::optional(QPoint(100, 190)));
        QCOMPARE(nudgeCursor(p, Qt::Key_Down, Qt::ShiftModifier, bounds()), std::optional(QPoint(100, 210)));
    }

    void otherModifiersUseOnePixel() {
        QCOMPARE(nudgeCursor(QPoint(100, 200), Qt::Key_Right, Qt::ControlModifier | Qt::KeypadModifier, bounds()),
                 std::optional(QPoint(101, 200)));
    }

    void clampsAtAllFourEdges() {
        // Left edge.
        QCOMPARE(nudgeCursor(QPoint(-1920, 500), Qt::Key_Left, Qt::NoModifier, bounds()), std::optional(QPoint(-1920, 500)));
        QCOMPARE(nudgeCursor(QPoint(-1915, 500), Qt::Key_Left, Qt::ShiftModifier, bounds()), std::optional(QPoint(-1920, 500)));
        // Right edge (right() = left + width - 1).
        QCOMPARE(nudgeCursor(QPoint(1919, 500), Qt::Key_Right, Qt::NoModifier, bounds()), std::optional(QPoint(1919, 500)));
        QCOMPARE(nudgeCursor(QPoint(1915, 500), Qt::Key_Right, Qt::ShiftModifier, bounds()), std::optional(QPoint(1919, 500)));
        // Top edge.
        QCOMPARE(nudgeCursor(QPoint(0, 0), Qt::Key_Up, Qt::NoModifier, bounds()), std::optional(QPoint(0, 0)));
        QCOMPARE(nudgeCursor(QPoint(0, 4), Qt::Key_Up, Qt::ShiftModifier, bounds()), std::optional(QPoint(0, 0)));
        // Bottom edge.
        QCOMPARE(nudgeCursor(QPoint(0, 1079), Qt::Key_Down, Qt::NoModifier, bounds()), std::optional(QPoint(0, 1079)));
        QCOMPARE(nudgeCursor(QPoint(0, 1075), Qt::Key_Down, Qt::ShiftModifier, bounds()), std::optional(QPoint(0, 1079)));
    }

    void clampsAStartOutsideTheBounds() {
        QCOMPARE(nudgeCursor(QPoint(5000, -10), Qt::Key_Left, Qt::NoModifier, bounds()), std::optional(QPoint(1919, 0)));
    }

    void nonArrowKeyIsNotHandled() {
        QCOMPARE(nudgeCursor(QPoint(100, 200), Qt::Key_Escape, Qt::NoModifier, bounds()), std::nullopt);
        QCOMPARE(nudgeCursor(QPoint(100, 200), Qt::Key_A, Qt::ShiftModifier, bounds()), std::nullopt);
        QCOMPARE(nudgeCursor(QPoint(100, 200), Qt::Key_Shift, Qt::ShiftModifier, bounds()), std::nullopt);
    }
};

QTEST_GUILESS_MAIN(TestNudge)
#include "test_nudge.moc"
