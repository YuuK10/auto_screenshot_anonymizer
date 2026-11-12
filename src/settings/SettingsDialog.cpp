#include "SettingsDialog.h"

#include "ColorButton.h"
#include "DetectApi.h"
#include "Dialogs.h"
#include "FileNames.h"
#include "HotkeyEdit.h"
#include "HotkeyMatcher.h"
#include "Icons.h"
#include "SettingsApi.h"
#include "Theme.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QDeadlineTimer>
#include <QDialogButtonBox>
#include <QHash>
#include <QMutex>
#include <QSet>
#include <QFileDialog>
#include <QFontComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QThread>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <optional>

#include <windows.h>

namespace aa::settings {

namespace {

enum Tab { GeneralTab, HotkeysTab, OutputTab, EditorTab, DetectionTab };
enum RuleColumn { PatternCol, CategoryCol, GroupCol };

const auto kRegexOptions = QRegularExpression::UseUnicodePropertiesOption;  // same as src/detect/Rules.cpp

QStringList ruleCategories() {
    QStringList list = sensitiveCategories();
    if (!list.contains(QStringLiteral("other"))) list << QStringLiteral("other");
    return list;
}

}  // namespace

QString previewFileName(const QString& pattern, const QString& format, const QDateTime& time) {
    return aa::expandFilenamePattern(pattern, time) + QLatin1Char('.') + format;
}

QString hotkeyError(const QString& text) {
    QString parseError;
    const std::optional<capture::Hotkey> key = capture::parseHotkey(text, &parseError);
    if (!key) return parseError.isEmpty() ? QStringLiteral("not a valid key combination") : parseError;
    // The capture hook swallows the key system-wide: a bare letter would stop working everywhere.
    const bool standalone = key->vk == VK_SNAPSHOT || (key->vk >= VK_F1 && key->vk <= VK_F24);
    if (key->modifiers == capture::ModNone && !standalone)
        return QStringLiteral("%1 needs a modifier (Ctrl, Alt, Shift or Win); only PrintScreen and F1-F24 "
                              "may be used alone")
            .arg(text);
    return {};
}

QString customRuleError(const CustomRule& rule) {
    if (rule.pattern.isEmpty()) return QStringLiteral("empty pattern");
    const QRegularExpression re(rule.pattern, kRegexOptions);
    if (!re.isValid())
        return QStringLiteral("invalid pattern: %1 (at offset %2)").arg(re.errorString()).arg(re.patternErrorOffset());
    if (rule.group < 0 || rule.group > re.captureCount())
        return QStringLiteral("group %1 does not exist (the pattern has %2)").arg(rule.group).arg(re.captureCount());
    return {};
}

SettingsDialog::SettingsDialog(const AppSettings& settings, QWidget* parent, bool fetchModels)
    : QDialog(parent), base_(settings) {
    setWindowTitle(QStringLiteral("Auto Anonymizer Settings"));
    tabs_ = new QTabWidget(this);
    tabs_->setDocumentMode(true);
    tabs_->addTab(buildGeneralTab(), ui::icon(ui::Icon::Settings), QStringLiteral("General"));
    tabs_->addTab(buildHotkeysTab(), ui::icon(ui::Icon::Keyboard), QStringLiteral("Hotkeys"));
    tabs_->addTab(buildOutputTab(), ui::icon(ui::Icon::Save), QStringLiteral("Output"));
    tabs_->addTab(buildEditorTab(), ui::icon(ui::Icon::Pen), QStringLiteral("Editor"));
    tabs_->addTab(buildDetectionTab(), ui::icon(ui::Icon::Analyze), QStringLiteral("Detection"));

    errorLabel_ = new QLabel(this);
    errorLabel_->setObjectName(QStringLiteral("errorLabel"));
    ui::setTextRole(errorLabel_, ui::TextRole::Danger);
    errorLabel_->setWordWrap(true);
    errorLabel_->hide();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &SettingsDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &SettingsDialog::reject);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(tabs_);
    layout->addWidget(errorLabel_);
    layout->addWidget(buttons);

    updatePreview();
    updateRuleTest();
    updateModeWidgets();
    if (fetchModels && base_.detectionMode == DetectionMode::Ollama) refreshModels();
}

// ---------------------------------------------------------------- tabs

