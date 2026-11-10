#include "EditorWindow.h"

#include "EditorCommands.h"
#include "EditorItems.h"
#include "EditorOutput.h"
#include "EditorScene.h"
#include "EditorView.h"
#include "ImageDialogs.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontComboBox>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QUndoStack>
#include <QUrl>

#include <algorithm>

namespace aa::editor {

namespace {

int g_openCount = 0;
// Items copied with Ctrl+C, shared by all editor windows of the process.
QVector<ItemState> g_itemClipboard;

QIcon swatchIcon(const QColor& color) {
    QPixmap pm(16, 16);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.fillRect(QRect(0, 0, 16, 16), QBrush(Qt::lightGray, Qt::Dense4Pattern));
    p.fillRect(QRect(0, 0, 16, 16), color);
    p.setPen(Qt::darkGray);
    p.drawRect(0, 0, 15, 15);
    return QIcon(pm);
}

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

}  // namespace

EditorWindow::EditorWindow(const QImage& image, const EditorOptions& options,
                           const AppSettings& settings, QWidget* parent)
    : QMainWindow(parent), settings_(settings), options_(options) {
    ++g_openCount;
    setAttribute(Qt::WA_DeleteOnClose);
    setAcceptDrops(true);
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
    setCentralWidget(view_);

    buildActions();
    buildPropertiesBar();

    // Status bar: zoom + analysis progress.
    zoomLabel_ = new QLabel;
    statusBar()->addPermanentWidget(zoomLabel_);
    progressBox_ = new QWidget;
    auto* pl = new QHBoxLayout(progressBox_);
    pl->setContentsMargins(0, 0, 0, 0);
    progressLabel_ = new QLabel;
    progressBar_ = new QProgressBar;
    progressBar_->setMaximumWidth(180);
    progressBar_->setTextVisible(false);
    cancelButton_ = new QPushButton(QStringLiteral("Cancel"));
    pl->addWidget(progressLabel_);
    pl->addWidget(progressBar_);
    pl->addWidget(cancelButton_);
    statusBar()->addPermanentWidget(progressBox_);
    progressBox_->hide();
    connect(cancelButton_, &QPushButton::clicked, this, [this] {
        const AnalysisHandler& h = analysisHandler();
        if (h.cancel) h.cancel(this);
    });

    connect(scene_, &QGraphicsScene::selectionChanged, this, [this] { refreshProperties(); });
    refreshProperties();
    zoomChanged();

    // Initial size: the image plus room for the bars, at most 85 % of the screen.
    QSize size = image.size() + QSize(60, 160);
    if (const QScreen* screen = QGuiApplication::primaryScreen()) {
        const QSize avail = screen->availableSize() * 0.85;
        size = size.boundedTo(avail);
    }
    resize(size.expandedTo(QSize(900, 600)));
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

void EditorWindow::buildActions() {
    QToolBar* bar = addToolBar(QStringLiteral("Main"));
    bar->setObjectName(QStringLiteral("mainToolBar"));
    bar->setMovable(false);
    bar->setToolButtonStyle(Qt::ToolButtonTextOnly);

    auto add = [this, bar](const QString& text, const QKeySequence& key, auto slot) {
        auto* a = new QAction(text, this);
        if (!key.isEmpty()) {
            a->setShortcut(key);
            a->setToolTip(QStringLiteral("%1 (%2)").arg(text, key.toString(QKeySequence::NativeText)));
        }
        connect(a, &QAction::triggered, this, slot);
        bar->addAction(a);
        return a;
    };

    add(QStringLiteral("Copy"), QKeySequence(QStringLiteral("Ctrl+Shift+C")), [this] { copyImage(); });
    add(QStringLiteral("Save"), QKeySequence::Save, [this] { quickSave(); });
    add(QStringLiteral("Save as"), QKeySequence(QStringLiteral("Ctrl+Shift+S")), [this] { saveAs(); });
    bar->addSeparator();

    QAction* undoAction = undo_->createUndoAction(this, QStringLiteral("Undo"));
    undoAction->setShortcut(QKeySequence::Undo);
    QAction* redoAction = undo_->createRedoAction(this, QStringLiteral("Redo"));
    redoAction->setShortcuts({QKeySequence(QStringLiteral("Ctrl+Y")), QKeySequence(QStringLiteral("Ctrl+Shift+Z"))});
    bar->addAction(undoAction);
    bar->addAction(redoAction);
    bar->addSeparator();

    toolGroup_ = new QActionGroup(this);
    const QList<QPair<Tool, QString>> tools = {
        {Tool::Select, QStringLiteral("Select")},       {Tool::Frame, QStringLiteral("Frame")},
        {Tool::Rectangle, QStringLiteral("Rectangle")}, {Tool::Ellipse, QStringLiteral("Ellipse")},
        {Tool::Line, QStringLiteral("Line")},           {Tool::Arrow, QStringLiteral("Arrow")},
        {Tool::Pen, QStringLiteral("Pen")},             {Tool::Text, QStringLiteral("Text")},
        {Tool::Redaction, QStringLiteral("Redact")},    {Tool::Crop, QStringLiteral("Crop")},
    };
    for (const auto& [tool, name] : tools) {
        auto* a = new QAction(name, this);
        a->setCheckable(true);
        toolGroup_->addAction(a);
        bar->addAction(a);
        toolActions_[int(tool)] = a;
        connect(a, &QAction::triggered, this, [this, t = tool] { setTool(t); });
    }
    toolActions_[int(Tool::Select)]->setChecked(true);
    bar->addSeparator();

    add(QStringLiteral("Scale..."), QKeySequence(), [this] {
        ScaleDialog dlg(scene_->baseImage().size(), this);
        if (dlg.exec() == QDialog::Accepted) scaleTo(dlg.result());
    });
    add(QStringLiteral("Expand canvas..."), QKeySequence(), [this] {
        ExpandDialog dlg(Qt::white, this);
        if (dlg.exec() == QDialog::Accepted) expandCanvas(dlg.margins(), dlg.color());
    });
    bar->addSeparator();
    add(QStringLiteral("Bring forward"), QKeySequence(QStringLiteral("Ctrl+]")), [this] { bringForward(); });
    add(QStringLiteral("Send backward"), QKeySequence(QStringLiteral("Ctrl+[")), [this] { sendBackward(); });
    add(QStringLiteral("Delete"), QKeySequence::Delete, [this] { deleteSelected(); });
    bar->addSeparator();
    add(QStringLiteral("Fit"), QKeySequence(QStringLiteral("Ctrl+0")), [this] { view_->fitToWindow(); });
    add(QStringLiteral("100 %"), QKeySequence(QStringLiteral("Ctrl+1")), [this] { view_->actualSize(); });
    bar->addSeparator();
    analyzeAction_ = add(QStringLiteral("Analyze"), QKeySequence(), [this] { startAnalysis(); });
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
}

QToolButton* EditorWindow::colorButton(const QString& tip, const std::function<QColor()>& get,
                                       const std::function<void(const QColor&)>& set, bool alpha) {
    auto* b = new QToolButton;
    b->setToolTip(tip);
    b->setText(tip);
    b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    connect(b, &QToolButton::clicked, this, [this, tip, get, set, alpha] {
        const QColor c = QColorDialog::getColor(get(), this, tip,
                                                alpha ? QColorDialog::ShowAlphaChannel
                                                      : QColorDialog::ColorDialogOptions());
        if (c.isValid()) set(c);
    });
    return b;
}

void EditorWindow::buildPropertiesBar() {
    addToolBarBreak();
    QToolBar* bar = addToolBar(QStringLiteral("Properties"));
    bar->setObjectName(QStringLiteral("propertiesToolBar"));
    bar->setMovable(false);

    strokeButton_ = colorButton(QStringLiteral("Stroke"), [this] { return shownProps_.stroke; },
                                [this](const QColor& c) {
                                    applyProperty([c](ItemProps& p) { p.stroke = c; }, QStringLiteral("Stroke color"));
                                });
    fillButton_ = colorButton(QStringLiteral("Fill"), [this] { return shownProps_.fill; },
                              [this](const QColor& c) {
                                  applyProperty([c](ItemProps& p) { p.fill = c; }, QStringLiteral("Fill color"));
                              });
    bar->addWidget(strokeButton_);
    bar->addWidget(fillButton_);

    bar->addWidget(new QLabel(QStringLiteral(" Width ")));
    widthSpin_ = new QSpinBox;
    widthSpin_->setRange(1, 50);
    bar->addWidget(widthSpin_);
    connect(widthSpin_, &QSpinBox::valueChanged, this, [this](int v) {
        applyProperty([v](ItemProps& p) { p.width = v; }, QStringLiteral("Line width"));
    });

    bar->addWidget(new QLabel(QStringLiteral(" Arrows ")));
    arrowCombo_ = new QComboBox;
    arrowCombo_->addItems({QStringLiteral("None"), QStringLiteral("End"), QStringLiteral("Both")});
    bar->addWidget(arrowCombo_);
    connect(arrowCombo_, &QComboBox::currentIndexChanged, this, [this](int i) {
        applyProperty([i](ItemProps& p) { p.arrows = ArrowHeads(i); }, QStringLiteral("Arrow heads"));
    });
    bar->addSeparator();

    fontCombo_ = new QFontComboBox;
    fontCombo_->setMaximumWidth(180);
    bar->addWidget(fontCombo_);
    connect(fontCombo_, &QFontComboBox::currentFontChanged, this, [this](const QFont& f) {
        const QString family = f.family();
        applyProperty([family](ItemProps& p) { p.fontFamily = family; }, QStringLiteral("Font"));
    });
    fontSizeSpin_ = new QSpinBox;
    fontSizeSpin_->setRange(4, 400);
    fontSizeSpin_->setSuffix(QStringLiteral(" px"));
    bar->addWidget(fontSizeSpin_);
    connect(fontSizeSpin_, &QSpinBox::valueChanged, this, [this](int v) {
        applyProperty([v](ItemProps& p) { p.fontSize = v; }, QStringLiteral("Font size"));
    });
    boldCheck_ = new QCheckBox(QStringLiteral("Bold"));
    bar->addWidget(boldCheck_);
    connect(boldCheck_, &QCheckBox::toggled, this, [this](bool b) {
        applyProperty([b](ItemProps& p) { p.bold = b; }, QStringLiteral("Bold"));
    });
    textBgButton_ = colorButton(QStringLiteral("Text background"), [this] { return shownProps_.textBackground; },
                                [this](const QColor& c) {
                                    applyProperty([c](ItemProps& p) { p.textBackground = c; },
                                                  QStringLiteral("Text background"));
                                });
    bar->addWidget(textBgButton_);
    bar->addSeparator();

    bar->addWidget(new QLabel(QStringLiteral(" Redaction ")));
    redactionStyleCombo_ = new QComboBox;
    redactionStyleCombo_->addItems({QStringLiteral("Pixelate"), QStringLiteral("Solid box")});
    bar->addWidget(redactionStyleCombo_);
    connect(redactionStyleCombo_, &QComboBox::currentIndexChanged, this, [this](int i) {
        const RedactionStyle s = i == 1 ? RedactionStyle::SolidBox : RedactionStyle::Pixelate;
        applyProperty([s](ItemProps& p) { p.redactionStyle = s; }, QStringLiteral("Redaction style"));
    });
    pixelSizeSpin_ = new QSpinBox;
    pixelSizeSpin_->setRange(2, 200);
    pixelSizeSpin_->setPrefix(QStringLiteral("Pixel "));
    bar->addWidget(pixelSizeSpin_);
    connect(pixelSizeSpin_, &QSpinBox::valueChanged, this, [this](int v) {
        applyProperty([v](ItemProps& p) { p.pixelSize = v; }, QStringLiteral("Pixel size"));
    });
    redactionColorButton_ = colorButton(QStringLiteral("Box color"), [this] { return shownProps_.redactionColor; },
                                        [this](const QColor& c) {
                                            QColor opaque = c;
                                            opaque.setAlpha(255);
                                            applyProperty([opaque](ItemProps& p) { p.redactionColor = opaque; },
                                                          QStringLiteral("Box color"));
                                        },
                                        false);
    bar->addWidget(redactionColorButton_);
}

void EditorWindow::refreshProperties() {
    const QList<QGraphicsItem*> sel = selectedAnnotations();
    shownProps_ = sel.isEmpty() ? toolProps_.value(int(tool())) : asAnnot(sel.first())->state().props;
    updatingProps_ = true;
    strokeButton_->setIcon(swatchIcon(shownProps_.stroke));
    fillButton_->setIcon(swatchIcon(shownProps_.fill));
    widthSpin_->setValue(shownProps_.width);
    arrowCombo_->setCurrentIndex(int(shownProps_.arrows));
    fontCombo_->setCurrentFont(QFont(shownProps_.fontFamily));
    fontSizeSpin_->setValue(shownProps_.fontSize);
    boldCheck_->setChecked(shownProps_.bold);
    textBgButton_->setIcon(swatchIcon(shownProps_.textBackground));
    redactionStyleCombo_->setCurrentIndex(shownProps_.redactionStyle == RedactionStyle::SolidBox ? 1 : 0);
    pixelSizeSpin_->setValue(shownProps_.pixelSize);
    redactionColorButton_->setIcon(swatchIcon(shownProps_.redactionColor));
    updatingProps_ = false;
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
        QMessageBox::warning(this, QStringLiteral("Save"), QStringLiteral("Could not write %1").arg(path));
        return false;
    }
    showStatus(QStringLiteral("Saved %1").arg(QDir::toNativeSeparators(path)));
    return true;
}

QString EditorWindow::quickSave() {
    QString folder = settings_.saveFolder;
    if (folder.isEmpty()) folder = AppSettings::defaults().saveFolder;
    if (!QDir().mkpath(folder)) {
        QMessageBox::warning(this, QStringLiteral("Save"), QStringLiteral("Could not create %1").arg(folder));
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
    QString path = QFileDialog::getSaveFileName(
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
    if (zoomLabel_ && view_) zoomLabel_->setText(QStringLiteral("%1 %").arg(qRound(view_->zoom() * 100)));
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
