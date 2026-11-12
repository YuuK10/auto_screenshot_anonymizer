#include "EditorWindow.h"

#include "ColorButton.h"
#include "DetectApi.h"
#include "EditorCommands.h"
#include "EditorItems.h"
#include "EditorOutput.h"
#include "EditorScene.h"
#include "EditorView.h"
#include "Dialogs.h"
#include "Icons.h"
#include "ImageDialogs.h"
#include "Theme.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDeadlineTimer>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontComboBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QIntValidator>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMutex>
#include <QPainter>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QSet>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStatusBar>
#include <QThread>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QUndoStack>
#include <QUrl>

#include <algorithm>
#include <optional>

namespace aa::editor {

namespace {

int g_openCount = 0;
// Items copied with Ctrl+C, shared by all editor windows of the process.
QVector<ItemState> g_itemClipboard;

QStringList imagePathsOf(const QMimeData* data) {
    QStringList out;
    if (!data || !data->hasUrls()) return out;
    for (const QUrl& url : data->urls()) {
        if (!url.isLocalFile()) continue;
        const QString path = url.toLocalFile();
        if (!QImageReader::imageFormat(path).isEmpty()) out << path;
    }
    return out;
}

std::optional<ItemKind> kindOfTool(Tool tool) {
    switch (tool) {
    case Tool::Frame: return ItemKind::Frame;
    case Tool::Rectangle: return ItemKind::Rectangle;
    case Tool::Ellipse: return ItemKind::Ellipse;
    case Tool::Line: return ItemKind::Line;
    case Tool::Arrow: return ItemKind::Arrow;
    case Tool::Pen: return ItemKind::Pen;
    case Tool::Text: return ItemKind::Text;
    case Tool::Redaction: return ItemKind::Redaction;
    case Tool::Select:
    case Tool::Crop: break;
    }
    return std::nullopt;
}

// ---------------------------------------------------------------- Ollama model list
// Shared by every editor window (Analyze drop-down). Fetched on a worker thread, because
// ollamaModels() blocks; the result is posted to the GUI thread. At application quit a running
// fetch is interrupted and waited for (bounded), and a late result is never posted.

struct ModelCache {
    QStringList models;
    QString error;
    bool loaded = false;
    QThread* thread = nullptr;
};

ModelCache& modelCache() {
    static ModelCache cache;
    return cache;
}

QMutex g_modelMutex;
bool g_modelQuitting = false;

void requestModelList(const QString& host) {
    ModelCache& cache = modelCache();
    QCoreApplication* app = QCoreApplication::instance();
    if (cache.thread || !app) return;  // one fetch at a time
    static bool hooked = false;
    if (!hooked) {
        hooked = true;
        QObject::connect(app, &QCoreApplication::aboutToQuit, app, [] {
            {
                const QMutexLocker lock(&g_modelMutex);
                g_modelQuitting = true;
            }
            if (QThread* t = modelCache().thread) {
                t->requestInterruption();
                t->wait(QDeadlineTimer(2000));
            }
        });
    }
    QThread* thread = QThread::create([host] {
        QString error;
        const QStringList models = aa::ollamaModels(host, &error);
        if (QThread::currentThread()->isInterruptionRequested()) return;
        const QMutexLocker lock(&g_modelMutex);
        QCoreApplication* a = QCoreApplication::instance();
        if (g_modelQuitting || !a) return;
        QMetaObject::invokeMethod(
            a,
            [models, error] {
                ModelCache& c = modelCache();
                c.models = models;
                c.error = error;
                c.loaded = true;
                for (QWidget* w : QApplication::topLevelWidgets()) {
                    if (auto* editor = dynamic_cast<EditorWindow*>(w)) editor->modelListUpdated();
                }
            },
            Qt::QueuedConnection);
    });
    cache.thread = thread;
    QObject::connect(thread, &QThread::finished, app, [thread] {
        if (modelCache().thread == thread) modelCache().thread = nullptr;
        thread->deleteLater();
    });
    thread->start();
}

QString shortcutText(const QKeySequence& key) { return key.toString(QKeySequence::NativeText); }

}  // namespace

EditorWindow::EditorWindow(const QImage& image, const EditorOptions& options,
                           const AppSettings& settings, QWidget* parent)
    : QMainWindow(parent), settings_(settings), options_(options) {
    ++g_openCount;
    setAttribute(Qt::WA_DeleteOnClose);
    setAcceptDrops(true);
    setContextMenuPolicy(Qt::NoContextMenu);  // no "show/hide toolbars" menu
    const QString suffix = options.title.isEmpty()
                               ? QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
                               : options.title;
    setWindowTitle(QStringLiteral("AutoAnonymizer editor - %1").arg(suffix));

    // Tool defaults from the settings.
    ItemProps base;
    base.stroke = settings_.strokeColor;
    base.fill = settings_.fillColor;
    base.width = std::max(1, settings_.lineWidth);
    base.fontFamily = settings_.fontFamily;
    base.fontSize = std::max(1, settings_.fontSize);
    base.redactionStyle = settings_.redactionStyle;
    base.pixelSize = std::max(2, settings_.pixelSize);
    base.redactionColor = settings_.boxColor;
    base.redactionColor.setAlpha(255);  // redaction boxes are always opaque
    for (int t = int(Tool::Select); t <= int(Tool::Crop); ++t) toolProps_[t] = base;
    toolProps_[int(Tool::Ellipse)].fill = QColor(0, 0, 0, 0);
    toolProps_[int(Tool::Line)].arrows = ArrowHeads::None;

    scene_ = new EditorScene(image.convertToFormat(QImage::Format_ARGB32), this);
    undo_ = new QUndoStack(this);
    view_ = new EditorView(scene_, this);
    view_->setFrameShape(QFrame::NoFrame);
    setCentralWidget(view_);

    buildActions();
    buildToolRail();
    buildPropertiesBar();
    buildStatusBar();
    applyTheme();
    setAnalysisChoice({});

    connect(scene_, &QGraphicsScene::selectionChanged, this, [this] {
        refreshProperties();
        updateSelectionActions();
    });
    refreshProperties();
    updateSelectionActions();
    zoomChanged();

    // Labels of Copy / Save / Analyze are dropped below this width (see fitActionLabels).
    labelsWidth_ = actionsBar_->sizeHint().width() + 16;

    // Initial size: the image plus room for the bars, at most 85 % of the screen.
    QSize size = image.size() + QSize(80, 170);
    if (const QScreen* screen = QGuiApplication::primaryScreen()) {
        const QSize avail = screen->availableSize() * 0.85;
        size = size.boundedTo(avail);
    }
    resize(size.expandedTo(QSize(820, 560)));
}

EditorWindow::~EditorWindow() {
    callClosing();
    // Commands own removed items: delete them while the scene still exists.
    undo_->clear();
    delete view_;
    view_ = nullptr;
    QObject::disconnect(scene_, nullptr, this, nullptr);
    delete scene_;
    scene_ = nullptr;
    --g_openCount;
}

int EditorWindow::openCount() { return g_openCount; }

// ---------------------------------------------------------------- Bars

void EditorWindow::buildActions() {
    actionsBar_ = addToolBar(QStringLiteral("Actions"));
    actionsBar_->setObjectName(QStringLiteral("mainToolBar"));
    actionsBar_->setMovable(false);
    actionsBar_->setFloatable(false);
    actionsBar_->setToolButtonStyle(Qt::ToolButtonIconOnly);

    auto make = [this](ui::Icon icon, const QString& text, const QKeySequence& key, const QString& tip,
                       auto slot) {
        auto* a = new QAction(ui::icon(icon), text, this);
        if (!key.isEmpty()) a->setShortcut(key);
        const QString base = tip.isEmpty() ? text : tip;
        a->setToolTip(key.isEmpty() ? base : QStringLiteral("%1 (%2)").arg(base, shortcutText(key)));
        connect(a, &QAction::triggered, this, slot);
        addAction(a);  // shortcut works even when the button sits in the overflow menu
        return a;
    };
    auto labelled = [this](QAction* action) {
        auto* b = new QToolButton;
        b->setDefaultAction(action);
        b->setAutoRaise(true);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        actionsBar_->addWidget(b);
        return b;
    };

    QAction* copy = make(ui::Icon::Copy, QStringLiteral("Copy"), QKeySequence(QStringLiteral("Ctrl+Shift+C")),
                         QStringLiteral("Copy the image to the clipboard"), [this] { copyImage(); });
    copyButton_ = labelled(copy);

    QAction* save = make(ui::Icon::Save, QStringLiteral("Save"), QKeySequence::Save,
                         QStringLiteral("Save to the quick-save folder"), [this] { quickSave(); });
    QAction* saveAsAction = make(ui::Icon::SaveAs, QStringLiteral("Save as..."), QKeySequence(QStringLiteral("Ctrl+Shift+S")),
                           QStringLiteral("Save to a chosen file (PNG, JPG or WebP)"), [this] { saveAs(); });
    auto* saveMenu = new QMenu(this);
    saveMenu->addAction(save);
    saveMenu->addAction(saveAsAction);
    saveButton_ = labelled(save);
    saveButton_->setMenu(saveMenu);
    saveButton_->setPopupMode(QToolButton::MenuButtonPopup);
    actionsBar_->addSeparator();

    QAction* undoAction = undo_->createUndoAction(this, QStringLiteral("Undo"));
    undoAction->setIcon(ui::icon(ui::Icon::Undo));
    undoAction->setShortcut(QKeySequence::Undo);
    QAction* redoAction = undo_->createRedoAction(this, QStringLiteral("Redo"));
    redoAction->setIcon(ui::icon(ui::Icon::Redo));
    redoAction->setShortcuts({QKeySequence(QStringLiteral("Ctrl+Y")), QKeySequence(QStringLiteral("Ctrl+Shift+Z"))});
    actionsBar_->addAction(undoAction);
    actionsBar_->addAction(redoAction);
    actionsBar_->addSeparator();

    actionsBar_->addAction(make(ui::Icon::Scale, QStringLiteral("Scale image..."), QKeySequence(), {}, [this] {
        ScaleDialog dlg(scene_->baseImage().size(), this);
        // Window-modal: blocks this editor only, never a capture or another editor (Dialogs.h).
        if (ui::execWindowModal(dlg) == QDialog::Accepted) scaleTo(dlg.result());
    }));
    actionsBar_->addAction(make(ui::Icon::Expand, QStringLiteral("Expand canvas..."), QKeySequence(),
                                QStringLiteral("Expand canvas: add margins around the image"), [this] {
                                    ExpandDialog dlg(Qt::white, this);
                                    if (ui::execWindowModal(dlg) == QDialog::Accepted)
                                        expandCanvas(dlg.margins(), dlg.color());
                                }));
    actionsBar_->addSeparator();

    selectionActions_ = {
        make(ui::Icon::BringForward, QStringLiteral("Bring forward"), QKeySequence(QStringLiteral("Ctrl+]")), {},
             [this] { bringForward(); }),
        make(ui::Icon::SendBackward, QStringLiteral("Send backward"), QKeySequence(QStringLiteral("Ctrl+[")), {},
             [this] { sendBackward(); }),
        make(ui::Icon::Delete, QStringLiteral("Delete"), QKeySequence::Delete, QStringLiteral("Delete the selection"),
             [this] { deleteSelected(); }),
    };
    for (QAction* a : selectionActions_) actionsBar_->addAction(a);

    auto* spacer = new QWidget;
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    actionsBar_->addWidget(spacer);

    analyzeAction_ = new QAction(ui::icon(ui::Icon::Analyze, ui::tokens().onAccent), QStringLiteral("Analyze"), this);
    connect(analyzeAction_, &QAction::triggered, this, [this] { startAnalysis(); });
    analyzeMenu_ = new QMenu(this);
    connect(analyzeMenu_, &QMenu::aboutToShow, this, [this] { rebuildAnalyzeMenu(); });
    analyzeButton_ = labelled(analyzeAction_);
    analyzeButton_->setProperty("aaPrimary", true);
    analyzeButton_->setMenu(analyzeMenu_);
    analyzeButton_->setPopupMode(QToolButton::MenuButtonPopup);
    analyzeAction_->setEnabled(static_cast<bool>(analysisHandler().start));

    // Window-wide shortcuts without a toolbar button.
    auto* copyAction = new QAction(this);
    copyAction->setShortcut(QKeySequence::Copy);
    connect(copyAction, &QAction::triggered, this, [this] {
        if (selectedAnnotations().isEmpty()) copyImage();
        else copyItems();
    });
    addAction(copyAction);
    auto* pasteAction = new QAction(this);
    pasteAction->setShortcut(QKeySequence::Paste);
    connect(pasteAction, &QAction::triggered, this, [this] { pasteItems(); });
    addAction(pasteAction);
    auto* selectAll = new QAction(this);
    selectAll->setShortcut(QKeySequence::SelectAll);
    connect(selectAll, &QAction::triggered, this, [this] {
        for (QGraphicsItem* item : annotationItems()) item->setSelected(true);
    });
    addAction(selectAll);
    auto* fit = new QAction(this);
    fit->setShortcut(QKeySequence(QStringLiteral("Ctrl+0")));
    connect(fit, &QAction::triggered, this, [this] { view_->fitToWindow(); });
    addAction(fit);
    auto* actual = new QAction(this);
    actual->setShortcut(QKeySequence(QStringLiteral("Ctrl+1")));
    connect(actual, &QAction::triggered, this, [this] { view_->actualSize(); });
    addAction(actual);
}

void EditorWindow::buildToolRail() {
    toolRail_ = new QToolBar(QStringLiteral("Tools"), this);
    toolRail_->setObjectName(QStringLiteral("toolRail"));
    toolRail_->setMovable(false);
    toolRail_->setFloatable(false);
    toolRail_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    addToolBar(Qt::LeftToolBarArea, toolRail_);

    struct Entry {
        Tool tool;
        ui::Icon icon;
        QString name;
        QString key;
        QString help;
    };
    const QList<Entry> tools = {
        {Tool::Select, ui::Icon::Select, QStringLiteral("Select"), QStringLiteral("V"),
         QStringLiteral("move, resize and restyle objects")},
        {Tool::Frame, ui::Icon::Frame, QStringLiteral("Frame"), QStringLiteral("R"), QStringLiteral("outline rectangle")},
        {Tool::Rectangle, ui::Icon::Rectangle, QStringLiteral("Filled rectangle"), QStringLiteral("F"), {}},
        {Tool::Ellipse, ui::Icon::Ellipse, QStringLiteral("Ellipse"), QStringLiteral("E"), {}},
        {Tool::Line, ui::Icon::Line, QStringLiteral("Line"), QStringLiteral("L"), {}},
        {Tool::Arrow, ui::Icon::Arrow, QStringLiteral("Arrow"), QStringLiteral("A"), {}},
        {Tool::Pen, ui::Icon::Pen, QStringLiteral("Pen"), QStringLiteral("P"), QStringLiteral("freehand")},
        {Tool::Text, ui::Icon::Text, QStringLiteral("Text"), QStringLiteral("T"), {}},
        {Tool::Redaction, ui::Icon::Redact, QStringLiteral("Redact"), QStringLiteral("O"),
         QStringLiteral("pixelate or black out an area")},
        {Tool::Crop, ui::Icon::Crop, QStringLiteral("Crop"), QStringLiteral("C"), {}},
    };
    toolGroup_ = new QActionGroup(this);
    for (const Entry& e : tools) {
        auto* a = new QAction(ui::icon(e.icon), e.name, this);
        a->setCheckable(true);
        a->setShortcut(QKeySequence(e.key));
        a->setToolTip(e.help.isEmpty() ? QStringLiteral("%1 (%2)").arg(e.name, e.key)
                                       : QStringLiteral("%1 (%2): %3").arg(e.name, e.key, e.help));
        toolGroup_->addAction(a);
        toolRail_->addAction(a);
        if (QWidget* w = toolRail_->widgetForAction(a)) {
            w->setProperty("aaRail", true);
            w->updateGeometry();
        }
        toolActions_[int(e.tool)] = a;
        connect(a, &QAction::triggered, this, [this, t = e.tool] { setTool(t); });
        if (e.tool == Tool::Select || e.tool == Tool::Text) toolRail_->addSeparator();
    }
    toolActions_[int(Tool::Select)]->setChecked(true);
}

ui::ColorButton* EditorWindow::colorButton(const QString& title, bool allowNone, bool allowAlpha,
                                           const std::function<void(const QColor&)>& set) {
    ui::ColorButton::Options o;
    o.allowNone = allowNone;
    o.allowAlpha = allowAlpha;
    auto* b = new ui::ColorButton(title, o);
    connect(b, &ui::ColorButton::colorPicked, this, set);
    return b;
}

void EditorWindow::buildPropertiesBar() {
    addToolBarBreak();
    propsBar_ = addToolBar(QStringLiteral("Properties"));
    propsBar_->setObjectName(QStringLiteral("propertiesToolBar"));
    propsBar_->setMovable(false);
    propsBar_->setFloatable(false);

    // One toolbar action per property group (muted label + control), so a whole group can be
    // shown or hidden with QAction::setVisible.
    auto group = [this](const QString& label, const QList<QWidget*>& controls, QLabel** labelOut = nullptr) {
        auto* box = new QWidget;
        auto* l = new QHBoxLayout(box);
        l->setContentsMargins(6, 0, 10, 0);
        l->setSpacing(6);
        if (!label.isEmpty()) {
            auto* lab = new QLabel(label);
            ui::setTextRole(lab, ui::TextRole::Muted);
            l->addWidget(lab);
            if (labelOut) *labelOut = lab;
        }
        for (QWidget* w : controls) l->addWidget(w);
        return propsBar_->addWidget(box);
    };

    strokeButton_ = colorButton(QStringLiteral("Color"), false, true, [this](const QColor& c) {
        applyProperty([c](ItemProps& p) { p.stroke = c; }, QStringLiteral("Stroke color"));
    });
    strokeGroup_ = group(QStringLiteral("Color"), {strokeButton_}, &strokeLabel_);

    fillButton_ = colorButton(QStringLiteral("Fill"), true, true, [this](const QColor& c) {
        applyProperty([c](ItemProps& p) { p.fill = c; }, QStringLiteral("Fill color"));
    });
    fillGroup_ = group(QStringLiteral("Fill"), {fillButton_});

    widthSpin_ = new QSpinBox;
    widthSpin_->setRange(1, 50);
    widthSpin_->setSuffix(QStringLiteral(" px"));
    widthSpin_->setToolTip(QStringLiteral("Line width"));
    connect(widthSpin_, &QSpinBox::valueChanged, this, [this](int v) {
        applyProperty([v](ItemProps& p) { p.width = v; }, QStringLiteral("Line width"));
    });
    widthGroup_ = group(QStringLiteral("Width"), {widthSpin_});

    arrowCombo_ = new QComboBox;
    arrowCombo_->setIconSize(QSize(22, 16));
    arrowCombo_->addItem(ui::icon(ui::Icon::ArrowNone), QStringLiteral("None"));
    arrowCombo_->addItem(ui::icon(ui::Icon::ArrowEnd), QStringLiteral("End"));
    arrowCombo_->addItem(ui::icon(ui::Icon::ArrowBoth), QStringLiteral("Both ends"));
    arrowCombo_->setToolTip(QStringLiteral("Arrow heads"));
    connect(arrowCombo_, &QComboBox::currentIndexChanged, this, [this](int i) {
        applyProperty([i](ItemProps& p) { p.arrows = ArrowHeads(i); }, QStringLiteral("Arrow heads"));
    });
    arrowsGroup_ = group(QStringLiteral("Heads"), {arrowCombo_});

    fontCombo_ = new QFontComboBox;
    fontCombo_->setMaximumWidth(200);
    fontCombo_->setToolTip(QStringLiteral("Font"));
    connect(fontCombo_, &QFontComboBox::currentFontChanged, this, [this](const QFont& f) {
        const QString family = f.family();
        applyProperty([family](ItemProps& p) { p.fontFamily = family; }, QStringLiteral("Font"));
    });
    fontGroup_ = group(QStringLiteral("Font"), {fontCombo_});

    fontSizeCombo_ = new QComboBox;
    fontSizeCombo_->setEditable(true);
    fontSizeCombo_->setInsertPolicy(QComboBox::NoInsert);
    fontSizeCombo_->setValidator(new QIntValidator(4, 400, fontSizeCombo_));
    for (int s : {10, 12, 14, 16, 18, 20, 24, 28, 32, 40, 48, 64, 72, 96}) fontSizeCombo_->addItem(QString::number(s));
    fontSizeCombo_->setMinimumContentsLength(3);
    fontSizeCombo_->setToolTip(QStringLiteral("Font size in pixels"));
    auto applySize = [this](const QString& text) {
        bool ok = false;
        const int v = text.trimmed().toInt(&ok);
        if (!ok || v < 4 || v > 400) return;
        applyProperty([v](ItemProps& p) { p.fontSize = v; }, QStringLiteral("Font size"));
    };
    connect(fontSizeCombo_, &QComboBox::textActivated, this, applySize);
    connect(fontSizeCombo_->lineEdit(), &QLineEdit::editingFinished, this,
            [this, applySize] { applySize(fontSizeCombo_->currentText()); });
    fontSizeGroup_ = group(QStringLiteral("Size"), {fontSizeCombo_});

    boldButton_ = new QToolButton;
    boldButton_->setIcon(ui::icon(ui::Icon::Bold));
    boldButton_->setCheckable(true);
    boldButton_->setAutoRaise(true);
    boldButton_->setIconSize(QSize(20, 20));
    boldButton_->setToolTip(QStringLiteral("Bold"));
    connect(boldButton_, &QToolButton::toggled, this, [this](bool b) {
        applyProperty([b](ItemProps& p) { p.bold = b; }, QStringLiteral("Bold"));
    });
    boldGroup_ = group({}, {boldButton_});

    textBgButton_ = colorButton(QStringLiteral("Text background"), true, true, [this](const QColor& c) {
        applyProperty([c](ItemProps& p) { p.textBackground = c; }, QStringLiteral("Text background"));
    });
    textBgGroup_ = group(QStringLiteral("Background"), {textBgButton_});

    redactionStyleCombo_ = new QComboBox;
    redactionStyleCombo_->addItem(ui::icon(ui::Icon::Pixelate), QStringLiteral("Pixelate"));
    redactionStyleCombo_->addItem(ui::icon(ui::Icon::SolidBox), QStringLiteral("Solid box"));
    redactionStyleCombo_->setToolTip(QStringLiteral("Redaction style (a solid box is the safest)"));
    connect(redactionStyleCombo_, &QComboBox::currentIndexChanged, this, [this](int i) {
        const RedactionStyle s = i == 1 ? RedactionStyle::SolidBox : RedactionStyle::Pixelate;
        applyProperty([s](ItemProps& p) { p.redactionStyle = s; }, QStringLiteral("Redaction style"));
    });
    redactionStyleGroup_ = group(QStringLiteral("Style"), {redactionStyleCombo_});

    pixelSizeSpin_ = new QSpinBox;
    pixelSizeSpin_->setRange(2, 200);
    pixelSizeSpin_->setSuffix(QStringLiteral(" px"));
    pixelSizeSpin_->setToolTip(QStringLiteral("Size of the pixel blocks"));
    connect(pixelSizeSpin_, &QSpinBox::valueChanged, this, [this](int v) {
        applyProperty([v](ItemProps& p) { p.pixelSize = v; }, QStringLiteral("Pixel size"));
    });
    pixelSizeGroup_ = group(QStringLiteral("Block size"), {pixelSizeSpin_});

    redactionColorButton_ = colorButton(QStringLiteral("Box color"), false, false, [this](const QColor& c) {
        QColor opaque = c;
        opaque.setAlpha(255);
        applyProperty([opaque](ItemProps& p) { p.redactionColor = opaque; }, QStringLiteral("Box color"));
    });
    boxColorGroup_ = group(QStringLiteral("Color"), {redactionColorButton_});

    auto* cropHint = new QLabel(QStringLiteral("Drag over the image to choose the area to keep."));
    ui::setTextRole(cropHint, ui::TextRole::Muted);
    auto* applyCrop = new QToolButton;
    applyCrop->setIcon(ui::icon(ui::Icon::Check));
    applyCrop->setText(QStringLiteral("Apply"));
    applyCrop->setToolTip(QStringLiteral("Crop to the selected area (Enter)"));
    applyCrop->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    applyCrop->setAutoRaise(true);
    connect(applyCrop, &QToolButton::clicked, this, [this] {
        if (!applyCropTool()) showStatus(QStringLiteral("Drag over the image to choose the area first."), 3000);
    });
    auto* cancelCrop = new QToolButton;
    cancelCrop->setIcon(ui::icon(ui::Icon::Cancel));
    cancelCrop->setText(QStringLiteral("Cancel"));
    cancelCrop->setToolTip(QStringLiteral("Leave the crop tool (Esc clears the area)"));
    cancelCrop->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    cancelCrop->setAutoRaise(true);
    connect(cancelCrop, &QToolButton::clicked, this, [this] { setTool(Tool::Select); });
    cropGroup_ = group({}, {cropHint, applyCrop, cancelCrop});

    hintLabel_ = new QLabel(QStringLiteral("Select an object to change its style, or pick a tool on the left."));
    ui::setTextRole(hintLabel_, ui::TextRole::Muted);
    hintGroup_ = group({}, {hintLabel_});

    // Same height whatever the visible groups, so the canvas does not jump.
    propsBar_->setMinimumHeight(actionsBar_->sizeHint().height());
}

void EditorWindow::buildStatusBar() {
    statusBar()->setSizeGripEnabled(true);
    progressBox_ = new QWidget;
    auto* pl = new QHBoxLayout(progressBox_);
    pl->setContentsMargins(0, 0, 8, 0);
    pl->setSpacing(8);
    progressLabel_ = new QLabel;
    ui::setTextRole(progressLabel_, ui::TextRole::Muted);
    progressBar_ = new QProgressBar;
    progressBar_->setFixedWidth(140);
    progressBar_->setMaximumHeight(6);
    progressBar_->setTextVisible(false);
    cancelButton_ = new QPushButton(ui::icon(ui::Icon::Cancel), QStringLiteral("Cancel"));
    cancelButton_->setAutoDefault(false);
    cancelButton_->setToolTip(QStringLiteral("Stop the analysis"));
    pl->addWidget(progressLabel_);
    pl->addWidget(progressBar_);
    pl->addWidget(cancelButton_);
    statusBar()->addPermanentWidget(progressBox_);
    progressBox_->hide();
    connect(cancelButton_, &QPushButton::clicked, this, [this] {
        const AnalysisHandler& h = analysisHandler();
        if (h.cancel) h.cancel(this);
    });

    zoomCombo_ = new QComboBox;
    zoomCombo_->setEditable(true);
    zoomCombo_->setInsertPolicy(QComboBox::NoInsert);
    zoomCombo_->addItems({QStringLiteral("Fit"), QStringLiteral("25 %"), QStringLiteral("50 %"), QStringLiteral("75 %"),
                          QStringLiteral("100 %"), QStringLiteral("150 %"), QStringLiteral("200 %"),
                          QStringLiteral("400 %")});
    zoomCombo_->setMinimumContentsLength(6);
    zoomCombo_->setToolTip(QStringLiteral("Zoom (Ctrl+wheel; Ctrl+0 fit, Ctrl+1 100 %)"));
    connect(zoomCombo_, &QComboBox::textActivated, this, [this](const QString& t) { applyZoomText(t); });
    connect(zoomCombo_->lineEdit(), &QLineEdit::editingFinished, this,
            [this] { applyZoomText(zoomCombo_->currentText()); });
    statusBar()->addPermanentWidget(zoomCombo_);
}

void EditorWindow::applyZoomText(const QString& text) {
    if (!view_) return;
    QString t = text.trimmed();
    if (t.compare(QLatin1String("Fit"), Qt::CaseInsensitive) == 0) {
        view_->fitToWindow();
        return;
    }
    t.remove(QLatin1Char('%'));
    bool ok = false;
    const double percent = t.trimmed().toDouble(&ok);
    if (ok && percent > 0) view_->zoomBy(percent / 100.0 / view_->zoom());
    zoomChanged();  // shows the zoom actually applied (clamped, or unchanged on bad input)
}

void EditorWindow::applyTheme() {
    if (view_) view_->setBackgroundBrush(ui::tokens().canvas);
    if (analyzeAction_) analyzeAction_->setIcon(ui::icon(ui::Icon::Analyze, ui::tokens().onAccent));
}

void EditorWindow::fitActionLabels() {
    if (!copyButton_) return;
    const Qt::ToolButtonStyle style = width() >= labelsWidth_ ? Qt::ToolButtonTextBesideIcon : Qt::ToolButtonIconOnly;
    for (QToolButton* b : {copyButton_, saveButton_, analyzeButton_}) {
        if (b->toolButtonStyle() != style) b->setToolButtonStyle(style);
    }
}

void EditorWindow::setAnalysisChoice(const AnalysisChoice& choice) {
    analysisChoice_ = choice;
    QString backend;
    if (choice.useSettings) backend = QStringLiteral("settings default");
    else if (choice.ocrRulesOnly) backend = QStringLiteral("OCR + rules only");
    else backend = choice.model;
    analyzeAction_->setToolTip(
        QStringLiteral("Find sensitive data and add redactions (%1). The arrow picks another model.").arg(backend));
}

void EditorWindow::modelListUpdated() {
    if (analyzeMenu_ && analyzeMenu_->isVisible()) rebuildAnalyzeMenu();
}

void EditorWindow::rebuildAnalyzeMenu() {
    analyzeMenu_->clear();
    const AppSettings s = AppSettings::load();
    const ModelCache& cache = modelCache();
    auto* group = new QActionGroup(analyzeMenu_);
    auto add = [this, group](const QString& text, const AnalysisChoice& choice, bool checked) {
        QAction* a = analyzeMenu_->addAction(text);
        a->setCheckable(true);
        a->setChecked(checked);
        group->addAction(a);
        connect(a, &QAction::triggered, this, [this, choice] {
            setAnalysisChoice(choice);
            if (analyzeAction_->isEnabled()) startAnalysis();
        });
    };
    const AnalysisChoice& current = analysisChoice_;
    const QString defaultName =
        s.detectionMode == DetectionMode::OcrRulesOnly ? QStringLiteral("OCR + rules only") : s.ollamaModel;

    analyzeMenu_->addSection(QStringLiteral("Analyze with"));
    add(QStringLiteral("Settings default (%1)").arg(defaultName), AnalysisChoice{}, current.useSettings);
    QStringList models = cache.models;
    if (!current.useSettings && !current.ocrRulesOnly && !current.model.isEmpty() && !models.contains(current.model))
        models.prepend(current.model);
    for (const QString& m : std::as_const(models)) {
        add(m, AnalysisChoice{false, false, m}, !current.useSettings && !current.ocrRulesOnly && current.model == m);
    }
    QString note;
    if (!cache.loaded) note = QStringLiteral("Loading the installed models...");
    else if (!cache.error.isEmpty()) note = QStringLiteral("Ollama is not reachable");
    else if (cache.models.isEmpty()) note = QStringLiteral("No Ollama model installed");
    if (!note.isEmpty()) analyzeMenu_->addAction(note)->setEnabled(false);
    analyzeMenu_->addSeparator();
    add(QStringLiteral("OCR + rules only (no AI)"), AnalysisChoice{false, true, {}},
        !current.useSettings && current.ocrRulesOnly);

    requestModelList(s.ollamaHost);  // refreshed in the background for the next opening
}

void EditorWindow::refreshProperties() {
    const QList<QGraphicsItem*> sel = selectedAnnotations();
    shownProps_ = sel.isEmpty() ? toolProps_.value(int(tool())) : asAnnot(sel.first())->state().props;
    updatingProps_ = true;
    strokeButton_->setColor(shownProps_.stroke);
    fillButton_->setColor(shownProps_.fill);
    widthSpin_->setValue(shownProps_.width);
    arrowCombo_->setCurrentIndex(int(shownProps_.arrows));
    fontCombo_->setCurrentFont(QFont(shownProps_.fontFamily));
    fontSizeCombo_->setCurrentText(QString::number(shownProps_.fontSize));
    boldButton_->setChecked(shownProps_.bold);
    textBgButton_->setColor(shownProps_.textBackground);
    redactionStyleCombo_->setCurrentIndex(shownProps_.redactionStyle == RedactionStyle::SolidBox ? 1 : 0);
    pixelSizeSpin_->setValue(shownProps_.pixelSize);
    redactionColorButton_->setColor(shownProps_.redactionColor);
    updatingProps_ = false;
    updatePropertyVisibility(!sel.isEmpty());
}

void EditorWindow::updatePropertyVisibility(bool hasSelection) {
    QSet<ItemKind> kinds;
    if (hasSelection) {
        for (QGraphicsItem* item : selectedAnnotations()) kinds.insert(asAnnot(item)->state().kind);
    } else if (const std::optional<ItemKind> k = kindOfTool(tool())) {
        kinds.insert(*k);
    }
    auto has = [&kinds](std::initializer_list<ItemKind> list) {
        return std::any_of(list.begin(), list.end(), [&kinds](ItemKind k) { return kinds.contains(k); });
    };
    using K = ItemKind;
    const bool crop = !hasSelection && tool() == Tool::Crop;
    const bool text = has({K::Text});
    const bool redaction = has({K::Redaction});

    strokeGroup_->setVisible(has({K::Frame, K::Ellipse, K::Line, K::Arrow, K::Pen, K::Text}));
    strokeLabel_->setText(kinds.contains(K::Ellipse) ? QStringLiteral("Outline") : QStringLiteral("Color"));
    fillGroup_->setVisible(has({K::Rectangle, K::Ellipse}));
    widthGroup_->setVisible(has({K::Frame, K::Ellipse, K::Line, K::Arrow, K::Pen}));
    arrowsGroup_->setVisible(has({K::Arrow}));
    fontGroup_->setVisible(text);
    fontSizeGroup_->setVisible(text);
    boldGroup_->setVisible(text);
    textBgGroup_->setVisible(text);
    redactionStyleGroup_->setVisible(redaction);
    pixelSizeGroup_->setVisible(redaction && shownProps_.redactionStyle == RedactionStyle::Pixelate);
    boxColorGroup_->setVisible(redaction && shownProps_.redactionStyle == RedactionStyle::SolidBox);
    cropGroup_->setVisible(crop);
    hintGroup_->setVisible(kinds.isEmpty() && !crop);
}

void EditorWindow::updateSelectionActions() {
    const bool any = !selectedAnnotations().isEmpty();
    for (QAction* a : std::as_const(selectionActions_)) a->setEnabled(any);
}


void EditorWindow::applyProperty(const std::function<void(ItemProps&)>& change, const QString& undoText) {
    if (updatingProps_) return;
    const QList<QGraphicsItem*> sel = selectedAnnotations();
    if (sel.isEmpty()) {
        change(toolProps_[int(tool())]);
    } else {
        QVector<StateChange> changes;
        for (QGraphicsItem* item : sel) {
            AnnotItem* a = asAnnot(item);
            const ItemState before = a->state();
            ItemState after = before;
            change(after.props);
            auto* text = dynamic_cast<TextItem*>(item);
            if (text && text->isNew) {
                a->setState(after);  // not committed yet: no undo entry
                continue;
            }
            changes.append({item, before, after});
        }
        if (!changes.isEmpty()) push(new SetStatesCommand(changes, undoText));
    }
    refreshProperties();
}

QList<QGraphicsItem*> EditorWindow::annotationItems() const { return scene_->annotationItems(); }

QList<QGraphicsItem*> EditorWindow::selectedAnnotations() const {
    QList<QGraphicsItem*> out;
    for (QGraphicsItem* item : scene_->annotationItems()) {
        if (item->isSelected()) out << item;
    }
    return out;
}

void EditorWindow::setTool(Tool tool) {
    if (QAction* a = toolActions_.value(int(tool))) a->setChecked(true);
    if (tool != Tool::Select) scene_->clearSelection();
    view_->setTool(tool);
    refreshProperties();
}

Tool EditorWindow::tool() const { return view_ ? view_->tool() : Tool::Select; }

ItemProps EditorWindow::toolProps(Tool tool) const { return toolProps_.value(int(tool)); }

void EditorWindow::push(QUndoCommand* command) { undo_->push(command); }

QGraphicsItem* EditorWindow::addItem(const ItemState& state, const QString& undoText) {
    ItemState st = state;
    const QList<QGraphicsItem*> items = annotationItems();
    if (st.z == 0 && !items.isEmpty()) st.z = items.last()->zValue() + 1;
    QGraphicsItem* item = createItem(st);
    if (auto* t = dynamic_cast<TextItem*>(item)) {
        t->onEditingFinished = [this](TextItem* ti, const ItemState& before) { textEditingFinished(ti, before); };
    }
    push(new AddItemsCommand(scene_, {item}, undoText));
    return item;
}

void EditorWindow::deleteSelected() {
    const QList<QGraphicsItem*> sel = selectedAnnotations();
    if (sel.isEmpty()) return;
    push(new RemoveItemsCommand(scene_, sel, QStringLiteral("Delete")));
}

namespace {

// Moves each selected item one step up (forward = true) or down in the stacking order, then
// renumbers the z values 0..n-1.
QVector<StateChange> reorder(const QList<QGraphicsItem*>& items, bool forward) {
    QList<QGraphicsItem*> order = items;  // bottom to top
    const int n = int(order.size());
    if (forward) {
        for (int i = n - 2; i >= 0; --i) {
            if (order[i]->isSelected() && !order[i + 1]->isSelected()) order.swapItemsAt(i, i + 1);
        }
    } else {
        for (int i = 1; i < n; ++i) {
            if (order[i]->isSelected() && !order[i - 1]->isSelected()) order.swapItemsAt(i, i - 1);
        }
    }
    QVector<StateChange> changes;
    for (int i = 0; i < n; ++i) {
        AnnotItem* a = asAnnot(order[i]);
        const ItemState before = a->state();
        if (before.z == i) continue;
        ItemState after = before;
        after.z = i;
        changes.append({order[i], before, after});
    }
    return changes;
}

}  // namespace

void EditorWindow::bringForward() {
    const QVector<StateChange> changes = reorder(annotationItems(), true);
    if (!changes.isEmpty()) push(new SetStatesCommand(changes, QStringLiteral("Bring forward")));
}

void EditorWindow::sendBackward() {
    const QVector<StateChange> changes = reorder(annotationItems(), false);
    if (!changes.isEmpty()) push(new SetStatesCommand(changes, QStringLiteral("Send backward")));
}

void EditorWindow::copyItems() {
    g_itemClipboard.clear();
    for (QGraphicsItem* item : selectedAnnotations()) g_itemClipboard << asAnnot(item)->state();
    if (!g_itemClipboard.isEmpty()) {
        showStatus(QStringLiteral("%1 object(s) copied.").arg(g_itemClipboard.size()), 2000);
    }
}

void EditorWindow::pasteItems() {
    if (g_itemClipboard.isEmpty()) return;
    const QList<QGraphicsItem*> existing = annotationItems();
    qreal z = existing.isEmpty() ? 0 : existing.last()->zValue() + 1;
    QList<QGraphicsItem*> created;
    for (ItemState st : g_itemClipboard) {
        st.pos += QPointF(10, 10);
        st.z = z++;
        QGraphicsItem* item = createItem(st);
        if (auto* t = dynamic_cast<TextItem*>(item)) {
            t->onEditingFinished = [this](TextItem* ti, const ItemState& before) { textEditingFinished(ti, before); };
        }
        created << item;
    }
    // Next paste lands 10 px further.
    for (ItemState& st : g_itemClipboard) st.pos += QPointF(10, 10);
    push(new AddItemsCommand(scene_, created, QStringLiteral("Paste")));
    scene_->clearSelection();
    for (QGraphicsItem* item : created) item->setSelected(true);
}

void EditorWindow::textEditingFinished(TextItem* item, const ItemState& before) {
    if (!scene_ || item->scene() != scene_) return;
    const ItemState after = item->state();
    if (!after.text.trimmed().isEmpty()) {
        // Committed synchronously, so an image operation that ends the editing includes it.
        if (item->isNew) {
            item->isNew = false;
            push(new AddItemsCommand(scene_, {item}, QStringLiteral("Add text")));
        } else if (after.text != before.text) {
            push(new SetStatesCommand({{item, before, after}}, QStringLiteral("Edit text")));
        }
        return;
    }
    // Removing an emptied text is deferred: this runs inside the item's focus-out handler.
    QPointer<TextItem> guard(item);
    QTimer::singleShot(0, this, [this, guard, before] {
        if (!guard || !scene_ || guard->scene() != scene_ || guard->isEditing()) return;
        TextItem* t = guard.data();
        if (!t->toPlainText().trimmed().isEmpty()) return;
        if (t->isNew) {
            scene_->removeItem(t);
            delete t;
        } else {
            t->setState(before);
            push(new RemoveItemsCommand(scene_, {t}, QStringLiteral("Delete text")));
        }
    });
}

void EditorWindow::finishTextEditing() {
    for (QGraphicsItem* item : scene_->annotationItems()) {
        if (auto* t = dynamic_cast<TextItem*>(item)) t->endEditing();
    }
    scene_->clearFocus();
}

// ---------------------------------------------------------------- Image operations

void EditorWindow::imageOperation(const QImage& after, const std::function<void(ItemState&)>& transform,
                                  const QString& undoText) {
    finishTextEditing();  // commits a text being typed, so undo restores it too
    QVector<StateChange> changes;
    for (QGraphicsItem* item : annotationItems()) {
        auto* text = dynamic_cast<TextItem*>(item);
        const ItemState before = asAnnot(item)->state();
        ItemState st = before;
        transform(st);
        if (text && text->isNew) {
            text->setState(st);  // not committed yet: follows the image without an undo entry
            continue;
        }
        changes.append({item, before, st});
    }
    push(new ImageOpCommand(scene_, scene_->baseImage(), after, changes, undoText));
    if (view_ && isVisible()) view_->fitToWindow();
}

bool EditorWindow::cropTo(const QRect& rect) {
    const QImage& base = scene_->baseImage();
    const QRect r = rect.normalized().intersected(base.rect());
    if (r.isEmpty() || r == base.rect()) return false;
    const QPointF offset = r.topLeft();
    imageOperation(base.copy(r), [offset](ItemState& s) { s.pos -= offset; }, QStringLiteral("Crop"));
    return true;
}

bool EditorWindow::applyCropTool() {
    if (!scene_->hasCropRect()) return false;
    const QRect r = scene_->cropRect().toRect();
    scene_->clearCropRect();
    return cropTo(r);
}

bool EditorWindow::scaleTo(const QSize& size) {
    const QImage& base = scene_->baseImage();
    if (size.isEmpty() || size == base.size()) return false;
    const qreal sx = qreal(size.width()) / base.width();
    const qreal sy = qreal(size.height()) / base.height();
    imageOperation(base.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation),
                   [sx, sy](ItemState& s) { scaleState(s, sx, sy); }, QStringLiteral("Scale"));
    return true;
}

