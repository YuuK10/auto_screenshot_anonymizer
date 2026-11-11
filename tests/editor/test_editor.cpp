// Editor module tests: undo/redo, image operations, analysis hook, export, file names.
#include "DetectApi.h"
#include "EditorCommands.h"
#include "EditorItems.h"
#include "EditorOutput.h"
#include "EditorScene.h"
#include "EditorView.h"
#include "EditorWindow.h"

#include <QApplication>
#include <QEnterEvent>
#include <QFile>
#include <QFileInfo>
#include <QGraphicsItem>
#include <QMimeData>
#include <QPainter>
#include <QComboBox>
#include <QTemporaryDir>
#include <QTest>
#include <QUndoStack>

using namespace aa;
using namespace aa::editor;

namespace {

// Deterministic, non-uniform test image (pixelation visibly changes it).
QImage testImage(int w = 200, int h = 120) {
    QImage img(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            img.setPixel(x, y, qRgb((x * 7) % 256, (y * 13) % 256, ((x + y) * 5) % 256));
    return img;
}

ItemState frameState(const QRectF& rect) {
    ItemState s;
    s.kind = ItemKind::Frame;
    s.rect = rect;
    s.props.stroke = Qt::red;
    s.props.width = 3;
    return s;
}

RedactionSpec spec(const QRect& rect, RedactionStyle style, const QString& source) {
    RedactionSpec r;
    r.rect = rect;
    r.style = style;
    r.pixelSize = 8;
    r.color = Qt::black;
    r.category = QStringLiteral("email");
    r.text = QStringLiteral("john@example.com");
    r.source = source;
    r.reason = QStringLiteral("test");
    return r;
}

std::unique_ptr<EditorWindow> makeWindow(const QImage& img = testImage()) {
    return std::make_unique<EditorWindow>(img, EditorOptions{}, AppSettings::defaults());
}

std::unique_ptr<EditorWindow> makeWindow(const AppSettings& settings) {
    return std::make_unique<EditorWindow>(testImage(), EditorOptions{}, settings);
}

// Sends a mouse event to the view's viewport at the viewport point of `scenePos`.
void sendMouseAtView(EditorView* view, QEvent::Type type, const QPointF& vp, Qt::MouseButton button,
                     Qt::MouseButtons buttons) {
    QMouseEvent e(type, vp, view->viewport()->mapToGlobal(vp), button, buttons, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &e);
}

void sendMouse(EditorView* view, QEvent::Type type, const QPointF& scenePos, Qt::MouseButton button,
               Qt::MouseButtons buttons) {
    sendMouseAtView(view, type, view->mapFromScene(scenePos), button, buttons);
}

void pressAt(EditorView* view, const QPointF& scenePos) {
    sendMouse(view, QEvent::MouseButtonPress, scenePos, Qt::LeftButton, Qt::LeftButton);
}
void dragTo(EditorView* view, const QPointF& scenePos) {
    sendMouse(view, QEvent::MouseMove, scenePos, Qt::NoButton, Qt::LeftButton);
}
void hoverTo(EditorView* view, const QPointF& scenePos) {
    sendMouse(view, QEvent::MouseMove, scenePos, Qt::NoButton, Qt::NoButton);
}
void releaseAt(EditorView* view, const QPointF& scenePos) {
    sendMouse(view, QEvent::MouseButtonRelease, scenePos, Qt::LeftButton, Qt::NoButton);
}

QPointF rounded(const QPointF& p) { return QPointF(std::round(p.x()), std::round(p.y())); }

QRectF sceneRectOf(QGraphicsItem* item) {
    const ItemState s = asAnnot(item)->state();
    return s.rect.translated(s.pos);
}

}  // namespace

class TestEditor : public QObject {
    Q_OBJECT

private slots:
    void undoRedoAddMoveDelete();
    void cropTranslatesItemsAndBumpsGeneration();
    void scaleImage();
    void expandCanvas();
    void addRedactionsIsOneUndoStep();
    void exportExcludesEditorDecorations();
    void exportPixelatesFromBaseImage();
    void zOrder();
    void copyPasteItems();
    void filenamePattern();
    void uniquePath();
    void clipboardMimeData();
    void maskedTooltipText();
    void openCountAndClosing();
    void hiDpiImageExportsAtPixelSize();
    void solidRedactionIsOpaque();
    void fractionalRedactionCoversOuterPixels();
    void editedTextIsCommittedBeforeCrop();
    void sanitizeFileNames();
    void arrowKeysNudgeCreatedShape();
    void arrowKeysClampAndSetting();
    void nudgedPointBeatsScreenRounding();
    void loupeVisibility();
    void loupeTextMatchesImagePixel();
    void loupeIsNotExported();
    void nudgeEndsOnRealMove();
    void nudgeClearedOnToolAndImageChange();
    void arrowKeyModifiers();
    void viewTakesFocusOnEnter();
    void resizeHandleCursors();
};

namespace {

// Every pixel of `rect` in `img` equals `color`.
bool allPixels(const QImage& img, const QRect& rect, QRgb color) {
    for (int y = rect.top(); y <= rect.bottom(); ++y)
        for (int x = rect.left(); x <= rect.right(); ++x)
            if (img.pixel(x, y) != color) return false;
    return true;
}

// Rectangle being created (the last annotation item) in scene coordinates.
QRectF creatingRect(EditorWindow* w) { return sceneRectOf(w->annotationItems().last()); }

void key(EditorView* view, Qt::Key k, Qt::KeyboardModifiers mods = Qt::NoModifier) {
    QTest::keyClick(view, k, mods);
}

}  // namespace

void TestEditor::arrowKeysNudgeCreatedShape() {
    for (const qreal zoom : {1.0, 2.0}) {
        auto w = makeWindow();
        EditorView* v = w->view();
        v->actualSize();
        if (zoom != 1.0) v->zoomBy(zoom);
        QCOMPARE(v->zoom(), zoom);

        // Rectangle: the free corner follows the nudged cursor.
        w->setTool(Tool::Rectangle);
        pressAt(v, QPointF(20, 20));
        dragTo(v, QPointF(50.3, 40.6));
        const QPointF base = rounded(v->cursorScenePos());
        key(v, Qt::Key_Right);
        QCOMPARE(creatingRect(w.get()).bottomRight(), base + QPointF(1, 0));
        key(v, Qt::Key_Down);
        QCOMPARE(creatingRect(w.get()).bottomRight(), base + QPointF(1, 1));
        key(v, Qt::Key_Left, Qt::ShiftModifier);
        QCOMPARE(creatingRect(w.get()).bottomRight(), base + QPointF(-9, 1));
        key(v, Qt::Key_Up, Qt::ShiftModifier);
        QCOMPARE(creatingRect(w.get()).bottomRight(), base + QPointF(-9, -9));
        // The release at the nudged position keeps the nudged point.
        const QRectF before = creatingRect(w.get());
        releaseAt(v, v->cursorScenePos());
        QCOMPARE(w->annotationItems().size(), 1);
        QCOMPARE(sceneRectOf(w->annotationItems().last()), before.normalized());

        // Line: the end point follows.
        w->setTool(Tool::Line);
        pressAt(v, QPointF(30, 30));
        dragTo(v, QPointF(60, 70));
        const QPointF lineBase = rounded(v->cursorScenePos());
        key(v, Qt::Key_Down);
        ItemState st = asAnnot(w->annotationItems().last())->state();
        QCOMPARE(st.line.p2() + st.pos, lineBase + QPointF(0, 1));
        key(v, Qt::Key_Right, Qt::ShiftModifier);
        st = asAnnot(w->annotationItems().last())->state();
        QCOMPARE(st.line.p2() + st.pos, lineBase + QPointF(10, 1));
        releaseAt(v, v->cursorScenePos());

        // Crop: the crop rect follows.
        w->setTool(Tool::Crop);
        pressAt(v, QPointF(10, 10));
        dragTo(v, QPointF(80, 60));
        const QPointF cropBase = rounded(v->cursorScenePos());
        key(v, Qt::Key_Right);
        QCOMPARE(w->editorScene()->cropRect().bottomRight(), cropBase + QPointF(1, 0));
        key(v, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(w->editorScene()->cropRect().bottomRight(), cropBase + QPointF(1, 10));
        releaseAt(v, v->cursorScenePos());
    }
}

void TestEditor::arrowKeysClampAndSetting() {
    {
        // Clamped to the image rect (200 x 120).
        auto w = makeWindow();
        EditorView* v = w->view();
        v->actualSize();
        w->setTool(Tool::Rectangle);
        pressAt(v, QPointF(180, 100));
        dragTo(v, QPointF(195, 115));
        for (int i = 0; i < 3; ++i) key(v, Qt::Key_Right, Qt::ShiftModifier);
        for (int i = 0; i < 3; ++i) key(v, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(creatingRect(w.get()).bottomRight(), QPointF(200, 120));
        key(v, Qt::Key_Left);
        QCOMPARE(creatingRect(w.get()).bottomRight(), QPointF(199, 120));
        releaseAt(v, v->cursorScenePos());
    }
    {
        // Setting off: arrow keys do not move the cursor.
        AppSettings s = AppSettings::defaults();
        s.arrowKeysMoveCursor = false;
        auto w = makeWindow(s);
        EditorView* v = w->view();
        v->actualSize();
        w->setTool(Tool::Rectangle);
        pressAt(v, QPointF(20, 20));
        dragTo(v, QPointF(50, 40));
        const QRectF before = creatingRect(w.get());
        QVERIFY(!v->arrowKeysMoveCursor());
        key(v, Qt::Key_Right);
        key(v, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(creatingRect(w.get()), before);
        releaseAt(v, QPointF(50, 40));
    }
    {
        // Select tool: arrow keys keep their normal behaviour.
        auto w = makeWindow();
        QVERIFY(!w->view()->arrowKeysMoveCursor());
        w->setTool(Tool::Text);
        QVERIFY(!w->view()->arrowKeysMoveCursor());
        w->setTool(Tool::Pen);
        QVERIFY(w->view()->arrowKeysMoveCursor());
    }
}

void TestEditor::nudgedPointBeatsScreenRounding() {
    // At 50 % one image pixel is half a screen pixel: a press where the nudge put the cursor
    // uses the nudged scene point, a real move elsewhere ends the nudge.
    auto w = makeWindow();
    EditorView* v = w->view();
    v->actualSize();
    v->zoomBy(0.5);
    w->setTool(Tool::Rectangle);
    hoverTo(v, QPointF(40, 40));
    key(v, Qt::Key_Right);
    key(v, Qt::Key_Down);
    const QPointF nudged = v->cursorScenePos();
    QCOMPARE(nudged, rounded(nudged));
    pressAt(v, nudged);
    QCOMPARE(creatingRect(w.get()).topLeft(), nudged);
    key(v, Qt::Key_Right);
    QCOMPARE(creatingRect(w.get()).bottomRight(), nudged + QPointF(1, 0));
    dragTo(v, QPointF(90, 90));
    QCOMPARE(v->cursorScenePos(), v->mapToScene(v->mapFromScene(QPointF(90, 90))));
    releaseAt(v, QPointF(90, 90));
}

void TestEditor::loupeVisibility() {
    auto w = makeWindow();
    EditorView* v = w->view();
    v->actualSize();
    w->setTool(Tool::Rectangle);
    QVERIFY(!v->loupeVisible());  // the cursor has not been over the view yet
    hoverTo(v, QPointF(50, 50));
    QVERIFY(v->loupeVisible());
    QVERIFY(!v->loupeRect().isEmpty());
    for (Tool t : {Tool::Frame, Tool::Ellipse, Tool::Line, Tool::Arrow, Tool::Pen, Tool::Redaction, Tool::Crop}) {
        w->setTool(t);
        QVERIFY(v->loupeVisible());
    }
    w->setTool(Tool::Select);
    QVERIFY(!v->loupeVisible());
    QVERIFY(v->loupeRect().isEmpty());
    QVERIFY(v->loupeText().isEmpty());
    w->setTool(Tool::Text);
    QVERIFY(!v->loupeVisible());

    // Space-pan hides it.
    w->setTool(Tool::Rectangle);
    QVERIFY(v->loupeVisible());
    QTest::keyPress(v, Qt::Key_Space);
    QVERIFY(!v->loupeVisible());
    QTest::keyRelease(v, Qt::Key_Space);
    QVERIFY(v->loupeVisible());

    // Leaving the view hides it; it comes back on hover and stays after a nudge.
    QEvent leave(QEvent::Leave);
    QApplication::sendEvent(v->viewport(), &leave);
    QVERIFY(!v->loupeVisible());
    hoverTo(v, QPointF(50, 50));
    QVERIFY(v->loupeVisible());
    key(v, Qt::Key_Right);
    QVERIFY(v->loupeVisible());

    // Setting off: never shown.
    AppSettings s = AppSettings::defaults();
    s.editorMagnifier = false;
    auto off = makeWindow(s);
    off->view()->actualSize();
    off->setTool(Tool::Rectangle);
    hoverTo(off->view(), QPointF(50, 50));
    QVERIFY(!off->view()->loupeVisible());
    QVERIFY(off->view()->loupeRect().isEmpty());
}

void TestEditor::loupeTextMatchesImagePixel() {
    const auto coords = [](const QPointF& p) {
        return QStringLiteral("%1, %2").arg(int(std::floor(p.x()))).arg(int(std::floor(p.y())));
    };
    for (const qreal zoom : {1.0, 2.0}) {
        auto w = makeWindow();
        EditorView* v = w->view();
        v->actualSize();
        if (zoom != 1.0) v->zoomBy(zoom);
        w->setTool(Tool::Rectangle);

        const QPointF target(37.6, 21.2);
        hoverTo(v, target);
        const QPointF under = v->mapToScene(v->mapFromScene(target));
        QVERIFY(std::abs(under.x() - target.x()) <= 1.0 / zoom && std::abs(under.y() - target.y()) <= 1.0 / zoom);
        QCOMPARE(v->loupeText(), coords(under));

        // After a nudge the text names the nudged pixel.
        key(v, Qt::Key_Right);
        const QPointF nudged = v->cursorScenePos();
        QCOMPARE(nudged, rounded(under) + QPointF(1, 0));
        QCOMPARE(v->loupeText(), coords(nudged));

        // While creating: the size in image pixels.
        pressAt(v, nudged);
        for (int i = 0; i < 3; ++i) key(v, Qt::Key_Right);
        for (int i = 0; i < 2; ++i) key(v, Qt::Key_Down);
        QCOMPARE(v->loupeText(), coords(nudged + QPointF(3, 2)) + QStringLiteral("\n3 × 2"));
        releaseAt(v, v->cursorScenePos());
        QCOMPARE(v->loupeText(), coords(nudged + QPointF(3, 2)));

        // While cropping.
        w->setTool(Tool::Crop);
        const QPointF start = v->cursorScenePos();
        pressAt(v, start);
        key(v, Qt::Key_Right, Qt::ShiftModifier);
        key(v, Qt::Key_Down);
        QCOMPARE(v->loupeText(), coords(start + QPointF(10, 1)) + QStringLiteral("\n10 × 1"));
        releaseAt(v, v->cursorScenePos());
    }
}

void TestEditor::loupeIsNotExported() {
    const QImage img = testImage();
    auto w = makeWindow(img);
    w->resize(900, 700);
    w->show();
    QVERIFY(QTest::qWaitForWindowExposed(w.get()));
    EditorView* v = w->view();
    v->actualSize();
    w->addItem(frameState(QRectF(10, 10, 40, 30)));
    w->setTool(Tool::Rectangle);
    const QImage before = w->renderExport();

    hoverTo(v, QPointF(120.5, 80.5));
    QVERIFY(v->loupeVisible());
    const QRect box = v->loupeRect();
    const QImage shown = v->viewport()->grab().toImage();
    QCOMPARE(w->renderExport(), before);

    // The centre cell of the loupe shows the cursor's image pixel (8x, nearest neighbour).
    const QPoint px(int(std::floor(v->cursorScenePos().x())), int(std::floor(v->cursorScenePos().y())));
    const QPoint inCentre = box.topLeft() + QPoint(7 * 8 + 2, 7 * 8 + 2);
    QCOMPARE(QColor(shown.pixel(inCentre)).rgb(), QColor(img.pixel(px)).rgb());

    w->setTool(Tool::Select);
    QVERIFY(!v->loupeVisible());
    const QImage hidden = v->viewport()->grab().toImage();
    QVERIFY(shown.copy(box) != hidden.copy(box));
    QCOMPARE(w->renderExport(), before);
}

void TestEditor::nudgeEndsOnRealMove() {
    auto w = makeWindow();
    EditorView* v = w->view();
    v->actualSize();
    v->zoomBy(2.0);
    w->setTool(Tool::Rectangle);
    pressAt(v, QPointF(20, 20));
    dragTo(v, QPointF(40, 30));
    key(v, Qt::Key_Right);
    QVERIFY(v->nudgeActive());
    const QPointF nudged = v->cursorScenePos();
    const QRectF r = creatingRect(w.get());

    // The move QCursor::setPos produces lands on the nudged point: nothing changes.
    dragTo(v, nudged);
    QVERIFY(v->nudgeActive());
    QCOMPARE(creatingRect(w.get()), r);

    // A real one-pixel move (half an image pixel at 200 %) ends the nudge.
    const QPoint vp = v->mapFromScene(nudged) + QPoint(1, 0);
    sendMouseAtView(v, QEvent::MouseMove, vp, Qt::NoButton, Qt::LeftButton);
    QVERIFY(!v->nudgeActive());
    QCOMPARE(v->cursorScenePos(), v->mapToScene(vp));
    QVERIFY(v->cursorScenePos() != nudged);
    QCOMPARE(creatingRect(w.get()).bottomRight(), v->mapToScene(vp));
    sendMouseAtView(v, QEvent::MouseButtonRelease, vp, Qt::LeftButton, Qt::NoButton);
}

void TestEditor::nudgeClearedOnToolAndImageChange() {
    auto w = makeWindow();
    EditorView* v = w->view();
    v->actualSize();
    w->setTool(Tool::Rectangle);
    hoverTo(v, QPointF(40, 40));
    key(v, Qt::Key_Right);
    QVERIFY(v->nudgeActive());
    w->setTool(Tool::Ellipse);
    QVERIFY(!v->nudgeActive());

    key(v, Qt::Key_Right);
    QVERIFY(v->nudgeActive());
    QVERIFY(w->scaleTo(QSize(100, 60)));
    QVERIFY(!v->nudgeActive());
    key(v, Qt::Key_Right);
    QVERIFY(v->nudgeActive());
    w->undoStack()->undo();
    QVERIFY(!v->nudgeActive());
    key(v, Qt::Key_Right);
    QVERIFY(v->nudgeActive());
    QVERIFY(w->cropTo(QRect(10, 10, 150, 100)));
    QVERIFY(!v->nudgeActive());

    // The created item leaves the scene mid-drag: the drag is abandoned, nothing is added.
    hoverTo(v, QPointF(10, 10));
    pressAt(v, QPointF(10, 10));
    key(v, Qt::Key_Right);
    key(v, Qt::Key_Down);
    QCOMPARE(w->annotationItems().size(), 1);
    QGraphicsItem* item = w->annotationItems().last();
    const int undoCount = w->undoStack()->count();
    w->editorScene()->removeItem(item);
    key(v, Qt::Key_Right);
    QVERIFY(!v->nudgeActive());
    releaseAt(v, v->cursorScenePos());
    QCOMPARE(w->undoStack()->count(), undoCount);
    QVERIFY(w->annotationItems().isEmpty());
    delete item;
}

void TestEditor::arrowKeyModifiers() {
    auto w = makeWindow();
    EditorView* v = w->view();
    v->actualSize();
    w->setTool(Tool::Rectangle);
    pressAt(v, QPointF(20, 20));
    dragTo(v, QPointF(50, 40));
    const QRectF r = creatingRect(w.get());
    key(v, Qt::Key_Right, Qt::ControlModifier);
    key(v, Qt::Key_Down, Qt::AltModifier);
    key(v, Qt::Key_Left, Qt::MetaModifier);
    QCOMPARE(creatingRect(w.get()), r);

    // Keypad arrows nudge like the others.
    const QPointF base = rounded(v->cursorScenePos());
    key(v, Qt::Key_Right, Qt::KeypadModifier);
    QCOMPARE(creatingRect(w.get()).bottomRight(), base + QPointF(1, 0));
    key(v, Qt::Key_Down, Qt::KeypadModifier | Qt::ShiftModifier);
    QCOMPARE(creatingRect(w.get()).bottomRight(), base + QPointF(1, 10));
    releaseAt(v, v->cursorScenePos());
}

void TestEditor::viewTakesFocusOnEnter() {
    auto w = makeWindow();
    w->resize(900, 700);
    w->show();
    QVERIFY(QTest::qWaitForWindowExposed(w.get()));
    EditorView* v = w->view();
    // Another focusable widget, visible with every tool: the editable zoom combo box.
    QComboBox* other = nullptr;
    for (QComboBox* c : w->findChildren<QComboBox*>()) {
        if (c->isVisible() && c->isEditable()) other = c;
    }
    QVERIFY(other);
    QWidget* spin = other;
    const auto enter = [v] {
        QEnterEvent e(QPointF(10, 10), QPointF(10, 10), v->viewport()->mapToGlobal(QPointF(10, 10)));
        QApplication::sendEvent(v->viewport(), &e);
    };

    // Select tool: the focus stays where it is.
    w->setTool(Tool::Select);
    spin->setFocus();
    QCOMPARE(w->focusWidget(), spin);
    enter();
    QCOMPARE(w->focusWidget(), spin);

    // Drawing tool: the view takes the focus, so the arrow keys reach it.
    w->setTool(Tool::Rectangle);
    spin->setFocus();
    QCOMPARE(w->focusWidget(), spin);
    enter();
    QCOMPARE(w->focusWidget(), static_cast<QWidget*>(v));
}

void TestEditor::hiDpiImageExportsAtPixelSize() {
    QImage img = testImage();
    img.setDevicePixelRatio(2.0);
    auto w = makeWindow(img);
    const QRect r(100, 60, 40, 30);
    w->addRedactions({spec(r, RedactionStyle::SolidBox, QStringLiteral("ai"))}, QStringLiteral("x"));
    const QImage out = w->renderExport();
    QCOMPARE(out.size(), QSize(200, 120));
    QVERIFY(allPixels(out, r, qRgb(0, 0, 0)));
    QCOMPARE(out.pixel(150, 100), testImage().pixel(150, 100));
    QCOMPARE(out.pixel(99, 59), testImage().pixel(99, 59));
}

void TestEditor::solidRedactionIsOpaque() {
    auto w = makeWindow();
    RedactionSpec s = spec(QRect(10, 10, 30, 20), RedactionStyle::SolidBox, QStringLiteral("rules"));
    s.color = QColor(0, 0, 255, 0);  // fully transparent request
    w->addRedactions({s}, QStringLiteral("x"));
    QCOMPARE(asAnnot(w->annotationItems().first())->state().props.redactionColor.alpha(), 255);
    QVERIFY(allPixels(w->renderExport(), s.rect, qRgb(0, 0, 255)));
}

void TestEditor::fractionalRedactionCoversOuterPixels() {
    for (RedactionStyle style : {RedactionStyle::SolidBox, RedactionStyle::Pixelate}) {
        // Uniform image: pixelation keeps the color, so coverage is checked the same way.
        QImage img(200, 120, QImage::Format_ARGB32);
        img.fill(Qt::white);
        auto w = makeWindow(img);
        ItemState st;
        st.kind = ItemKind::Redaction;
        st.pos = QPointF(0.4, 0.3);
        st.rect = QRectF(10.3, 5.6, 20.2, 10.5);  // scene: 10.7,5.9 .. 30.9,16.4
        st.props.redactionStyle = style;
        st.props.redactionColor = Qt::black;
        st.props.pixelSize = 4;
        w->addItem(st);
        const QImage out = w->renderExport();
        const QRect outward(QPoint(10, 5), QPoint(30, 16));  // floor left/top, ceil right/bottom
        if (style == RedactionStyle::SolidBox) QVERIFY(allPixels(out, outward, qRgb(0, 0, 0)));
        // Pixels just outside stay untouched.
        QCOMPARE(out.pixel(9, 10), qRgb(255, 255, 255));
        QCOMPARE(out.pixel(31, 10), qRgb(255, 255, 255));
        QCOMPARE(out.pixel(20, 4), qRgb(255, 255, 255));
        QCOMPARE(out.pixel(20, 17), qRgb(255, 255, 255));
    }
    // Pixelate on a non-uniform image: the outward rect equals pixelating that exact region.
    const QImage img = testImage();
    auto w = makeWindow(img);
    ItemState st;
    st.kind = ItemKind::Redaction;
    st.rect = QRectF(10.5, 5.5, 40.2, 30.1);  // outward: 10,5 .. 51,36 (exclusive)
    st.props.redactionStyle = RedactionStyle::Pixelate;
    st.props.pixelSize = 6;
    w->addItem(st);
    const QRect outward(QPoint(10, 5), QPoint(50, 35));
    QImage region = img.copy(outward);
    aa::pixelateRect(region, region.rect(), 6);
    QCOMPARE(w->renderExport().copy(outward), region.convertToFormat(QImage::Format_ARGB32));
}

void TestEditor::editedTextIsCommittedBeforeCrop() {
    auto w = makeWindow();
    ItemState st;
    st.kind = ItemKind::Text;
    st.pos = QPointF(50, 40);
    st.text = QStringLiteral("hello");
    auto* t = new TextItem(st);
    t->isNew = true;
    t->onEditingFinished = [win = w.get()](TextItem* item, const ItemState& before) {
        win->textEditingFinished(item, before);
    };
    w->editorScene()->addItem(t);
    t->startEditing();
    QVERIFY(t->isEditing());

    QVERIFY(w->cropTo(QRect(20, 10, 100, 80)));
    QVERIFY(!t->isEditing());
    QVERIFY(!t->isNew);
    QCOMPARE(t->pos(), QPointF(30, 30));
    w->undoStack()->undo();  // crop
    QCOMPARE(t->pos(), QPointF(50, 40));
    QCOMPARE(t->scene(), w->editorScene());
    w->undoStack()->undo();  // add text
    QVERIFY(t->scene() == nullptr);
    w->undoStack()->redo();
    w->undoStack()->redo();
    QCOMPARE(t->pos(), QPointF(30, 30));
}

void TestEditor::sanitizeFileNames() {
    QCOMPARE(sanitizeFileName(QStringLiteral("a<b>c:d")), QStringLiteral("a_b_c_d"));
    QCOMPARE(sanitizeFileName(QStringLiteral("shot. . ")), QStringLiteral("shot"));
    QCOMPARE(sanitizeFileName(QStringLiteral("CON")), QStringLiteral("_CON"));
    QCOMPARE(sanitizeFileName(QStringLiteral("nul.backup")), QStringLiteral("_nul.backup"));
    QCOMPARE(sanitizeFileName(QStringLiteral("com1")), QStringLiteral("_com1"));
    QCOMPARE(sanitizeFileName(QStringLiteral("console")), QStringLiteral("console"));
    QCOMPARE(sanitizeFileName(QStringLiteral(" ..")), QStringLiteral("screenshot"));
    QCOMPARE(expandFilenamePattern(QStringLiteral("{yyyy}. "), QDateTime(QDate(2026, 1, 2), QTime(3, 4, 5))),
             QStringLiteral("2026"));
}

void TestEditor::undoRedoAddMoveDelete() {
    auto w = makeWindow();
    QUndoStack* undo = w->undoStack();

    QGraphicsItem* item = w->addItem(frameState(QRectF(10, 10, 40, 30)));
    QCOMPARE(w->annotationItems().size(), 1);
    undo->undo();
    QCOMPARE(w->annotationItems().size(), 0);
    undo->redo();
    QCOMPARE(w->annotationItems().size(), 1);

    // Move (as the view does it: state before/after).
    const ItemState before = asAnnot(item)->state();
    ItemState after = before;
    after.pos = QPointF(25, 5);
    w->push(new SetStatesCommand({{item, before, after}}, QStringLiteral("Move")));
    QCOMPARE(item->pos(), QPointF(25, 5));
    undo->undo();
    QCOMPARE(item->pos(), QPointF(0, 0));
    undo->redo();
    QCOMPARE(item->pos(), QPointF(25, 5));

    // Delete.
    item->setSelected(true);
    w->deleteSelected();
    QCOMPARE(w->annotationItems().size(), 0);
    undo->undo();
    QCOMPARE(w->annotationItems().size(), 1);
    QCOMPARE(item->pos(), QPointF(25, 5));
    undo->redo();
    QCOMPARE(w->annotationItems().size(), 0);
}

void TestEditor::cropTranslatesItemsAndBumpsGeneration() {
    auto w = makeWindow();
    QGraphicsItem* item = w->addItem(frameState(QRectF(50, 40, 20, 20)));
    const quint64 g0 = w->baseGeneration();

    QVERIFY(w->cropTo(QRect(30, 20, 100, 60)));
    QCOMPARE(w->baseImage().size(), QSize(100, 60));
    QCOMPARE(w->baseImage().pixel(0, 0), testImage().pixel(30, 20));
    QCOMPARE(sceneRectOf(item), QRectF(20, 20, 20, 20));
    QVERIFY(w->baseGeneration() > g0);

    const quint64 g1 = w->baseGeneration();
    w->undoStack()->undo();
    QCOMPARE(w->baseImage().size(), QSize(200, 120));
    QCOMPARE(sceneRectOf(item), QRectF(50, 40, 20, 20));
    QVERIFY(w->baseGeneration() > g1);

    const quint64 g2 = w->baseGeneration();
    w->undoStack()->redo();
    QCOMPARE(sceneRectOf(item), QRectF(20, 20, 20, 20));
    QVERIFY(w->baseGeneration() > g2);

    // Crop tool path: rectangle in the scene + Enter.
    w->editorScene()->setCropRect(QRectF(10, 10, 50, 30));
    QVERIFY(w->applyCropTool());
    QCOMPARE(w->baseImage().size(), QSize(50, 30));
    QCOMPARE(sceneRectOf(item), QRectF(10, 10, 20, 20));
}

void TestEditor::scaleImage() {
    auto w = makeWindow();
    QGraphicsItem* frame = w->addItem(frameState(QRectF(20, 10, 40, 30)));
    ItemState line;
    line.kind = ItemKind::Arrow;
    line.line = QLineF(10, 10, 50, 30);
    line.props.width = 5;
    QGraphicsItem* arrow = w->addItem(line);
    const quint64 g0 = w->baseGeneration();

    QVERIFY(w->scaleTo(QSize(400, 60)));  // x2 horizontally, x0.5 vertically
    QCOMPARE(w->baseImage().size(), QSize(400, 60));
    QCOMPARE(sceneRectOf(frame), QRectF(40, 5, 80, 15));
    const ItemState a = asAnnot(arrow)->state();
    QCOMPARE(a.line.translated(a.pos), QLineF(20, 5, 100, 15));
    QCOMPARE(a.props.width, 5);  // line widths kept
    QVERIFY(w->baseGeneration() > g0);

    w->undoStack()->undo();
    QCOMPARE(w->baseImage().size(), QSize(200, 120));
    QCOMPARE(sceneRectOf(frame), QRectF(20, 10, 40, 30));
}

void TestEditor::expandCanvas() {
    auto w = makeWindow();
    QGraphicsItem* frame = w->addItem(frameState(QRectF(20, 10, 40, 30)));
    const quint64 g0 = w->baseGeneration();

    QVERIFY(w->expandCanvas(QMargins(5, 7, 11, 13), Qt::green));
    QCOMPARE(w->baseImage().size(), QSize(200 + 5 + 11, 120 + 7 + 13));
    QCOMPARE(w->baseImage().pixel(0, 0), QColor(Qt::green).rgba());
    QCOMPARE(w->baseImage().pixel(5, 7), testImage().pixel(0, 0));
    QCOMPARE(sceneRectOf(frame), QRectF(25, 17, 40, 30));
    QVERIFY(w->baseGeneration() > g0);

    w->undoStack()->undo();
    QCOMPARE(w->baseImage().size(), QSize(200, 120));
    QCOMPARE(sceneRectOf(frame), QRectF(20, 10, 40, 30));
}

void TestEditor::addRedactionsIsOneUndoStep() {
    auto w = makeWindow();
    const int before = w->undoStack()->count();
    w->addRedactions({spec(QRect(0, 0, 20, 20), RedactionStyle::Pixelate, QStringLiteral("ai")),
                      spec(QRect(30, 30, 20, 20), RedactionStyle::SolidBox, QStringLiteral("rules")),
                      spec(QRect(60, 60, 20, 20), RedactionStyle::Pixelate, QStringLiteral("ai"))},
                     QStringLiteral("AI redactions"));
    QCOMPARE(w->undoStack()->count(), before + 1);
    QCOMPARE(w->undoStack()->undoText(), QStringLiteral("AI redactions"));
    QCOMPARE(w->annotationItems().size(), 3);
    w->undoStack()->undo();
    QCOMPARE(w->annotationItems().size(), 0);
    w->undoStack()->redo();
    QCOMPARE(w->annotationItems().size(), 3);
}

void TestEditor::exportExcludesEditorDecorations() {
    const QImage img = testImage();
    auto detected = makeWindow(img);
    auto manual = makeWindow(img);
    const QRect r(20, 20, 60, 40);
    detected->addRedactions({spec(r, RedactionStyle::SolidBox, QStringLiteral("ai"))}, QStringLiteral("x"));
    manual->addRedactions({spec(r, RedactionStyle::SolidBox, QStringLiteral("manual"))}, QStringLiteral("x"));
    // Selected items show handles in the editor: they must not be exported either.
    for (QGraphicsItem* item : detected->annotationItems()) item->setSelected(true);
    detected->editorScene()->setCropRect(QRectF(0, 0, 50, 50));

    QImage expected = img.copy();
    {
        QPainter p(&expected);
        p.fillRect(r, Qt::black);
    }
    const QImage a = detected->renderExport();
    const QImage b = manual->renderExport();
    QCOMPARE(a.size(), img.size());
    QCOMPARE(a, expected.convertToFormat(QImage::Format_ARGB32));
    QCOMPARE(b, expected.convertToFormat(QImage::Format_ARGB32));
}

void TestEditor::exportPixelatesFromBaseImage() {
    const QImage img = testImage();
    auto w = makeWindow(img);
    const QRect r(16, 8, 64, 48);
    // A frame below the redaction must not leak into the pixelated pixels.
    w->addItem(frameState(QRectF(10, 10, 50, 50)));
    w->addRedactions({spec(r, RedactionStyle::Pixelate, QStringLiteral("rules"))}, QStringLiteral("x"));
    for (QGraphicsItem* item : w->annotationItems()) item->setSelected(true);

    QImage region = img.copy(r);
    aa::pixelateRect(region, region.rect(), 8);
    const QImage out = w->renderExport();
    QCOMPARE(out.copy(r), region.convertToFormat(QImage::Format_ARGB32));
    // Outside the frame and the redaction, the base image is unchanged.
    QCOMPARE(out.pixel(150, 100), img.pixel(150, 100));
}

void TestEditor::zOrder() {
    auto w = makeWindow();
    QGraphicsItem* a = w->addItem(frameState(QRectF(0, 0, 10, 10)));
    QGraphicsItem* b = w->addItem(frameState(QRectF(5, 5, 10, 10)));
    QGraphicsItem* c = w->addItem(frameState(QRectF(8, 8, 10, 10)));
    QCOMPARE(w->annotationItems(), (QList<QGraphicsItem*>{a, b, c}));
    a->setSelected(true);
    w->bringForward();
    QCOMPARE(w->annotationItems(), (QList<QGraphicsItem*>{b, a, c}));
    w->undoStack()->undo();
    QCOMPARE(w->annotationItems(), (QList<QGraphicsItem*>{a, b, c}));
    a->setSelected(false);
    c->setSelected(true);
    w->sendBackward();
    QCOMPARE(w->annotationItems(), (QList<QGraphicsItem*>{a, c, b}));
}

void TestEditor::copyPasteItems() {
    auto w = makeWindow();
    QGraphicsItem* a = w->addItem(frameState(QRectF(10, 10, 20, 20)));
    a->setSelected(true);
    w->copyItems();
    w->pasteItems();
    QCOMPARE(w->annotationItems().size(), 2);
    QCOMPARE(sceneRectOf(w->annotationItems().last()), QRectF(20, 20, 20, 20));
    w->undoStack()->undo();
    QCOMPARE(w->annotationItems().size(), 1);
}

void TestEditor::filenamePattern() {
    const QDateTime t(QDate(2026, 3, 4), QTime(5, 6, 7));
    QCOMPARE(expandFilenamePattern(QStringLiteral("{yyyy}-{MM}-{dd}_{HH}-{mm}-{ss}"), t),
             QStringLiteral("2026-03-04_05-06-07"));
    QCOMPARE(expandFilenamePattern(QStringLiteral("shot {HH}:{mm}"), t), QStringLiteral("shot 05_06"));
    QCOMPARE(expandFilenamePattern(QStringLiteral("x{yyyy}{yyyy}"), t), QStringLiteral("x20262026"));
}

void TestEditor::uniquePath() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString p0 = uniqueFilePath(dir.path(), QStringLiteral("a"), QStringLiteral("png"));
    QCOMPARE(QFileInfo(p0).fileName(), QStringLiteral("a.png"));
    QVERIFY(writeImage(testImage(), p0, 90));
    const QString p1 = uniqueFilePath(dir.path(), QStringLiteral("a"), QStringLiteral("png"));
    QCOMPARE(QFileInfo(p1).fileName(), QStringLiteral("a_1.png"));
    QVERIFY(QFile(p1).open(QIODevice::WriteOnly));
    QCOMPARE(QFileInfo(uniqueFilePath(dir.path(), QStringLiteral("a"), QStringLiteral("png"))).fileName(),
             QStringLiteral("a_2.png"));
    QCOMPARE(QImage(p0).convertToFormat(QImage::Format_ARGB32), testImage());
}

void TestEditor::clipboardMimeData() {
    std::unique_ptr<QMimeData> data(makeImageMimeData(testImage()));
    QVERIFY(data->hasImage());
    QVERIFY(data->hasFormat(QStringLiteral("PNG")));
    QImage fromPng;
    QVERIFY(fromPng.loadFromData(data->data(QStringLiteral("PNG")), "PNG"));
    QCOMPARE(fromPng.convertToFormat(QImage::Format_ARGB32), testImage());
}

void TestEditor::maskedTooltipText() {
    QCOMPARE(maskedText(QStringLiteral("secret")), QStringLiteral("se****"));
    QCOMPARE(maskedText(QStringLiteral("ab")), QStringLiteral("**"));
    auto w = makeWindow();
    w->addRedactions({spec(QRect(0, 0, 10, 10), RedactionStyle::SolidBox, QStringLiteral("ai"))}, QStringLiteral("x"));
    const QString tip = w->annotationItems().first()->toolTip();
    QVERIFY(tip.contains(QStringLiteral("email")));
    QVERIFY(tip.contains(QStringLiteral("jo**************")));
    QVERIFY(!tip.contains(QStringLiteral("john")));
}

void TestEditor::openCountAndClosing() {
    int starts = 0, closings = 0;
    AnalysisHandler h;
    h.start = [&](IEditorDocument*) { ++starts; };
    h.cancel = [](IEditorDocument*) {};
    h.closing = [&](IEditorDocument*) { ++closings; };
    setAnalysisHandler(h);
    const int before = openEditorCount();
    {
        auto w = makeWindow();
        QCOMPARE(openEditorCount(), before + 1);
        w->setAnalysisProgress(true, -1, QStringLiteral("OCR"));
        w->setAnalysisProgress(false, 100, QString());
    }
    QCOMPARE(openEditorCount(), before);
    QCOMPARE(closings, 1);
    QCOMPARE(starts, 0);
    setAnalysisHandler({});
}

void TestEditor::resizeHandleCursors() {
    auto w = makeWindow();
    EditorView* v = w->view();
    v->actualSize();
    const auto shapeAt = [v](const QPointF& p) {
        hoverTo(v, p);
        return v->viewport()->cursor().shape();
    };

    // Rectangle (40,30)-(120,90): it stays selected after drawing.
    w->setTool(Tool::Rectangle);
    pressAt(v, QPointF(40, 30));
    dragTo(v, QPointF(120, 90));
    releaseAt(v, QPointF(120, 90));
    w->setTool(Tool::Select);
    QCOMPARE(shapeAt(QPointF(40, 30)), Qt::SizeFDiagCursor);
    QCOMPARE(shapeAt(QPointF(120, 90)), Qt::SizeFDiagCursor);
    QCOMPARE(shapeAt(QPointF(120, 30)), Qt::SizeBDiagCursor);
    QCOMPARE(shapeAt(QPointF(40, 90)), Qt::SizeBDiagCursor);
    QCOMPARE(shapeAt(QPointF(80, 30)), Qt::SizeVerCursor);
    QCOMPARE(shapeAt(QPointF(80, 90)), Qt::SizeVerCursor);
    QCOMPARE(shapeAt(QPointF(40, 60)), Qt::SizeHorCursor);
    QCOMPARE(shapeAt(QPointF(120, 60)), Qt::SizeHorCursor);
    QCOMPARE(shapeAt(QPointF(80, 60)), Qt::ArrowCursor);  // inside, no handle

    // The cursor is kept during the drag and follows a mirrored corner: the top-right handle
    // dragged below-left of the box becomes its bottom-left corner.
    pressAt(v, QPointF(120, 30));
    QCOMPARE(v->viewport()->cursor().shape(), Qt::SizeBDiagCursor);
    dragTo(v, QPointF(20, 110));
    QCOMPARE(v->viewport()->cursor().shape(), Qt::SizeBDiagCursor);
    dragTo(v, QPointF(20, 10));  // now the top-left corner
    QCOMPARE(v->viewport()->cursor().shape(), Qt::SizeFDiagCursor);
    releaseAt(v, QPointF(20, 10));
    QCOMPARE(v->viewport()->cursor().shape(), Qt::SizeFDiagCursor);  // still on the handle

    // Line end points: the closest direction.
    w->setTool(Tool::Line);
    pressAt(v, QPointF(30, 100));
    dragTo(v, QPointF(150, 100));
    releaseAt(v, QPointF(150, 100));
    w->setTool(Tool::Select);
    QCOMPARE(shapeAt(QPointF(150, 100)), Qt::SizeHorCursor);
    QCOMPARE(shapeAt(QPointF(30, 100)), Qt::SizeHorCursor);

    // Other tools keep their cursor over a handle.
    w->setTool(Tool::Rectangle);
    QCOMPARE(shapeAt(QPointF(150, 100)), Qt::CrossCursor);
}

QTEST_MAIN(TestEditor)
#include "test_editor.moc"