QWidget* SettingsDialog::buildGeneralTab() {
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);
    startWithWindows_ = new QCheckBox(QStringLiteral("Start with Windows"));
    startWithWindows_->setChecked(base_.startWithWindows);
    closeAfterOutput_ = new QCheckBox(QStringLiteral("Close the editor after copy or save"));
    closeAfterOutput_->setChecked(base_.closeEditorAfterCopyOrSave);
    autoAnalyze_ = new QCheckBox(QStringLiteral("Analyze automatically after a capture"));
    autoAnalyze_->setChecked(base_.autoAnalyzeAfterCapture);
    showMagnifier_ = new QCheckBox(QStringLiteral("Show the magnifier during region capture"));
    showMagnifier_->setChecked(base_.showMagnifier);
    editorMagnifier_ = new QCheckBox(QStringLiteral("Show the magnifier while drawing in the editor"));
    editorMagnifier_->setObjectName(QStringLiteral("editorMagnifier"));
    editorMagnifier_->setChecked(base_.editorMagnifier);
    arrowKeysMoveCursor_ = new QCheckBox(QStringLiteral("Arrow keys move the cursor by one pixel (capture and drawing)"));
    arrowKeysMoveCursor_->setObjectName(QStringLiteral("arrowKeysMoveCursor"));
    arrowKeysMoveCursor_->setToolTip(QStringLiteral("Shift+arrow moves 10 pixels."));
    arrowKeysMoveCursor_->setChecked(base_.arrowKeysMoveCursor);
    for (QWidget* w : {static_cast<QWidget*>(startWithWindows_), static_cast<QWidget*>(closeAfterOutput_),
                       static_cast<QWidget*>(autoAnalyze_), static_cast<QWidget*>(showMagnifier_),
                       static_cast<QWidget*>(editorMagnifier_), static_cast<QWidget*>(arrowKeysMoveCursor_)})
        layout->addWidget(w);
    layout->addStretch();
    return page;
}

QWidget* SettingsDialog::buildHotkeysTab() {
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);
    auto row = [&](HotkeyEdit*& edit, const QString& value, const QString& name, const QString& label) {
        edit = new HotkeyEdit;
        edit->setObjectName(name);
        edit->setSequence(value);
        auto* clear = new QToolButton;
        clear->setIcon(ui::icon(ui::Icon::Cancel));
        clear->setAutoRaise(true);
        clear->setToolTip(QStringLiteral("Clear (disables this hotkey)"));
        connect(clear, &QToolButton::clicked, edit, &HotkeyEdit::clearSequence);
        auto* box = new QHBoxLayout;
        box->addWidget(edit, 1);
        box->addWidget(clear);
        form->addRow(label, box);
    };
    row(hotkeyRegion_, base_.hotkeyRegion, QStringLiteral("hotkeyRegion"), QStringLiteral("Region:"));
    row(hotkeyFullScreen_, base_.hotkeyFullScreen, QStringLiteral("hotkeyFullScreen"), QStringLiteral("Full screen:"));
    row(hotkeyAllMonitors_, base_.hotkeyAllMonitors, QStringLiteral("hotkeyAllMonitors"),
        QStringLiteral("All monitors:"));
    auto* help = new QLabel(QStringLiteral(
        "Click a field and press the key combination (PrintScreen is supported). "
        "Backspace or Clear disables the hotkey."));
    help->setWordWrap(true);
    ui::setTextRole(help, ui::TextRole::Muted);
    form->addRow(help);
    return page;
}

QWidget* SettingsDialog::buildOutputTab() {
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);

    saveFolder_ = new QLineEdit(base_.saveFolder);
    saveFolder_->setObjectName(QStringLiteral("saveFolder"));
    auto* browse = new QPushButton(ui::icon(ui::Icon::Folder), QStringLiteral("Browse..."));
    connect(browse, &QPushButton::clicked, this, [this] {
        // Window-modal: blocks this window only, never a capture or an editor (ui/Dialogs.h).
        const QString dir = ui::pickExistingDirectory(this, QStringLiteral("Quick-save folder"), saveFolder_->text());
        if (!dir.isEmpty()) saveFolder_->setText(QDir::toNativeSeparators(dir));
    });
    auto* folderRow = new QHBoxLayout;
    folderRow->addWidget(saveFolder_, 1);
    folderRow->addWidget(browse);
    form->addRow(QStringLiteral("Quick-save folder:"), folderRow);

    filenamePattern_ = new QLineEdit(base_.filenamePattern);
    filenamePattern_->setObjectName(QStringLiteral("filenamePattern"));
    form->addRow(QStringLiteral("File name pattern:"), filenamePattern_);
    filenamePreview_ = new QLabel;
    filenamePreview_->setObjectName(QStringLiteral("filenamePreview"));
    filenamePreview_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(QStringLiteral("Preview:"), filenamePreview_);
    auto* tokens = new QLabel(QStringLiteral("Tokens: {yyyy} {MM} {dd} {HH} {mm} {ss}"));
    ui::setTextRole(tokens, ui::TextRole::Muted);
    form->addRow(QString(), tokens);

    format_ = new QComboBox;
    format_->addItem(QStringLiteral("PNG"), QStringLiteral("png"));
    format_->addItem(QStringLiteral("JPG"), QStringLiteral("jpg"));
    format_->setCurrentIndex(base_.defaultFormat.compare(QLatin1String("jpg"), Qt::CaseInsensitive) == 0 ? 1 : 0);
    form->addRow(QStringLiteral("Default format:"), format_);

    jpgQuality_ = new QSpinBox;
    jpgQuality_->setRange(1, 100);
    jpgQuality_->setValue(base_.jpgQuality);
    form->addRow(QStringLiteral("JPG quality:"), jpgQuality_);

    connect(filenamePattern_, &QLineEdit::textChanged, this, &SettingsDialog::updatePreview);
    connect(format_, &QComboBox::currentIndexChanged, this, &SettingsDialog::updatePreview);
    return page;
}