bool EditorWindow::expandCanvas(const QMargins& m, const QColor& color) {
    if (m.isNull() || m.left() < 0 || m.top() < 0 || m.right() < 0 || m.bottom() < 0) return false;
    const QImage& base = scene_->baseImage();
    QImage out(base.width() + m.left() + m.right(), base.height() + m.top() + m.bottom(),
               QImage::Format_ARGB32);
    out.fill(color);
    {
        QPainter p(&out);
        p.setCompositionMode(QPainter::CompositionMode_Source);
        p.drawImage(m.left(), m.top(), base);
    }
    const QPointF offset(m.left(), m.top());
    imageOperation(out, [offset](ItemState& s) { s.pos += offset; }, QStringLiteral("Expand canvas"));
    return true;
}

// ---------------------------------------------------------------- Output

QImage EditorWindow::renderExport() {
    finishTextEditing();  // no text cursor in the export
    return scene_->renderExport();
}

void EditorWindow::afterOutput() {
    if (settings_.closeEditorAfterCopyOrSave) QTimer::singleShot(0, this, &QWidget::close);
}

void EditorWindow::copyImage() {
    QGuiApplication::clipboard()->setMimeData(makeImageMimeData(renderExport()));
    showStatus(QStringLiteral("Image copied to the clipboard."));
    afterOutput();
}

