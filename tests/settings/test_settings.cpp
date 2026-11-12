// Settings module tests: dialog round-trip, validation, file name preview, hotkey field.
#include "DetectApi.h"
#include "HotkeyEdit.h"
#include "SettingsApi.h"
#include "SettingsDialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QScopeGuard>
#include <QSpinBox>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>

using namespace aa;
using namespace aa::settings;

namespace {

// Every field set to a non-default value.
AppSettings nonDefaultSettings() {
    AppSettings s = AppSettings::defaults();
    s.startWithWindows = true;
    s.closeEditorAfterCopyOrSave = true;
    s.autoAnalyzeAfterCapture = true;
    s.firstRunDone = true;
    s.hotkeyRegion = QStringLiteral("Alt+Print");
    s.hotkeyFullScreen = QStringLiteral("Ctrl+Shift+F9");
    s.hotkeyAllMonitors = QString();  // disabled
    s.showMagnifier = false;
    s.editorMagnifier = false;
    s.arrowKeysMoveCursor = false;
    s.saveFolder = QStringLiteral("C:\\Temp\\shots");
    s.filenamePattern = QStringLiteral("shot_{yyyy}{MM}{dd}");
    s.defaultFormat = QStringLiteral("jpg");
    s.jpgQuality = 77;
    s.strokeColor = QColor(10, 20, 30);
    s.fillColor = QColor(40, 50, 60, 128);
    s.lineWidth = 7;
    s.fontFamily = QStringLiteral("Some Font That Is Not Installed");
    s.fontSize = 21;
    s.redactionStyle = RedactionStyle::SolidBox;
    s.detectionMode = DetectionMode::OcrRulesOnly;
    s.ollamaHost = QStringLiteral("http://example.invalid:1234");
    s.ollamaModel = QStringLiteral("custom-model:7b");
    s.think = false;
    s.timeoutSec = 123;
    s.maxSide = 2048;
    s.enabledCategories = {sensitiveCategories().at(0), sensitiveCategories().at(2)};
    s.padding = 9;
    s.tightBoxes = false;
    s.wrappedValues = false;
    s.pixelSize = 17;
    s.boxColor = QColor(200, 100, 0);
    s.customRules = {CustomRule{QStringLiteral("TICKET-(\\d+)"), sensitiveCategories().at(1), 1},
                     CustomRule{QStringLiteral("secret\\w*"), QStringLiteral("other"), 0}};
    return s;
}

void compareAll(const AppSettings& a, const AppSettings& b) {
    QCOMPARE(a.startWithWindows, b.startWithWindows);
    QCOMPARE(a.closeEditorAfterCopyOrSave, b.closeEditorAfterCopyOrSave);
    QCOMPARE(a.autoAnalyzeAfterCapture, b.autoAnalyzeAfterCapture);
    QCOMPARE(a.firstRunDone, b.firstRunDone);
    QCOMPARE(a.hotkeyRegion, b.hotkeyRegion);
    QCOMPARE(a.hotkeyFullScreen, b.hotkeyFullScreen);
    QCOMPARE(a.hotkeyAllMonitors, b.hotkeyAllMonitors);
    QCOMPARE(a.showMagnifier, b.showMagnifier);
    QCOMPARE(a.editorMagnifier, b.editorMagnifier);
    QCOMPARE(a.arrowKeysMoveCursor, b.arrowKeysMoveCursor);
    QCOMPARE(a.saveFolder, b.saveFolder);
    QCOMPARE(a.filenamePattern, b.filenamePattern);
    QCOMPARE(a.defaultFormat, b.defaultFormat);
    QCOMPARE(a.jpgQuality, b.jpgQuality);
    QCOMPARE(a.strokeColor, b.strokeColor);
    QCOMPARE(a.fillColor, b.fillColor);
    QCOMPARE(a.lineWidth, b.lineWidth);
    QCOMPARE(a.fontFamily, b.fontFamily);
    QCOMPARE(a.fontSize, b.fontSize);
    QCOMPARE(a.redactionStyle, b.redactionStyle);
    QCOMPARE(a.detectionMode, b.detectionMode);
    QCOMPARE(a.ollamaHost, b.ollamaHost);
    QCOMPARE(a.ollamaModel, b.ollamaModel);
    QCOMPARE(a.think, b.think);
    QCOMPARE(a.timeoutSec, b.timeoutSec);
    QCOMPARE(a.maxSide, b.maxSide);
    QCOMPARE(a.enabledCategories, b.enabledCategories);
    QCOMPARE(a.padding, b.padding);
    QCOMPARE(a.tightBoxes, b.tightBoxes);
    QCOMPARE(a.wrappedValues, b.wrappedValues);
    QCOMPARE(a.pixelSize, b.pixelSize);
    QCOMPARE(a.boxColor, b.boxColor);
    QCOMPARE(a.customRules.size(), b.customRules.size());
    for (int k = 0; k < a.customRules.size(); ++k) {
        QCOMPARE(a.customRules[k].pattern, b.customRules[k].pattern);
        QCOMPARE(a.customRules[k].category, b.customRules[k].category);
        QCOMPARE(a.customRules[k].group, b.customRules[k].group);
    }
}

}  // namespace