QWidget* SettingsDialog::buildEditorTab() {
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);
    strokeColor_ = makeColorButton(QStringLiteral("Stroke color"), base_.strokeColor, false, true);
    fillColor_ = makeColorButton(QStringLiteral("Fill color"), base_.fillColor, true, true);
    form->addRow(QStringLiteral("Stroke color:"), strokeColor_);
    form->addRow(QStringLiteral("Fill color:"), fillColor_);

    lineWidth_ = new QSpinBox;
    lineWidth_->setRange(1, 50);
    lineWidth_->setValue(base_.lineWidth);
    form->addRow(QStringLiteral("Line width:"), lineWidth_);

    // Font list with previews. Editable and filled with setEditText, so a stored family that is
    // not installed is kept as typed.
    auto* fontCombo = new QFontComboBox;
    fontCombo->setEditable(true);
    fontCombo->setEditText(base_.fontFamily);
    fontFamily_ = fontCombo;
    form->addRow(QStringLiteral("Font:"), fontFamily_);

    fontSize_ = new QSpinBox;
    fontSize_->setRange(4, 200);
    fontSize_->setValue(base_.fontSize);
    form->addRow(QStringLiteral("Font size:"), fontSize_);

    redactionStyle_ = new QComboBox;
    redactionStyle_->addItem(ui::icon(ui::Icon::Pixelate), QStringLiteral("Pixelate"),
                             static_cast<int>(RedactionStyle::Pixelate));
    redactionStyle_->addItem(ui::icon(ui::Icon::SolidBox), QStringLiteral("Solid box"),
                             static_cast<int>(RedactionStyle::SolidBox));
    redactionStyle_->setCurrentIndex(base_.redactionStyle == RedactionStyle::SolidBox ? 1 : 0);
    form->addRow(QStringLiteral("Default redaction style:"), redactionStyle_);
    return page;
}