bool EditorWindow::saveTo(const QString& path) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    if (!writeImage(renderExport(), path, settings_.jpgQuality)) {
        ui::showWarning(this, QStringLiteral("Save"), QStringLiteral("Could not write %1").arg(path));
        return false;
    }
    showStatus(QStringLiteral("Saved %1").arg(QDir::toNativeSeparators(path)));
    return true;
}

QString EditorWindow::quickSave() {
    QString folder = settings_.saveFolder;
    if (folder.isEmpty()) folder = AppSettings::defaults().saveFolder;
    if (!QDir().mkpath(folder)) {
        ui::showWarning(this, QStringLiteral("Save"), QStringLiteral("Could not create %1").arg(folder));
        return {};
    }
    const QString ext = settings_.defaultFormat.compare(QLatin1String("jpg"), Qt::CaseInsensitive) == 0
                            ? QStringLiteral("jpg")
                            : QStringLiteral("png");
    const QString path = uniqueFilePath(
        folder, expandFilenamePattern(settings_.filenamePattern, QDateTime::currentDateTime()), ext);
    if (!saveTo(path)) return {};
    afterOutput();
    return path;
}

void EditorWindow::saveAs() {
    QString folder = settings_.saveFolder;
    if (folder.isEmpty()) folder = AppSettings::defaults().saveFolder;
    const bool jpg = settings_.defaultFormat.compare(QLatin1String("jpg"), Qt::CaseInsensitive) == 0;
    const QString pngFilter = QStringLiteral("PNG image (*.png)");
    const QString jpgFilter = QStringLiteral("JPEG image (*.jpg *.jpeg)");
    QString selected = jpg ? jpgFilter : pngFilter;
    const QString name = expandFilenamePattern(settings_.filenamePattern, QDateTime::currentDateTime()) +
                         (jpg ? QStringLiteral(".jpg") : QStringLiteral(".png"));
    const QString webpFilter = QStringLiteral("WebP image, lossless (*.webp)");
    QString path = ui::pickSaveFileName(
        this, QStringLiteral("Save as"), QDir(folder).filePath(name),
        pngFilter + QStringLiteral(";;") + jpgFilter + QStringLiteral(";;") + webpFilter, &selected);
    if (path.isEmpty()) return;
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix != QLatin1String("png") && suffix != QLatin1String("jpg") && suffix != QLatin1String("jpeg") &&
        suffix != QLatin1String("webp")) {
        path += selected == jpgFilter    ? QStringLiteral(".jpg")
                : selected == webpFilter ? QStringLiteral(".webp")
                                         : QStringLiteral(".png");
    }
    if (saveTo(path)) afterOutput();
}