class TestSettings : public QObject {
    Q_OBJECT
private slots:
    void roundTripKeepsEveryField() {
        const AppSettings in = nonDefaultSettings();
        SettingsDialog dialog(in, nullptr, false);
        compareAll(dialog.values(), in);
        QVERIFY(dialog.validationError().isEmpty());
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Accepted));
    }

    void tightBoxesCheckbox() {
        QVERIFY(AppSettings::defaults().tightBoxes);
        AppSettings in = AppSettings::defaults();
        SettingsDialog dialog(in, nullptr, false);
        auto* box = dialog.findChild<QCheckBox*>(QStringLiteral("tightBoxes"));
        QVERIFY(box);
        QVERIFY(box->isChecked());
        box->setChecked(false);
        QVERIFY(!dialog.values().tightBoxes);
        in.tightBoxes = false;
        SettingsDialog off(in, nullptr, false);
        QVERIFY(!off.findChild<QCheckBox*>(QStringLiteral("tightBoxes"))->isChecked());
    }

    void wrappedValuesCheckbox() {
        QVERIFY(AppSettings::defaults().wrappedValues);
        AppSettings in = AppSettings::defaults();
        SettingsDialog dialog(in, nullptr, false);
        auto* box = dialog.findChild<QCheckBox*>(QStringLiteral("wrappedValues"));
        QVERIFY(box);
        QVERIFY(box->isChecked());
        box->setChecked(false);
        QVERIFY(!dialog.values().wrappedValues);
        in.wrappedValues = false;
        SettingsDialog off(in, nullptr, false);
        QVERIFY(!off.findChild<QCheckBox*>(QStringLiteral("wrappedValues"))->isChecked());
        QVERIFY(!detectOptionsFrom(in).wrappedValues);
    }

    void precisionCheckboxes() {
        QVERIFY(AppSettings::defaults().editorMagnifier);
        QVERIFY(AppSettings::defaults().arrowKeysMoveCursor);
        AppSettings in = AppSettings::defaults();
        SettingsDialog dialog(in, nullptr, false);
        auto* magnifier = dialog.findChild<QCheckBox*>(QStringLiteral("editorMagnifier"));
        auto* arrows = dialog.findChild<QCheckBox*>(QStringLiteral("arrowKeysMoveCursor"));
        QVERIFY(magnifier && arrows);
        QVERIFY(magnifier->isChecked() && arrows->isChecked());
        magnifier->setChecked(false);
        arrows->setChecked(false);
        QVERIFY(!dialog.values().editorMagnifier);
        QVERIFY(!dialog.values().arrowKeysMoveCursor);
    }

    void roundTripKeepsDefaults() {
        const AppSettings in = AppSettings::defaults();
        SettingsDialog dialog(in, nullptr, false);
        compareAll(dialog.values(), in);
        QVERIFY2(dialog.validationError().isEmpty(), qPrintable(dialog.validationError()));
    }

    void invalidRegexRejectedOnOk() {
        AppSettings in = nonDefaultSettings();
        in.customRules.append(CustomRule{QStringLiteral("(unclosed"), QStringLiteral("other"), 0});
        SettingsDialog dialog(in, nullptr, false);
        QVERIFY(dialog.validationError().contains(QStringLiteral("(unclosed")));
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Rejected));
        auto* error = dialog.findChild<QLabel*>(QStringLiteral("errorLabel"));
        QVERIFY(error);
        QVERIFY(!error->isHidden());
    }

    void missingGroupRejected() {
        QVERIFY(!customRuleError(CustomRule{QStringLiteral("a(b)"), QStringLiteral("other"), 2}).isEmpty());
        QVERIFY(customRuleError(CustomRule{QStringLiteral("a(b)"), QStringLiteral("other"), 1}).isEmpty());
        QVERIFY(customRuleError(CustomRule{QStringLiteral("\\p{L}+"), QStringLiteral("other"), 0}).isEmpty());
    }

    void duplicateHotkeysRejected() {
        AppSettings in = nonDefaultSettings();
        in.hotkeyFullScreen = in.hotkeyRegion;
        SettingsDialog dialog(in, nullptr, false);
        QVERIFY(dialog.validationError().contains(QStringLiteral("Hotkeys")));
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Rejected));
    }

    void ruleTestHighlightsMatches() {
        SettingsDialog dialog(nonDefaultSettings(), nullptr, false);
        auto* input = dialog.findChild<QLineEdit*>(QStringLiteral("ruleTestInput"));
        auto* result = dialog.findChild<QLabel*>(QStringLiteral("ruleTestResult"));
        QVERIFY(input && result);
        input->setText(QStringLiteral("see TICKET-42 now"));
        // Group 1 only: the digits are highlighted, not "TICKET-".
        QVERIFY(result->text().contains(QStringLiteral(">42</span>")));
        QVERIFY(result->text().contains(QStringLiteral("1 match(es)")));
    }

    void enterInRuleTestFieldKeepsDialogOpen() {
        for (const Qt::Key key : {Qt::Key_Return, Qt::Key_Enter}) {
            SettingsDialog dialog(nonDefaultSettings(), nullptr, false);
            dialog.show();
            QVERIFY(QTest::qWaitForWindowExposed(&dialog));
            auto* input = dialog.findChild<QLineEdit*>(QStringLiteral("ruleTestInput"));
            QVERIFY(input);
            input->setFocus();
            input->setText(QStringLiteral("see TICKET-42 now"));
            QTest::keyClick(input, key);
            QVERIFY(dialog.isVisible());
            QVERIFY(dialog.result() != int(QDialog::Accepted));
        }
    }

    void enterInRulesTableKeepsDialogOpen() {
        for (const Qt::Key key : {Qt::Key_Return, Qt::Key_Enter}) {
            SettingsDialog dialog(nonDefaultSettings(), nullptr, false);
            dialog.show();
            QVERIFY(QTest::qWaitForWindowExposed(&dialog));
            auto* table = dialog.findChild<QTableWidget*>(QStringLiteral("customRules"));
            QVERIFY(table);
            QVERIFY(table->rowCount() > 0);
            dialog.activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(&dialog));
            table->setFocus();
            table->setCurrentCell(0, 0);
            QCOMPARE(QApplication::focusWidget(), table);
            const auto editors = [table] {
                // A cell editor is a direct child of the viewport (unlike the line edit inside a
                // cell's spin box widget).
                return table->viewport()->findChildren<QLineEdit*>(Qt::FindDirectChildrenOnly).size();
            };
            QCOMPARE(editors(), 0);
            QTest::keyClick(table, key);
            QVERIFY(dialog.isVisible());
            QVERIFY(dialog.result() != int(QDialog::Accepted));
            // Enter starts editing the current cell instead.
            QCOMPARE(editors(), 1);
        }
    }

    void enterInRuleSpinBoxOpensNoEditor() {
        for (const Qt::Key key : {Qt::Key_Return, Qt::Key_Enter}) {
            SettingsDialog dialog(nonDefaultSettings(), nullptr, false);
            dialog.show();
            QVERIFY(QTest::qWaitForWindowExposed(&dialog));
            dialog.activateWindow();
            QVERIFY(QTest::qWaitForWindowActive(&dialog));
            auto* table = dialog.findChild<QTableWidget*>(QStringLiteral("customRules"));
            QVERIFY(table);
            QVERIFY(table->rowCount() > 0);
            table->setCurrentCell(0, 0);  // current item in another column than the spin box
            auto* spin = qobject_cast<QSpinBox*>(table->cellWidget(0, 2));
            QVERIFY(spin);
            spin->setFocus();
            QTest::keyClick(spin, key);
            QVERIFY(dialog.isVisible());
            QVERIFY(dialog.result() != int(QDialog::Accepted));
            QCOMPARE(table->viewport()->findChildren<QLineEdit*>(Qt::FindDirectChildrenOnly).size(), 0);
        }
    }

    void enterInOtherFieldStillAccepts() {
        for (const Qt::Key key : {Qt::Key_Return, Qt::Key_Enter}) {
            SettingsDialog dialog(nonDefaultSettings(), nullptr, false);
            dialog.show();
            QVERIFY(QTest::qWaitForWindowExposed(&dialog));
            auto* host = dialog.findChild<QLineEdit*>(QStringLiteral("ollamaHost"));
            QVERIFY(host);
            host->setFocus();
            QTest::keyClick(host, key);
            QCOMPARE(dialog.result(), int(QDialog::Accepted));
            QVERIFY(!dialog.isVisible());
        }
    }

    void filenamePreviewExpandsTokens() {
        const QDateTime t(QDate(2026, 3, 4), QTime(5, 6, 7));
        QCOMPARE(previewFileName(QStringLiteral("{yyyy}-{MM}-{dd}_{HH}-{mm}-{ss}"), QStringLiteral("png"), t),
                 QStringLiteral("2026-03-04_05-06-07.png"));
        QCOMPARE(previewFileName(QStringLiteral("a:b_{yyyy}"), QStringLiteral("jpg"), t), QStringLiteral("a_b_2026.jpg"));

        SettingsDialog dialog(AppSettings::defaults(), nullptr, false);
        auto* pattern = dialog.findChild<QLineEdit*>(QStringLiteral("filenamePattern"));
        auto* preview = dialog.findChild<QLabel*>(QStringLiteral("filenamePreview"));
        QVERIFY(pattern && preview);
        pattern->setText(QStringLiteral("shot_{yyyy}"));
        const QString year = QString::number(QDate::currentDate().year());
        QVERIFY2(preview->text().startsWith(QStringLiteral("shot_") + year), qPrintable(preview->text()));
        QVERIFY(preview->text().endsWith(QStringLiteral(".png")));
        QVERIFY(!preview->text().contains(QLatin1Char('{')));
    }

    void hotkeyValidation() {
        QVERIFY(hotkeyError(QStringLiteral("Print")).isEmpty());
        QVERIFY(hotkeyError(QStringLiteral("F9")).isEmpty());
        QVERIFY(hotkeyError(QStringLiteral("F24")).isEmpty());
        QVERIFY(hotkeyError(QStringLiteral("Shift+A")).isEmpty());
        QVERIFY(hotkeyError(QStringLiteral("Meta+Print")).isEmpty());
        QVERIFY(!hotkeyError(QStringLiteral("A")).isEmpty());       // bare letter: no modifier
        QVERIFY(!hotkeyError(QStringLiteral("Space")).isEmpty());
        QVERIFY(!hotkeyError(QStringLiteral("Ctrl+A,B")).isEmpty());  // not a single key

        AppSettings in = nonDefaultSettings();
        in.hotkeyAllMonitors = QStringLiteral("A");
        SettingsDialog dialog(in, nullptr, false);
        QVERIFY(dialog.validationError().contains(QStringLiteral("modifier")));
        dialog.accept();
        QCOMPARE(dialog.result(), int(QDialog::Rejected));
    }

    void hotkeyEditOutputParses() {
        HotkeyEdit edit;
        const QList<QPair<Qt::Key, Qt::KeyboardModifiers>> keys = {
            {Qt::Key_Print, Qt::NoModifier},
            {Qt::Key_Print, Qt::ControlModifier | Qt::ShiftModifier},
            {Qt::Key_F5, Qt::AltModifier},
            {Qt::Key_S, Qt::ControlModifier | Qt::AltModifier},
            {Qt::Key_Print, Qt::MetaModifier}};
        for (const auto& [key, mods] : keys) {
            edit.recordKey(key, mods);
            QVERIFY2(!edit.sequence().isEmpty(), "no sequence recorded");
            QVERIFY2(hotkeyError(edit.sequence()).isEmpty(), qPrintable(edit.sequence()));
        }
    }

    void hotkeyEditRecordsPrintScreen() {
        HotkeyEdit edit;
        // Windows delivers PrintScreen as a key release only.
        QTest::keyRelease(&edit, Qt::Key_Print, Qt::ControlModifier);
        QCOMPARE(edit.sequence(), QStringLiteral("Ctrl+Print"));
        QTest::keyClick(&edit, Qt::Key_Backspace);
        QCOMPARE(edit.sequence(), QString());
        QTest::keyClick(&edit, Qt::Key_F9, Qt::ShiftModifier);
        QCOMPARE(edit.sequence(), QStringLiteral("Shift+F9"));
        edit.setSequence(QStringLiteral("Print"));
        QCOMPARE(edit.text(), QStringLiteral("Print"));
    }

    void settingsWindowIsNonModalAndSingle() {
        // An application-modal settings window blocked the capture overlay and the editors
        // (bug reported 2026-11-12, docs/PLAN.md section 3.14).
        QTemporaryDir appData;
        QVERIFY(appData.isValid());
        const QByteArray oldAppData = qgetenv("APPDATA");
        qputenv("APPDATA", QFile::encodeName(appData.path()));
        const auto restore = qScopeGuard([&] { qputenv("APPDATA", oldAppData); });

        const auto visibleDialogs = [] {
            QList<SettingsDialog*> list;
            for (QWidget* w : QApplication::topLevelWidgets())
                if (auto* d = qobject_cast<SettingsDialog*>(w); d && d->isVisible()) list << d;
            return list;
        };

        int calls = 0;
        AppSettings received;
        const AppSettings in = nonDefaultSettings();  // OCR + rules only: no model fetch
        showSettingsDialog(in, [&](const AppSettings& s) {
            ++calls;
            received = s;
        });
        QCOMPARE(visibleDialogs().size(), 1);
        QPointer<SettingsDialog> dialog = visibleDialogs().first();
        QVERIFY(!dialog->isModal());
        QCOMPARE(dialog->windowModality(), Qt::NonModal);
        QVERIFY(!QApplication::activeModalWidget());  // no other window is blocked

        // A second request brings the open window forward; its own callback is ignored.
        showSettingsDialog(AppSettings::defaults(), [&](const AppSettings&) { calls += 100; });
        QCOMPARE(visibleDialogs().size(), 1);
        QCOMPARE(visibleDialogs().first(), dialog.data());

        // OK: callback with the edited values, saved to %APPDATA%, window deleted.
        dialog->accept();
        QCOMPARE(calls, 1);
        compareAll(received, in);
        const AppSettings saved = AppSettings::load();
        QCOMPARE(saved.ollamaModel, in.ollamaModel);
        QCOMPARE(saved.jpgQuality, in.jpgQuality);
        QTRY_VERIFY(dialog.isNull());

        // Cancel: no callback.
        showSettingsDialog(AppSettings::defaults(), [&](const AppSettings&) { ++calls; });
        QCOMPARE(visibleDialogs().size(), 1);
        dialog = visibleDialogs().first();
        dialog->reject();
        QCOMPARE(calls, 1);
        QTRY_VERIFY(dialog.isNull());
    }
};

QTEST_MAIN(TestSettings)
#include "test_settings.moc"