QWidget* SettingsDialog::buildDetectionTab() {
    auto* page = new QWidget;
    auto* layout = new QVBoxLayout(page);

    // --- AI
    auto* aiBox = new QGroupBox(QStringLiteral("Analysis"));
    auto* ai = new QFormLayout(aiBox);
    mode_ = new QComboBox;
    mode_->addItem(QStringLiteral("Ollama (OCR + rules + AI)"), static_cast<int>(DetectionMode::Ollama));
    mode_->addItem(QStringLiteral("OCR + rules only"), static_cast<int>(DetectionMode::OcrRulesOnly));
    mode_->setCurrentIndex(base_.detectionMode == DetectionMode::OcrRulesOnly ? 1 : 0);
    ai->addRow(QStringLiteral("Mode:"), mode_);

    host_ = new QLineEdit(base_.ollamaHost);
    host_->setObjectName(QStringLiteral("ollamaHost"));
    ai->addRow(QStringLiteral("Ollama host:"), host_);

    // Drop-down of the installed models (GET /api/tags). The stored model stays in the list even
    // when it is not installed; the status line below says so.
    model_ = new QComboBox;
    model_->setObjectName(QStringLiteral("model"));
    if (!base_.ollamaModel.isEmpty()) model_->addItem(base_.ollamaModel);
    refreshModels_ = new QPushButton(ui::icon(ui::Icon::Refresh), QStringLiteral("Refresh"));
    refreshModels_->setToolTip(QStringLiteral("Reload the list of installed models from Ollama"));
    connect(refreshModels_, &QPushButton::clicked, this, &SettingsDialog::refreshModels);
    auto* modelRow = new QHBoxLayout;
    modelRow->addWidget(model_, 1);
    modelRow->addWidget(refreshModels_);
    ai->addRow(QStringLiteral("Model:"), modelRow);
    modelStatus_ = new QLabel;
    ui::setTextRole(modelStatus_, ui::TextRole::Muted);
    modelStatus_->setWordWrap(true);
    ai->addRow(QString(), modelStatus_);

    think_ = new QCheckBox(QStringLiteral("Let the model think (slower, often more accurate)"));
    think_->setChecked(base_.think);
    ai->addRow(QString(), think_);

    timeout_ = new QSpinBox;
    timeout_->setRange(5, 7200);
    timeout_->setSuffix(QStringLiteral(" s"));
    timeout_->setValue(base_.timeoutSec);
    ai->addRow(QStringLiteral("Timeout:"), timeout_);

    maxSide_ = new QSpinBox;
    maxSide_->setRange(256, 16384);
    maxSide_->setSuffix(QStringLiteral(" px"));
    maxSide_->setValue(base_.maxSide);
    ai->addRow(QStringLiteral("Max image side sent to the AI:"), maxSide_);
    connect(mode_, &QComboBox::currentIndexChanged, this, &SettingsDialog::updateModeWidgets);
    layout->addWidget(aiBox);

    // --- Categories + redaction
    auto* middle = new QHBoxLayout;
    auto* catBox = new QGroupBox(QStringLiteral("Categories to detect"));
    auto* cat = new QVBoxLayout(catBox);
    categories_ = new QListWidget;
    categories_->setObjectName(QStringLiteral("categories"));
    categories_->setMinimumHeight(150);
    for (const QString& c : sensitiveCategories()) {
        auto* item = new QListWidgetItem(c, categories_);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(base_.enabledCategories.contains(c) ? Qt::Checked : Qt::Unchecked);
    }
    auto setAll = [this](Qt::CheckState state) {
        for (int i = 0; i < categories_->count(); ++i) categories_->item(i)->setCheckState(state);
    };
    auto* all = new QPushButton(ui::icon(ui::Icon::Check), QStringLiteral("All"));
    auto* none = new QPushButton(ui::icon(ui::Icon::Remove), QStringLiteral("None"));
    connect(all, &QPushButton::clicked, this, [setAll] { setAll(Qt::Checked); });
    connect(none, &QPushButton::clicked, this, [setAll] { setAll(Qt::Unchecked); });
    auto* catButtons = new QHBoxLayout;
    catButtons->addWidget(all);
    catButtons->addWidget(none);
    catButtons->addStretch();
    cat->addWidget(categories_);
    cat->addLayout(catButtons);
    middle->addWidget(catBox, 1);

    auto* redBox = new QGroupBox(QStringLiteral("Redaction"));
    auto* red = new QFormLayout(redBox);
    padding_ = new QSpinBox;
    padding_->setRange(0, 100);
    padding_->setSuffix(QStringLiteral(" px"));
    padding_->setValue(base_.padding);
    red->addRow(QStringLiteral("Padding:"), padding_);
    tightBoxes_ = new QCheckBox(QStringLiteral("Fit boxes tightly to the text"));
    tightBoxes_->setObjectName(QStringLiteral("tightBoxes"));
    tightBoxes_->setToolTip(QStringLiteral("Snaps detected boxes to the text pixels; the padding stops before other text."));
    tightBoxes_->setChecked(base_.tightBoxes);
    red->addRow(QString(), tightBoxes_);
    wrappedValues_ = new QCheckBox(QStringLiteral("Detect values wrapped over several lines"));
    wrappedValues_->setObjectName(QStringLiteral("wrappedValues"));
    wrappedValues_->setToolTip(QStringLiteral(
        "A value cut by the window width (a long Bearer token, a cookie) is found across lines and covered "
        "by one box on its first line and one box for the other lines."));
    wrappedValues_->setChecked(base_.wrappedValues);
    red->addRow(QString(), wrappedValues_);
    pixelSize_ = new QSpinBox;
    pixelSize_->setRange(2, 200);
    pixelSize_->setSuffix(QStringLiteral(" px"));
    pixelSize_->setValue(base_.pixelSize);
    red->addRow(QStringLiteral("Pixel size:"), pixelSize_);
    boxColor_ = makeColorButton(QStringLiteral("Box color"), base_.boxColor, false, false);
    red->addRow(QStringLiteral("Box color:"), boxColor_);
    middle->addWidget(redBox, 1);
    layout->addLayout(middle);

    // --- Custom rules
    auto* rulesBox = new QGroupBox(QStringLiteral("Custom regex rules"));
    auto* rl = new QVBoxLayout(rulesBox);
    rules_ = new QTableWidget(0, 3);
    rules_->setObjectName(QStringLiteral("customRules"));
    rules_->setHorizontalHeaderLabels({QStringLiteral("Pattern"), QStringLiteral("Category"), QStringLiteral("Group")});
    rules_->horizontalHeader()->setSectionResizeMode(PatternCol, QHeaderView::Stretch);
    rules_->verticalHeader()->setVisible(false);
    rules_->setSelectionBehavior(QAbstractItemView::SelectRows);
    for (const CustomRule& r : base_.customRules) addRuleRow(r);
    connect(rules_, &QTableWidget::itemChanged, this, &SettingsDialog::updateRuleTest);
    rules_->installEventFilter(this);  // Enter must not press OK (see eventFilter)
    rl->addWidget(rules_);

    auto* add = new QPushButton(ui::icon(ui::Icon::Add), QStringLiteral("Add rule"));
    auto* remove = new QPushButton(ui::icon(ui::Icon::Delete), QStringLiteral("Remove"));
    connect(add, &QPushButton::clicked, this, [this] {
        addRuleRow(CustomRule{});
        rules_->setCurrentCell(rules_->rowCount() - 1, PatternCol);
        rules_->editItem(rules_->item(rules_->rowCount() - 1, PatternCol));
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        const int row = rules_->currentRow();
        if (row >= 0) rules_->removeRow(row);
        updateRuleTest();
    });
    auto* ruleButtons = new QHBoxLayout;
    ruleButtons->addWidget(add);
    ruleButtons->addWidget(remove);
    ruleButtons->addStretch();
    rl->addLayout(ruleButtons);

    ruleTestInput_ = new QLineEdit;
    ruleTestInput_->setObjectName(QStringLiteral("ruleTestInput"));
    ruleTestInput_->setPlaceholderText(QStringLiteral("Type text to test the custom rules"));
    connect(ruleTestInput_, &QLineEdit::textChanged, this, &SettingsDialog::updateRuleTest);
    ruleTestInput_->installEventFilter(this);  // Enter must not press OK (see eventFilter)
    rl->addWidget(ruleTestInput_);
    ruleTestResult_ = new QLabel;
    ruleTestResult_->setObjectName(QStringLiteral("ruleTestResult"));
    ruleTestResult_->setTextFormat(Qt::RichText);
    ruleTestResult_->setWordWrap(true);
    rl->addWidget(ruleTestResult_);
    layout->addWidget(rulesBox, 1);
    return page;
}