void EditorWindow::zoomChanged() {
    if (!zoomCombo_ || !view_) return;
    const QSignalBlocker block(zoomCombo_);
    zoomCombo_->setEditText(QStringLiteral("%1 %").arg(qRound(view_->zoom() * 100)));
}

// ---------------------------------------------------------------- IEditorDocument

QImage EditorWindow::baseImage() const { return scene_->baseImage(); }

quint64 EditorWindow::baseGeneration() const { return scene_->baseGeneration(); }

void EditorWindow::addRedactions(const QVector<RedactionSpec>& redactions, const QString& undoText) {
    if (redactions.isEmpty()) return;
    const QList<QGraphicsItem*> existing = annotationItems();
    qreal z = existing.isEmpty() ? 0 : existing.last()->zValue() + 1;
    QList<QGraphicsItem*> items;
    for (const RedactionSpec& spec : redactions) {
        ItemState st;
        st.kind = ItemKind::Redaction;
        st.rect = QRectF(spec.rect);
        st.z = z++;
        st.props = toolProps(Tool::Redaction);
        st.props.redactionStyle = spec.style;
        st.props.pixelSize = std::max(2, spec.pixelSize);
        st.props.redactionColor = spec.color;
        st.props.redactionColor.setAlpha(255);  // never a translucent box
        st.category = spec.category;
        st.matchText = spec.text;
        st.source = spec.source.isEmpty() ? QStringLiteral("manual") : spec.source;
        st.reason = spec.reason;
        items << createItem(st);
    }
    push(new AddItemsCommand(scene_, items, undoText));
}

