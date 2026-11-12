#pragma once
// Settings dialog (tabs: General, Hotkeys, Output, Editor, Detection). Implements the dialog
// behind SettingsApi.h. It edits a copy of AppSettings; values() returns the edited copy.

#include "AppSettings.h"

#include <QColor>
#include <QDateTime>
#include <QDialog>
#include <QHash>
#include <QPointer>
#include <QSet>

class QThread;

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTableWidget;

namespace aa::ui {
class ColorButton;
}

namespace aa::settings {

class HotkeyEdit;
class SettingsDialog;

// Background Ollama model-list requests (internal, see SettingsDialog.cpp).
struct ModelFetch {
    static void start(SettingsDialog* dialog, int request, const QString& host);
    static QHash<quint64, QPointer<SettingsDialog>>& dialogs();
    static QSet<QThread*>& threads();
};

// File name shown by the Output tab preview: pattern expanded at `time` + "." + format.
QString previewFileName(const QString& pattern, const QString& format, const QDateTime& time);

// Checks an enabled hotkey (non-empty QKeySequence portable text) with the capture module's
// parser. Returns an empty string when valid. A key without modifier is only allowed for
// PrintScreen and F1-F24, because the capture hook swallows it system-wide.
QString hotkeyError(const QString& text);

// Checks a custom rule. Returns an empty string when valid, otherwise a short error message
// (invalid pattern, or `group` larger than the number of capture groups).
QString customRuleError(const CustomRule& rule);

class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    // `fetchModels`: start a background GET /api/tags to fill the model list (off in tests).
    explicit SettingsDialog(const AppSettings& settings, QWidget* parent = nullptr, bool fetchModels = true);

    // The settings as currently shown (the input settings with every edited field replaced).
    AppSettings values() const;
    // Empty when the shown values can be accepted, otherwise the first problem found.
    QString validationError() const;

public slots:
    // Validates first: on error, shows it, selects the tab and stays open.
    void accept() override;
    void done(int result) override;
    void refreshModels();

protected:
    // Keeps Return/Enter in the custom-rule test field and rules table from closing the dialog.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    friend struct ModelFetch;
    QWidget* buildGeneralTab();
    QWidget* buildHotkeysTab();
    QWidget* buildOutputTab();
    QWidget* buildEditorTab();
    QWidget* buildDetectionTab();
    ui::ColorButton* makeColorButton(const QString& title, const QColor& color, bool allowNone, bool allowAlpha);
    void addRuleRow(const CustomRule& rule);
    CustomRule ruleAt(int row) const;
    QVector<CustomRule> rules() const;
    void updatePreview();
    void updateRuleTest();
    void updateModeWidgets();
    void setModels(const QStringList& models, const QString& error);

    AppSettings base_;
    int modelRequest_ = 0;

    QTabWidget* tabs_ = nullptr;
    QLabel* errorLabel_ = nullptr;

    // General
    QCheckBox* startWithWindows_ = nullptr;
    QCheckBox* closeAfterOutput_ = nullptr;
    QCheckBox* autoAnalyze_ = nullptr;
    QCheckBox* showMagnifier_ = nullptr;
    QCheckBox* arrowKeysMoveCursor_ = nullptr;
    QCheckBox* editorMagnifier_ = nullptr;
    // Hotkeys
    HotkeyEdit* hotkeyRegion_ = nullptr;
    HotkeyEdit* hotkeyFullScreen_ = nullptr;
    HotkeyEdit* hotkeyAllMonitors_ = nullptr;
    // Output
    QLineEdit* saveFolder_ = nullptr;
    QLineEdit* filenamePattern_ = nullptr;
    QLabel* filenamePreview_ = nullptr;
    QComboBox* format_ = nullptr;
    QSpinBox* jpgQuality_ = nullptr;
    // Editor
    ui::ColorButton* strokeColor_ = nullptr;
    ui::ColorButton* fillColor_ = nullptr;
    QSpinBox* lineWidth_ = nullptr;
    QComboBox* fontFamily_ = nullptr;
    QSpinBox* fontSize_ = nullptr;
    QComboBox* redactionStyle_ = nullptr;
    // Detection
    QComboBox* mode_ = nullptr;
    QLineEdit* host_ = nullptr;
    QComboBox* model_ = nullptr;
    QPushButton* refreshModels_ = nullptr;
    QLabel* modelStatus_ = nullptr;
    QCheckBox* think_ = nullptr;
    QSpinBox* timeout_ = nullptr;
    QSpinBox* maxSide_ = nullptr;
    QListWidget* categories_ = nullptr;
    QSpinBox* padding_ = nullptr;
    QCheckBox* tightBoxes_ = nullptr;
    QCheckBox* wrappedValues_ = nullptr;
    QSpinBox* pixelSize_ = nullptr;
    ui::ColorButton* boxColor_ = nullptr;
    QTableWidget* rules_ = nullptr;
    QLineEdit* ruleTestInput_ = nullptr;
    QLabel* ruleTestResult_ = nullptr;
};

}  // namespace aa::settings
