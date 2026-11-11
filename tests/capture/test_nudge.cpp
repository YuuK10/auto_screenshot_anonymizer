// Arrow-key cursor nudging: step sizes, clamping to the bounds, unhandled keys.
#include "CursorNudge.h"

#include <QTest>

using namespace aa::capture;

class TestNudge : public QObject {
    Q_OBJECT

private:
    // Virtual desktop with a negative origin (a monitor left of the primary one).
    static QRect bounds() { return QRect(-1920, 0, 3840, 1080); }  // x in [-1920, 1919], y in [0, 1079]
    static QList<QRect> lLayout() {
        return {QRect(0, 0, 1920, 1080), QRect(1920, 0, 1280, 1024), QRect(-1920, 0, 1920, 1080)};
    }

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

    void keypadArrowsAreHandled() {
        QCOMPARE(nudgeCursor(QPoint(100, 200), Qt::Key_Right, Qt::KeypadModifier, bounds()),
                 std::optional(QPoint(101, 200)));
        QCOMPARE(nudgeCursor(QPoint(100, 200), Qt::Key_Down, Qt::KeypadModifier | Qt::ShiftModifier, bounds()),
                 std::optional(QPoint(100, 210)));
    }

    void ctrlAltMetaArrowsAreNotHandled() {
        const QPoint p(100, 200);
        QCOMPARE(nudgeCursor(p, Qt::Key_Right, Qt::ControlModifier, bounds()), std::nullopt);
        QCOMPARE(nudgeCursor(p, Qt::Key_Left, Qt::AltModifier, bounds()), std::nullopt);
        QCOMPARE(nudgeCursor(p, Qt::Key_Up, Qt::MetaModifier, bounds()), std::nullopt);
        QCOMPARE(nudgeCursor(p, Qt::Key_Down, Qt::ControlModifier | Qt::ShiftModifier, bounds()), std::nullopt);
        QCOMPARE(nudgeOnMonitors(p, Qt::Key_Right, Qt::ControlModifier, {bounds()}), std::nullopt);
        QCOMPARE(nudgeOnMonitors(p, Qt::Key_Right, Qt::ControlModifier, {bounds()}, bounds()), std::nullopt);
    }

    // Monitor-aware nudge. L-shaped layout: primary 1920x1080 at the origin, a second monitor
    // 1280x1024 on its right, top-aligned (gap below it: x >= 1920, y >= 1024), and a third
    // monitor 1920x1080 on the left of the primary (negative origin).
    void movesFreelyAcrossMonitorEdges() {
        const QList<QRect> mons = lLayout();
        QCOMPARE(nudgeOnMonitors(QPoint(1919, 500), Qt::Key_Right, Qt::NoModifier, mons), std::optional(QPoint(1920, 500)));
        QCOMPARE(nudgeOnMonitors(QPoint(0, 500), Qt::Key_Left, Qt::NoModifier, mons), std::optional(QPoint(-1, 500)));
        QCOMPARE(nudgeOnMonitors(QPoint(-1915, 0), Qt::Key_Left, Qt::ShiftModifier, mons), std::optional(QPoint(-1920, 0)));
        QCOMPARE(nudgeOnMonitors(QPoint(-1920, 1079), Qt::Key_Down, Qt::NoModifier, mons), std::optional(QPoint(-1920, 1079)));
    }

    void neverLandsInTheGapOfAnLShapedLayout() {
        const QList<QRect> mons = lLayout();
        // Down from the bottom row of the right monitor: the target (2000, 1024) is in the gap.
        QCOMPARE(nudgeOnMonitors(QPoint(2000, 1023), Qt::Key_Down, Qt::NoModifier, mons), std::optional(QPoint(2000, 1023)));
        QCOMPARE(nudgeOnMonitors(QPoint(2000, 1020), Qt::Key_Down, Qt::ShiftModifier, mons), std::optional(QPoint(2000, 1023)));
        // Right from the primary below the right monitor: target (1920, 1050) is in the gap.
        QCOMPARE(nudgeOnMonitors(QPoint(1919, 1050), Qt::Key_Right, Qt::NoModifier, mons), std::optional(QPoint(1919, 1050)));
        QCOMPARE(nudgeOnMonitors(QPoint(1915, 1050), Qt::Key_Right, Qt::ShiftModifier, mons), std::optional(QPoint(1919, 1050)));
        // Outer edges stay put.
        QCOMPARE(nudgeOnMonitors(QPoint(3199, 10), Qt::Key_Right, Qt::NoModifier, mons), std::optional(QPoint(3199, 10)));
        QCOMPARE(nudgeOnMonitors(QPoint(-1920, 10), Qt::Key_Left, Qt::NoModifier, mons), std::optional(QPoint(-1920, 10)));
        QCOMPARE(nudgeOnMonitors(QPoint(100, 0), Qt::Key_Up, Qt::NoModifier, mons), std::optional(QPoint(100, 0)));
    }

    void cursorOnNoMonitorUsesTheNearestOne() {
        // (2500, 1500) is in the gap; nearest is the right monitor (bottom row y = 1023).
        QCOMPARE(nudgeOnMonitors(QPoint(2500, 1500), Qt::Key_Left, Qt::NoModifier, lLayout()),
                 std::optional(QPoint(2499, 1023)));
        QCOMPARE(nudgeOnMonitors(QPoint(5, 5), Qt::Key_Left, Qt::NoModifier, {}), std::optional(QPoint(5, 5)));
    }

    void dragStaysOnItsStartMonitor() {
        const QList<QRect> mons = lLayout();
        const QRect primary(0, 0, 1920, 1080);
        QCOMPARE(nudgeOnMonitors(QPoint(1919, 500), Qt::Key_Right, Qt::NoModifier, mons, primary), std::optional(QPoint(1919, 500)));
        QCOMPARE(nudgeOnMonitors(QPoint(0, 500), Qt::Key_Left, Qt::ShiftModifier, mons, primary), std::optional(QPoint(0, 500)));
        QCOMPARE(nudgeOnMonitors(QPoint(100, 500), Qt::Key_Up, Qt::NoModifier, mons, primary), std::optional(QPoint(100, 499)));
        // Negative-origin start monitor.
        const QRect left(-1920, 0, 1920, 1080);
        QCOMPARE(nudgeOnMonitors(QPoint(-1, 500), Qt::Key_Right, Qt::NoModifier, mons, left), std::optional(QPoint(-1, 500)));
        QCOMPARE(nudgeOnMonitors(QPoint(-10, 500), Qt::Key_Right, Qt::ShiftModifier, mons, left), std::optional(QPoint(-1, 500)));
    }

    void dragClampsACursorAlreadyOutsideItsStartMonitor() {
        const QRect primary(0, 0, 1920, 1080);
        // Cursor on the right monitor: clamped to x = 1919 first, then moved, then clamped.
        QCOMPARE(nudgeOnMonitors(QPoint(2500, 300), Qt::Key_Left, Qt::NoModifier, lLayout(), primary),
                 std::optional(QPoint(1918, 300)));
        QCOMPARE(nudgeOnMonitors(QPoint(2500, 300), Qt::Key_Right, Qt::NoModifier, lLayout(), primary),
                 std::optional(QPoint(1919, 300)));
        QCOMPARE(nudgeOnMonitors(QPoint(-500, -40), Qt::Key_Down, Qt::NoModifier, lLayout(), primary),
                 std::optional(QPoint(0, 1)));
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