void EditorWindow::setAnalysisProgress(bool running, int percent, const QString& text) {
    progressBox_->setVisible(running);
    progressLabel_->setText(text);
    if (percent < 0) {
        progressBar_->setRange(0, 0);
    } else {
        progressBar_->setRange(0, 100);
        progressBar_->setValue(std::clamp(percent, 0, 100));
    }
    if (analyzeAction_) analyzeAction_->setEnabled(!running && static_cast<bool>(analysisHandler().start));
}

void EditorWindow::showStatus(const QString& message, int timeoutMs) {
    statusBar()->showMessage(message, timeoutMs);
}

void EditorWindow::startAnalysis() {
    const AnalysisHandler& h = analysisHandler();
    if (h.start) h.start(this);
}

void EditorWindow::callClosing() {
    if (closingCalled_) return;
    closingCalled_ = true;
    const AnalysisHandler& h = analysisHandler();
    if (h.closing) h.closing(this);
}

// ---------------------------------------------------------------- Events

void EditorWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    if (!firstShow_) return;
    firstShow_ = false;
    const QSize img = scene_->baseImage().size();
    const QSize vp = view_->viewport()->size();
    if (img.width() > vp.width() || img.height() > vp.height()) view_->fitToWindow();
    else view_->actualSize();
    view_->setFocus();
    if (options_.autoAnalyze) {
        QTimer::singleShot(0, this, [this] { startAnalysis(); });
    }
}

void EditorWindow::changeEvent(QEvent* event) {
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange) applyTheme();
}

void EditorWindow::resizeEvent(QResizeEvent* event) {
    QMainWindow::resizeEvent(event);
    fitActionLabels();
}

void EditorWindow::closeEvent(QCloseEvent* event) {
    QMainWindow::closeEvent(event);
    if (event->isAccepted()) callClosing();
}

void EditorWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (!imagePathsOf(event->mimeData()).isEmpty() || event->mimeData()->hasImage()) {
        event->acceptProposedAction();
    }
}

void EditorWindow::dropEvent(QDropEvent* event) {
    const QStringList paths = imagePathsOf(event->mimeData());
    bool opened = false;
    for (const QString& path : paths) {
        const QImage img(path);
        if (img.isNull()) continue;
        EditorOptions opts;
        opts.title = QFileInfo(path).fileName();
        aa::openEditor(img, opts);
        opened = true;
    }
    if (!opened && event->mimeData()->hasImage()) {
        const QImage img = qvariant_cast<QImage>(event->mimeData()->imageData());
        if (!img.isNull()) {
            aa::openEditor(img, {});
            opened = true;
        }
    }
    if (opened) event->acceptProposedAction();
}

}  // namespace aa::editor