// ---------------------------------------------------------------- helpers

ui::ColorButton* SettingsDialog::makeColorButton(const QString& title, const QColor& color, bool allowNone,
                                                 bool allowAlpha) {
    ui::ColorButton::Options o;
    o.allowNone = allowNone;
    o.allowAlpha = allowAlpha;
    o.showName = true;
    auto* button = new ui::ColorButton(title, o);
    button->setColor(color);
    return button;
}

void SettingsDialog::addRuleRow(const CustomRule& rule) {
    const QSignalBlocker block(rules_);
    const int row = rules_->rowCount();
    rules_->insertRow(row);
    rules_->setItem(row, PatternCol, new QTableWidgetItem(rule.pattern));

    auto* category = new QComboBox;
    category->setEditable(true);
    category->addItems(ruleCategories());
    category->setCurrentText(rule.category);
    rules_->setCellWidget(row, CategoryCol, category);

    auto* group = new QSpinBox;
    group->setRange(0, 99);
    group->setValue(rule.group);
    connect(group, &QSpinBox::valueChanged, this, &SettingsDialog::updateRuleTest);
    rules_->setCellWidget(row, GroupCol, group);
}

CustomRule SettingsDialog::ruleAt(int row) const {
    CustomRule r;
    if (auto* item = rules_->item(row, PatternCol)) r.pattern = item->text();
    if (auto* c = qobject_cast<QComboBox*>(rules_->cellWidget(row, CategoryCol))) r.category = c->currentText().trimmed();
    if (r.category.isEmpty()) r.category = QStringLiteral("other");
    if (auto* g = qobject_cast<QSpinBox*>(rules_->cellWidget(row, GroupCol))) r.group = g->value();
    return r;
}

QVector<CustomRule> SettingsDialog::rules() const {
    QVector<CustomRule> out;
    for (int row = 0; row < rules_->rowCount(); ++row) {
        const CustomRule r = ruleAt(row);
        // A row with an empty pattern is an unfinished "Add": it is dropped on purpose (not an
        // error), so the user can leave a blank row without blocking OK.
        if (!r.pattern.isEmpty()) out.append(r);
    }
    return out;
}

void SettingsDialog::updatePreview() {
    filenamePreview_->setText(
        previewFileName(filenamePattern_->text(), format_->currentData().toString(), QDateTime::currentDateTime()));
}

