// Hotkey parsing (QKeySequence portable text to virtual-key + modifiers) and matching.
#include "HotkeyMatcher.h"

#include <QTest>

#include <windows.h>

using namespace aa;
using namespace aa::capture;

class TestHotkeys : public QObject {
    Q_OBJECT

private:
    static HotkeyMatcher defaultMatcher() {
        HotkeyMatcher m;
        m.setBindings({
            {*parseHotkey("Print"), CaptureMode::Region},
            {*parseHotkey("Ctrl+Print"), CaptureMode::FullScreen},
            {*parseHotkey("Shift+Print"), CaptureMode::AllMonitors},
        });
        return m;
    }

private slots:
    void parse_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<uint>("vk");
        QTest::addColumn<uint>("mods");
        QTest::newRow("Print") << "Print" << uint(VK_SNAPSHOT) << uint(ModNone);
        QTest::newRow("Ctrl+Print") << "Ctrl+Print" << uint(VK_SNAPSHOT) << uint(ModCtrl);
        QTest::newRow("Shift+Print") << "Shift+Print" << uint(VK_SNAPSHOT) << uint(ModShift);
        QTest::newRow("Ctrl+Alt+F5") << "Ctrl+Alt+F5" << uint(VK_F5) << uint(ModCtrl | ModAlt);
        QTest::newRow("Meta+Shift+S") << "Meta+Shift+S" << uint('S') << uint(ModWin | ModShift);
        QTest::newRow("letter") << "A" << uint('A') << uint(ModNone);
        QTest::newRow("digit") << "Ctrl+7" << uint('7') << uint(ModCtrl);
        QTest::newRow("F24") << "F24" << uint(VK_F24) << uint(ModNone);
        QTest::newRow("Pause") << "Alt+Pause" << uint(VK_PAUSE) << uint(ModAlt);
        QTest::newRow("spaces") << "  Print  " << uint(VK_SNAPSHOT) << uint(ModNone);
    }
    void parse() {
        QFETCH(QString, text);
        QFETCH(uint, vk);
        QFETCH(uint, mods);
        QString error;
        const auto hk = parseHotkey(text, &error);
        QVERIFY2(hk.has_value(), qPrintable(error));
        QCOMPARE(hk->vk, vk);
        QCOMPARE(hk->modifiers, mods);
    }

    void parseInvalid_data() {
        QTest::addColumn<QString>("text");
        QTest::newRow("empty") << "";
        QTest::newRow("blank") << "   ";
        QTest::newRow("garbage") << "NotAKey";
        QTest::newRow("two chords") << "Ctrl+A, B";
        QTest::newRow("modifier only") << "Ctrl+";
    }
    void parseInvalid() {
        QFETCH(QString, text);
        QString error;
        QVERIFY(!parseHotkey(text, &error).has_value());
        QVERIFY(!error.isEmpty());
    }

    void matchConfigured() {
        HotkeyMatcher m = defaultMatcher();
        HotkeyDecision d = m.keyDown(VK_SNAPSHOT, ModNone);
        QVERIFY(d.swallow);
        QCOMPARE(d.trigger, std::optional(CaptureMode::Region));
        QVERIFY(m.keyUp(VK_SNAPSHOT).swallow);

        d = m.keyDown(VK_SNAPSHOT, ModCtrl);
        QVERIFY(d.swallow);
        QCOMPARE(d.trigger, std::optional(CaptureMode::FullScreen));
        QVERIFY(m.keyUp(VK_SNAPSHOT).swallow);

        d = m.keyDown(VK_SNAPSHOT, ModShift);
        QCOMPARE(d.trigger, std::optional(CaptureMode::AllMonitors));
        QVERIFY(m.keyUp(VK_SNAPSHOT).swallow);
    }

    void autoRepeatFiresOnce() {
        HotkeyMatcher m = defaultMatcher();
        QVERIFY(m.keyDown(VK_SNAPSHOT, ModNone).trigger.has_value());
        const HotkeyDecision repeat = m.keyDown(VK_SNAPSHOT, ModNone);
        QVERIFY(repeat.swallow);
        QVERIFY(!repeat.trigger.has_value());
        QVERIFY(m.keyUp(VK_SNAPSHOT).swallow);
        QVERIFY(!m.keyUp(VK_SNAPSHOT).swallow);  // only the matching key-up
        QVERIFY(m.keyDown(VK_SNAPSHOT, ModNone).trigger.has_value());
    }

    void unconfiguredPassesThrough() {
        HotkeyMatcher m = defaultMatcher();
        // Alt+PrtSc is a Windows shortcut: not configured, so not swallowed.
        HotkeyDecision d = m.keyDown(VK_SNAPSHOT, ModAlt);
        QVERIFY(!d.swallow);
        QVERIFY(!d.trigger.has_value());
        QVERIFY(!m.keyUp(VK_SNAPSHOT).swallow);
        // Modifiers must match exactly.
        QVERIFY(!m.keyDown(VK_SNAPSHOT, ModCtrl | ModShift).swallow);
        // Other keys.
        QVERIFY(!m.keyDown('A', ModNone).swallow);
        QVERIFY(!m.keyUp('A').swallow);
        QVERIFY(!m.keyDown(VK_CONTROL, ModCtrl).swallow);
    }

    void replaceBindings() {
        HotkeyMatcher m = defaultMatcher();
        m.setBindings({{*parseHotkey("Ctrl+Shift+X"), CaptureMode::Region}});
        QVERIFY(!m.keyDown(VK_SNAPSHOT, ModNone).swallow);
        const HotkeyDecision d = m.keyDown('X', ModCtrl | ModShift);
        QVERIFY(d.swallow);
        QCOMPARE(d.trigger, std::optional(CaptureMode::Region));
        m.setBindings({});
        QVERIFY(!m.keyDown('X', ModCtrl | ModShift).swallow);
    }
};

QTEST_GUILESS_MAIN(TestHotkeys)
#include "test_hotkeys.moc"