void SettingsDialog::updateModeWidgets() {
    const bool ollama = mode_->currentData().toInt() == static_cast<int>(DetectionMode::Ollama);
    for (QWidget* w : {static_cast<QWidget*>(host_), static_cast<QWidget*>(model_),
                       static_cast<QWidget*>(refreshModels_), static_cast<QWidget*>(think_),
                       static_cast<QWidget*>(timeout_), static_cast<QWidget*>(maxSide_)})
        w->setEnabled(ollama);
}

void SettingsDialog::updateRuleTest() {
    const QString text = ruleTestInput_->text();
    QVector<bool> hit(text.size(), false);
    QStringList problems;
    int matches = 0;
    const QSignalBlocker block(rules_);  // item colors below must not re-trigger this slot
    for (int row = 0; row < rules_->rowCount(); ++row) {
        QTableWidgetItem* item = rules_->item(row, PatternCol);
        const CustomRule rule = ruleAt(row);
        const QString err = rule.pattern.isEmpty() ? QString() : customRuleError(rule);
        if (item) {
            item->setBackground(err.isEmpty() ? QBrush() : QBrush(ui::tokens().dangerSoft));
            item->setToolTip(err);
        }
        if (!err.isEmpty()) {
            problems << QStringLiteral("Row %1: %2").arg(row + 1).arg(err.toHtmlEscaped());
            continue;
        }
        if (rule.pattern.isEmpty() || text.isEmpty()) continue;
        QRegularExpressionMatchIterator it = QRegularExpression(rule.pattern, kRegexOptions).globalMatch(text);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            const qsizetype start = m.capturedStart(rule.group);
            const qsizetype end = m.capturedEnd(rule.group);
            if (start < 0 || end <= start) continue;
            ++matches;
            for (qsizetype k = start; k < end; ++k) hit[k] = true;
        }
    }

    QString html;
    if (!text.isEmpty()) {
        for (qsizetype k = 0; k < text.size();) {
            qsizetype j = k;
            while (j < text.size() && hit[j] == hit[k]) ++j;
            const QString part = text.mid(k, j - k).toHtmlEscaped();
            html += hit[k] ? QStringLiteral("<span style=\"background-color:%1; color:%2;\">%3</span>")
                                 .arg(ui::tokens().match.name(), ui::tokens().onMatch.name(), part)
                           : part;
            k = j;
        }
        html = QStringLiteral("<code>%1</code><br>%2 match(es)").arg(html).arg(matches);
    }
    if (!problems.isEmpty()) {
        if (!html.isEmpty()) html += QStringLiteral("<br>");
        html += QStringLiteral("<span style=\"color:%1;\">%2</span>")
                    .arg(ui::tokens().danger.name(), problems.join(QStringLiteral("<br>")));
    }
    ruleTestResult_->setText(html);
}

void SettingsDialog::refreshModels() {
    const int request = ++modelRequest_;
    const QString host = host_->text().trimmed();
    refreshModels_->setEnabled(false);
    modelStatus_->setText(QStringLiteral("Loading the model list..."));
    ModelFetch::start(this, request, host);
}

// Background GET /api/tags. The worker thread never touches the dialog: it posts its result to
// the application object, and the GUI thread looks the dialog up by id (gone = result dropped).
// ollamaModels() has its own 10 s transfer timeout but no cancellation, so at application quit
// the running workers are interrupted and waited for with a bound; one still blocked after that
// is left to the process exit and its result is never posted (the quitting flag is checked under
// the mutex).
namespace {
QMutex g_fetchMutex;
bool g_quitting = false;
}  // namespace

QHash<quint64, QPointer<SettingsDialog>>& ModelFetch::dialogs() {
    static QHash<quint64, QPointer<SettingsDialog>> map;
    return map;
}

QSet<QThread*>& ModelFetch::threads() {
    static QSet<QThread*> set;
    return set;
}

void ModelFetch::start(SettingsDialog* dialog, int request, const QString& host) {
    QCoreApplication* app = QCoreApplication::instance();
    if (!app) return;
    static bool hooked = false;
    if (!hooked) {
        hooked = true;
        QObject::connect(app, &QCoreApplication::aboutToQuit, app, [] {
            {
                const QMutexLocker lock(&g_fetchMutex);
                g_quitting = true;
            }
            for (QThread* t : std::as_const(threads())) {
                t->requestInterruption();
                t->wait(QDeadlineTimer(2000));
            }
        });
    }
    static quint64 nextId = 0;
    const quint64 id = ++nextId;
    dialogs().insert(id, dialog);

    QThread* thread = QThread::create([id, request, host] {
        QString error;
        const QStringList models = ollamaModels(host, &error);
        if (QThread::currentThread()->isInterruptionRequested()) return;
        const QMutexLocker lock(&g_fetchMutex);
        QCoreApplication* app = QCoreApplication::instance();
        if (g_quitting || !app) return;
        QMetaObject::invokeMethod(
            app,
            [id, request, models, error] {
                const QPointer<SettingsDialog> target = dialogs().take(id);
                if (target && target->modelRequest_ == request) target->setModels(models, error);
            },
            Qt::QueuedConnection);
    });
    threads().insert(thread);
    QObject::connect(thread, &QThread::finished, app, [thread] {
        threads().remove(thread);
        thread->deleteLater();
    });
    thread->start();
}

void SettingsDialog::setModels(const QStringList& models, const QString& error) {
    refreshModels_->setEnabled(mode_->currentData().toInt() == static_cast<int>(DetectionMode::Ollama));
    const QString current = model_->currentText();
    model_->clear();
    model_->addItems(models);
    if (!current.isEmpty() && !models.contains(current)) model_->insertItem(0, current);  // keep the choice
    model_->setCurrentText(current);
    if (!error.isEmpty())
        modelStatus_->setText(QStringLiteral("Could not load the model list: %1").arg(error));
    else if (models.isEmpty())
        modelStatus_->setText(QStringLiteral("No model installed (ollama pull <model>)."));
    else if (!models.contains(current))
        modelStatus_->setText(QStringLiteral("%1 model(s) installed; \"%2\" is not one of them.")
                                  .arg(models.size())
                                  .arg(current));
    else
        modelStatus_->setText(QStringLiteral("%1 model(s) installed.").arg(models.size()));
}

// ---------------------------------------------------------------- values / validation

AppSettings SettingsDialog::values() const {
    AppSettings s = base_;  // keeps fields without a widget (firstRunDone)
    s.startWithWindows = startWithWindows_->isChecked();
    s.closeEditorAfterCopyOrSave = closeAfterOutput_->isChecked();
    s.autoAnalyzeAfterCapture = autoAnalyze_->isChecked();
    s.showMagnifier = showMagnifier_->isChecked();
    s.editorMagnifier = editorMagnifier_->isChecked();
    s.arrowKeysMoveCursor = arrowKeysMoveCursor_->isChecked();

    s.hotkeyRegion = hotkeyRegion_->sequence();
    s.hotkeyFullScreen = hotkeyFullScreen_->sequence();
    s.hotkeyAllMonitors = hotkeyAllMonitors_->sequence();

    s.saveFolder = saveFolder_->text().trimmed();
    s.filenamePattern = filenamePattern_->text();
    s.defaultFormat = format_->currentData().toString();
    s.jpgQuality = jpgQuality_->value();

    s.strokeColor = strokeColor_->color();
    s.fillColor = fillColor_->color();
    s.lineWidth = lineWidth_->value();
    s.fontFamily = fontFamily_->currentText().trimmed();
    s.fontSize = fontSize_->value();
    s.redactionStyle = static_cast<RedactionStyle>(redactionStyle_->currentData().toInt());

    s.detectionMode = static_cast<DetectionMode>(mode_->currentData().toInt());
    s.ollamaHost = host_->text().trimmed();
    s.ollamaModel = model_->currentText().trimmed();
    s.think = think_->isChecked();
    s.timeoutSec = timeout_->value();
    s.maxSide = maxSide_->value();
    s.enabledCategories.clear();
    for (int i = 0; i < categories_->count(); ++i)
        if (categories_->item(i)->checkState() == Qt::Checked) s.enabledCategories << categories_->item(i)->text();
    s.padding = padding_->value();
    s.tightBoxes = tightBoxes_->isChecked();
    s.wrappedValues = wrappedValues_->isChecked();
    s.pixelSize = pixelSize_->value();
    s.boxColor = boxColor_->color();
    s.customRules = rules();
    return s;
}

namespace {
struct Problem {
    QString message;
    int tab = GeneralTab;
};

Problem findProblem(const AppSettings& s) {
    // Hotkeys: no duplicates among the enabled ones.
    const QList<QPair<QString, QString>> keys = {{QStringLiteral("Region"), s.hotkeyRegion},
                                                 {QStringLiteral("Full screen"), s.hotkeyFullScreen},
                                                 {QStringLiteral("All monitors"), s.hotkeyAllMonitors}};
    for (const auto& [label, text] : keys) {
        if (text.isEmpty()) continue;  // disabled
        const QString err = hotkeyError(text);
        if (!err.isEmpty()) return {QStringLiteral("Hotkey \"%1\": %2").arg(label, err), HotkeysTab};
    }
    for (int a = 0; a < keys.size(); ++a)
        for (int b = a + 1; b < keys.size(); ++b)
            if (!keys[a].second.isEmpty() && keys[a].second == keys[b].second)
                return {QStringLiteral("Hotkeys \"%1\" and \"%2\" both use %3.")
                            .arg(keys[a].first, keys[b].first, keys[a].second),
                        HotkeysTab};

    if (s.saveFolder.isEmpty()) return {QStringLiteral("The quick-save folder is empty."), OutputTab};
    if (s.filenamePattern.trimmed().isEmpty()) return {QStringLiteral("The file name pattern is empty."), OutputTab};
    if (s.fontFamily.isEmpty()) return {QStringLiteral("The font is empty."), EditorTab};

    if (s.detectionMode == DetectionMode::Ollama) {
        const QUrl url(s.ollamaHost);
        if (!url.isValid() || (url.scheme() != QLatin1String("http") && url.scheme() != QLatin1String("https")) ||
            url.host().isEmpty())
            return {QStringLiteral("The Ollama host must be an http:// or https:// URL."), DetectionTab};
        if (s.ollamaModel.isEmpty()) return {QStringLiteral("The Ollama model is empty."), DetectionTab};
    }
    if (s.enabledCategories.isEmpty()) return {QStringLiteral("Select at least one category."), DetectionTab};
    for (int k = 0; k < s.customRules.size(); ++k) {
        const QString err = customRuleError(s.customRules[k]);
        if (!err.isEmpty())
            return {QStringLiteral("Custom rule \"%1\": %2").arg(s.customRules[k].pattern, err), DetectionTab};
    }
    return {};
}
}  // namespace

QString SettingsDialog::validationError() const { return findProblem(values()).message; }

void SettingsDialog::accept() {
    const Problem p = findProblem(values());
    if (!p.message.isEmpty()) {
        errorLabel_->setText(p.message);
        errorLabel_->show();
        tabs_->setCurrentIndex(p.tab);
        return;
    }
    errorLabel_->hide();
    QDialog::accept();
}

bool SettingsDialog::eventFilter(QObject* watched, QEvent* event) {
    // QLineEdit and a non-editing QAbstractItemView ignore Return/Enter, so the key reaches
    // QDialog::keyPressEvent, which presses the default OK button and closes the dialog. In the
    // rule test field and the rules table, Enter is part of the editing work, never a request to
    // save: eat it. When the table itself has focus, Enter starts editing the current cell
    // instead. An open cell editor is not affected: the item delegate commits the edit on Enter
    // before this filter sees it. Key presses that cell widgets (category combo, group spin box)
    // ignore propagate to the table: they are eaten too, but open no item editor (the current
    // item may be in another column than the cell widget).
    if (event->type() == QEvent::KeyPress && (watched == ruleTestInput_ || watched == rules_)) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            if (watched == rules_ && QApplication::focusWidget() == rules_) {
                if (QTableWidgetItem* item = rules_->currentItem()) rules_->editItem(item);
            }
            event->accept();
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void SettingsDialog::done(int result) {
    // Remove the hotkey fields' keyboard hook even if a field still has focus.
    for (HotkeyEdit* edit : {hotkeyRegion_, hotkeyFullScreen_, hotkeyAllMonitors_}) edit->removeHook();
    QDialog::done(result);
}

}  // namespace aa::settings

namespace aa {

void showSettingsDialog(const AppSettings& settings, std::function<void(const AppSettings&)> onAccepted) {
    // Non-modal on purpose: exec() made the dialog application-modal, and Qt then blocked all
    // input to the capture overlay and the editor windows opened while it was visible.
    static QPointer<settings::SettingsDialog> open;
    if (open) {
        if (open->isMinimized()) open->showNormal();
        open->raise();
        open->activateWindow();
        return;
    }
    auto* dialog = new settings::SettingsDialog(settings);
    dialog->setAttribute(Qt::WA_DeleteOnClose);  // done() closes it, so OK and Cancel delete it too
    dialog->setWindowModality(Qt::NonModal);
    QObject::connect(dialog, &QDialog::accepted, dialog, [dialog, onAccepted = std::move(onAccepted)] {
        const AppSettings values = dialog->values();
        values.save();
        if (onAccepted) onAccepted(values);
    });
    // Quitting from the tray menu while the window is open: close it so the hotkey fields
    // remove their keyboard hook.
    QObject::connect(qApp, &QCoreApplication::aboutToQuit, dialog, &QWidget::close);
    open = dialog;
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

}  // namespace aa
