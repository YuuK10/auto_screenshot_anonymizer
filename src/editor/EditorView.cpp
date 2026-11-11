#include "EditorView.h"

#include "EditorCommands.h"
#include "EditorItems.h"
#include "EditorScene.h"
#include "EditorWindow.h"
#include "Theme.h"

#include <QCursor>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QPainter>
#include <QMouseEvent>
#include <QScrollBar>
#include <QWheelEvent>
#include <QtMath>

#include <cmath>

namespace aa::editor {

namespace {

constexpr qreal kMinZoom = 0.05;
constexpr qreal kMaxZoom = 32.0;
constexpr qreal kHandlePixels = 9.0;

ItemKind kindFor(Tool tool) {
    switch (tool) {
    case Tool::Frame: return ItemKind::Frame;
    case Tool::Rectangle: return ItemKind::Rectangle;
    case Tool::Ellipse: return ItemKind::Ellipse;
    case Tool::Line: return ItemKind::Line;
    case Tool::Arrow: return ItemKind::Arrow;
    case Tool::Pen: return ItemKind::Pen;
    case Tool::Text: return ItemKind::Text;
    default: return ItemKind::Redaction;
    }
}

bool isShapeTool(Tool t) {
    return t == Tool::Frame || t == Tool::Rectangle || t == Tool::Ellipse || t == Tool::Line ||
           t == Tool::Arrow || t == Tool::Pen || t == Tool::Redaction;
}

// Arrow-key step in image pixels (Shift: 10).
constexpr int kNudgeStep = 1;
constexpr int kNudgeShiftStep = 10;
// Margin kept between a nudged cursor and the viewport edge when the view scrolls to it.
constexpr int kNudgeScrollMargin = 24;

// Magnifier loupe, same look as the capture overlay's: 15 x 15 image pixels magnified 8x.
constexpr int kLoupeSize = 120;  // viewport pixels
constexpr int kLoupeZoom = 8;
constexpr int kLoupeSource = kLoupeSize / kLoupeZoom;  // image pixels, centred on the cursor
constexpr int kLoupeOffset = 20;

}  // namespace

EditorView::EditorView(EditorScene* scene, EditorWindow* window)
    : QGraphicsView(scene), window_(window) {
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    setRenderHint(QPainter::Antialiasing);
    setBackgroundBrush(QColor(0x60, 0x60, 0x60));
    setAcceptDrops(false);  // drops are handled by the window
    setMouseTracking(true);
    setTool(Tool::Select);
    // Crop, scale, expand and their undo/redo change the scene rect: the nudge point is stale.
    connect(scene, &QGraphicsScene::sceneRectChanged, this, [this] {
        nudgeActive_ = false;
        pointerChanged();
    });
}

EditorScene* EditorView::editorScene() const { return static_cast<EditorScene*>(scene()); }

bool EditorView::textEditing() const {
    auto* t = dynamic_cast<TextItem*>(scene()->focusItem());
    return t && t->isEditing();
}

void EditorView::setTool(Tool tool) {
    if (tool_ == Tool::Crop && tool != Tool::Crop) editorScene()->clearCropRect();
    tool_ = tool;
    nudgeActive_ = false;
    setDragMode(tool == Tool::Select ? QGraphicsView::RubberBandDrag : QGraphicsView::NoDrag);
    updateCursor();
    pointerChanged();
}

bool EditorView::drawingActive() const {
    return isShapeTool(tool_) || tool_ == Tool::Crop || mode_ == Mode::Resize;
}

bool EditorView::arrowKeysMoveCursor() const {
    return window_->settings().arrowKeysMoveCursor && drawingActive() && !textEditing() &&
           !spaceDown_ && mode_ != Mode::Pan;
}

bool EditorView::nudging() const {
    // A base image change (crop, scale, expand, their undo/redo) invalidates the nudge point.
    return nudgeActive_ && nudgeGeneration_ == editorScene()->baseGeneration();
}

QPointF EditorView::cursorScenePos() const {
    return nudging() ? nudgeScene_ : mapToScene(lastViewPos_);
}

bool EditorView::atNudgePoint(const QMouseEvent* event) const {
    if (!nudging()) return false;
    // Only the global point QCursor::setPos produced, give or take the rounding of that same
    // point to a physical pixel and back (at most half a physical pixel). A real move of one
    // pixel is farther and ends the nudge.
    const qreal tolerance = 0.5 / std::max<qreal>(1.0, viewport()->devicePixelRatioF()) + 1e-6;
    const QPointF d = event->globalPosition() - nudgeGlobal_;
    return std::abs(d.x()) <= tolerance && std::abs(d.y()) <= tolerance;
}

QPointF EditorView::eventScenePos(const QMouseEvent* event) {
    // While the OS cursor sits where the last nudge put it, the nudged scene point is the truth:
    // it can be finer than a screen pixel.
    if (atNudgePoint(event)) return nudgeScene_;
    nudgeActive_ = false;
    return mapToScene(event->position().toPoint());
}

void EditorView::takeDrawingFocus() {
    // Arrow keys must reach the view right after e.g. a properties-bar spin box was used.
    if ((isShapeTool(tool_) || tool_ == Tool::Crop) && !textEditing() && !hasFocus()) {
        setFocus(Qt::MouseFocusReason);
    }
}

bool EditorView::loupeWanted() const {
    // hasCursor_ first: this also runs from the constructor, before the window is complete.
    return hasCursor_ && window_->settings().editorMagnifier && drawingActive() && !textEditing() &&
           !spaceDown_ && mode_ != Mode::Pan;
}

void EditorView::pointerChanged() {
    // Hovering a resize handle shows a resize cursor; runs after QGraphicsView's own handling.
    updateCursor();
    // Loupe text and area are computed once per change and cached for painting.
    QString text;
    QRect box;
    if (loupeWanted()) {
        const QPoint px = cursorPixel();
        text = QStringLiteral("%1, %2").arg(px.x()).arg(px.y());
        QSizeF size(-1, -1);
        if (mode_ == Mode::Crop) {
            size = editorScene()->cropRect().size();
        } else if (mode_ == Mode::Create && creating_) {
            size = creatingKind_ == ItemKind::Pen
                       ? penBounds_.size()
                       : QSizeF(std::abs(createEnd_.x() - start_.x()), std::abs(createEnd_.y() - start_.y()));
        }
        if (size.width() >= 0) {
            text += QStringLiteral("\n%1 × %2").arg(qRound(size.width())).arg(qRound(size.height()));
        }
        const int lines = size.width() >= 0 ? 2 : 1;
        const QSize total(kLoupeSize, kLoupeSize + lines * QFontMetrics(font()).height() + 6);
        // Bottom-right of the cursor, flipped to stay inside the viewport.
        const QPointF c = viewportTransform().map(cursorScenePos());
        QPointF topLeft = c + QPointF(kLoupeOffset, kLoupeOffset);
        if (topLeft.x() + total.width() > viewport()->width()) topLeft.setX(c.x() - kLoupeOffset - total.width());
        if (topLeft.y() + total.height() > viewport()->height()) topLeft.setY(c.y() - kLoupeOffset - total.height());
        box = QRect(topLeft.toPoint(), total);
    }
    // Repaint only the old and the new loupe areas (the frame pen reaches 1 px outside).
    if (!loupeRect_.isEmpty() && loupeRect_ != box) viewport()->update(loupeRect_.adjusted(-2, -2, 2, 2));
    if (!box.isEmpty()) viewport()->update(box.adjusted(-2, -2, 2, 2));
    loupeRect_ = box;
    loupeText_ = text;
}

QPoint EditorView::cursorPixel() const {
    const QPointF p = cursorScenePos();
    return QPoint(int(std::floor(p.x())), int(std::floor(p.y())));
}

void EditorView::resizeEvent(QResizeEvent* event) {
    QGraphicsView::resizeEvent(event);
    pointerChanged();  // the loupe flips at the viewport edges
}

void EditorView::drawForeground(QPainter* painter, const QRectF& rect) {
    QGraphicsView::drawForeground(painter, rect);
    if (loupeRect_.isEmpty()) return;
    // Only when the exposed area reaches the loupe (other repaints skip the scene render).
    const QRect exposed = viewportTransform().mapRect(rect).toAlignedRect();
    if (!exposed.intersects(loupeRect_.adjusted(-2, -2, 2, 2))) return;
    // Viewport coordinates: the loupe is a view decoration, never part of the scene (export).
    painter->save();
    painter->resetTransform();
    drawLoupe(*painter, loupeRect_);
    painter->restore();
}

void EditorView::drawLoupe(QPainter& p, const QRect& box) const {
    const QRectF loupe(box.topLeft(), QSizeF(kLoupeSize, kLoupeSize));

    // Image pixels around the cursor's pixel (base image and annotations, without selection
    // handles or crop shade, which would cover the pixel under the cursor), at 1:1; the canvas
    // color outside the image.
    const QPoint px = cursorPixel();
    QImage source(kLoupeSource, kLoupeSource, QImage::Format_ARGB32_Premultiplied);
    source.fill(backgroundBrush().color());
    {
        QPainter sp(&source);
        sp.setRenderHint(QPainter::Antialiasing);
        sp.setRenderHint(QPainter::TextAntialiasing);
        const QRectF from(px.x() - kLoupeSource / 2, px.y() - kLoupeSource / 2, kLoupeSource, kLoupeSource);
        editorScene()->renderClean(&sp, QRectF(source.rect()), from);
    }
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    p.setRenderHint(QPainter::Antialiasing, false);
    p.drawImage(loupe, source);

    const QColor accent = ui::tokens().accent;
    const qreal cell = qreal(kLoupeSize) / kLoupeSource;
    const QRectF centre(loupe.left() + (kLoupeSource / 2) * cell, loupe.top() + (kLoupeSource / 2) * cell, cell, cell);
    p.setPen(QPen(QColor(255, 255, 255, 120), 1));
    p.drawLine(QPointF(loupe.left(), centre.center().y()), QPointF(centre.left(), centre.center().y()));
    p.drawLine(QPointF(centre.right(), centre.center().y()), QPointF(loupe.right(), centre.center().y()));
    p.drawLine(QPointF(centre.center().x(), loupe.top()), QPointF(centre.center().x(), centre.top()));
    p.drawLine(QPointF(centre.center().x(), centre.bottom()), QPointF(centre.center().x(), loupe.bottom()));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(accent, 1));
    p.drawRect(centre);
    p.setPen(QPen(accent, 2));
    p.drawRect(loupe);

    const QRectF textBox(loupe.left(), loupe.bottom() + 2, kLoupeSize, box.height() - kLoupeSize - 2);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 190));
    p.drawRect(textBox);
    p.setPen(Qt::white);
    p.setFont(font());
    p.drawText(textBox, Qt::AlignCenter, loupeText_);
}

void EditorView::nudgeCursor(int dx, int dy) {
    QPointF p = cursorScenePos();
    p = QPointF(std::round(p.x()), std::round(p.y())) + QPointF(dx, dy);
    const QSizeF img = editorScene()->baseImage().size();
    p.setX(std::clamp(p.x(), 0.0, img.width()));
    p.setY(std::clamp(p.y(), 0.0, img.height()));

    // Scroll first: scrolling ends any previous nudge (see scrollContentsBy).
    ensureVisible(QRectF(p, QSizeF(0, 0)), kNudgeScrollMargin, kNudgeScrollMargin);
    nudgeScene_ = p;
    nudgeViewPos_ = mapFromScene(p);
    nudgeGlobal_ = viewport()->mapToGlobal(QPointF(nudgeViewPos_));
    nudgeGeneration_ = editorScene()->baseGeneration();
    nudgeActive_ = true;
    lastViewPos_ = nudgeViewPos_;
    hasCursor_ = true;
    dragTo(p);
    // A following press or release then happens at the nudged point. Skipped while the view is
    // not on screen (tests).
    if (viewport()->isVisible()) {
        QCursor::setPos(viewport()->screen(), viewport()->mapToGlobal(nudgeViewPos_));
    }
    pointerChanged();
}

bool EditorView::nudgeActive() const { return nudging(); }

void EditorView::scrollContentsBy(int dx, int dy) {
    QGraphicsView::scrollContentsBy(dx, dy);
    // The scene point under the OS cursor changed: the nudge point no longer applies.
    nudgeActive_ = false;
    pointerChanged();
}

bool EditorView::viewportEvent(QEvent* event) {
    if (event->type() == QEvent::Leave) {
        hasCursor_ = false;
        nudgeActive_ = false;
        pointerChanged();
    } else if (event->type() == QEvent::Enter) {
        takeDrawingFocus();
    }
    return QGraphicsView::viewportEvent(event);
}

bool EditorView::handleAt(const QPointF& p, QGraphicsItem** item, int* index) const {
    const qreal hs = editorScene()->handleSize();
    for (QGraphicsItem* it : window_->selectedAnnotations()) {
        const QVector<QPointF> hl = asAnnot(it)->handles();
        for (int i = 0; i < hl.size(); ++i) {
            const QPointF sp = it->mapToScene(hl[i]);
            if (std::abs(sp.x() - p.x()) <= hs && std::abs(sp.y() - p.y()) <= hs) {
                *item = it;
                *index = i;
                return true;
            }
        }
    }
    return false;
}

Qt::CursorShape EditorView::handleCursor(QGraphicsItem* item, int index) const {
    const QVector<QPointF> hl = asAnnot(item)->handles();
    if (index < 0 || index >= hl.size()) return Qt::ArrowCursor;
    QPolygonF scenePts;
    for (const QPointF& h : hl) scenePts << item->mapToScene(h);
    // Direction from the centre of the handles to this handle, in scene coordinates (y down).
    const QPointF d = scenePts[index] - scenePts.boundingRect().center();
    constexpr qreal kEps = 1e-6;
    if (hl.size() == 8) {
        // Box handles (see rectHandles): even = corners, odd = edge middles. The rect can be
        // mirrored, so a corner's diagonal comes from where it is, not from its index.
        if (index % 2 == 1) return (index == 1 || index == 5) ? Qt::SizeVerCursor : Qt::SizeHorCursor;
        if (std::abs(d.x()) > kEps && std::abs(d.y()) > kEps) {
            return (d.x() > 0) == (d.y() > 0) ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor;
        }
        return (index == 0 || index == 4) ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor;
    }
    // Line / arrow end points: the resize cursor closest to the line direction.
    if (std::abs(d.x()) <= kEps && std::abs(d.y()) <= kEps) return Qt::SizeAllCursor;
    qreal deg = qRadiansToDegrees(std::atan2(d.y(), d.x()));  // (-180, 180]
    if (deg < 0) deg += 180;                                  // [0, 180)
    if (deg < 22.5 || deg >= 157.5) return Qt::SizeHorCursor;
    if (deg < 67.5) return Qt::SizeFDiagCursor;  // down-right / up-left
    if (deg < 112.5) return Qt::SizeVerCursor;
    return Qt::SizeBDiagCursor;                  // down-left / up-right
}

void EditorView::updateCursor() {
    QGraphicsItem* hoverItem = nullptr;
    int hoverIndex = -1;
    if (spaceDown_ || mode_ == Mode::Pan) {
        viewport()->setCursor(mode_ == Mode::Pan ? Qt::ClosedHandCursor : Qt::OpenHandCursor);
    } else if (mode_ == Mode::Resize && resizeItem_ && resizeItem_->scene() == scene()) {
        viewport()->setCursor(handleCursor(resizeItem_, resizeIndex_));
    } else if (tool_ == Tool::Select && mode_ == Mode::None && hasCursor_ &&
               handleAt(cursorScenePos(), &hoverItem, &hoverIndex)) {
        // hasCursor_ first: this also runs from the constructor, before the window is complete.
        viewport()->setCursor(handleCursor(hoverItem, hoverIndex));
    } else if (tool_ == Tool::Select) {
        viewport()->unsetCursor();
    } else if (tool_ == Tool::Text) {
        viewport()->setCursor(Qt::IBeamCursor);
    } else {
        viewport()->setCursor(Qt::CrossCursor);
    }
}

qreal EditorView::zoom() const { return transform().m11(); }

void EditorView::zoomBy(qreal factor) {
    const qreal target = std::clamp(zoom() * factor, kMinZoom, kMaxZoom);
    const qreal f = target / zoom();
    scale(f, f);
    zoomChanged();
}

void EditorView::fitToWindow() {
    fitInView(sceneRect(), Qt::KeepAspectRatio);
    zoomChanged();
}

void EditorView::actualSize() {
    resetTransform();
    zoomChanged();
}

void EditorView::zoomChanged() {
    editorScene()->setHandleSize(kHandlePixels / zoom());
    window_->zoomChanged();
    nudgeActive_ = false;
    pointerChanged();
}

void EditorView::mousePressEvent(QMouseEvent* event) {
    const QPointF p = eventScenePos(event);
    hasCursor_ = true;
    if (!nudging()) lastViewPos_ = event->position().toPoint();
    struct Notify {
        EditorView* v;
        ~Notify() { v->pointerChanged(); }
    } notify{this};
    if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && spaceDown_)) {
        mode_ = Mode::Pan;
        panLast_ = event->position().toPoint();
        updateCursor();
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        QGraphicsView::mousePressEvent(event);
        return;
    }

    if (tool_ == Tool::Select) {
        // Resize handles of selected items first.
        QGraphicsItem* handleItem = nullptr;
        int index = -1;
        if (handleAt(p, &handleItem, &index)) {
            mode_ = Mode::Resize;
            resizeItem_ = handleItem;
            resizeIndex_ = index;
            resizeBefore_ = asAnnot(handleItem)->state();
            updateCursor();
            event->accept();
            return;
        }
        QGraphicsView::mousePressEvent(event);
        mode_ = Mode::Move;
        moveBefore_.clear();
        for (QGraphicsItem* item : window_->selectedAnnotations()) {
            moveBefore_.append({item, asAnnot(item)->state()});
        }
        return;
    }

    if (tool_ == Tool::Text) {
        // Clicking an existing text edits it; elsewhere creates a new one.
        for (QGraphicsItem* item : scene()->items(p)) {
            if (auto* t = dynamic_cast<TextItem*>(item)) {
                scene()->clearSelection();
                t->setSelected(true);
                if (!t->isEditing()) t->startEditing();
                QGraphicsView::mousePressEvent(event);
                return;
            }
        }
        if (textEditing()) {
            // First click outside only ends the current editing.
            scene()->clearFocus();
            event->accept();
            return;
        }
        ItemState st;
        st.kind = ItemKind::Text;
        st.props = window_->toolProps(Tool::Text);
        st.pos = p;
        st.z = window_->annotationItems().isEmpty()
                   ? 0
                   : window_->annotationItems().last()->zValue() + 1;
        auto* t = new TextItem(st);
        t->isNew = true;
        t->onEditingFinished = [w = window_](TextItem* item, const ItemState& before) {
            w->textEditingFinished(item, before);
        };
        scene()->addItem(t);
        scene()->clearSelection();
        t->setSelected(true);
        t->startEditing();
        event->accept();
        return;
    }

    if (tool_ == Tool::Crop) {
        mode_ = Mode::Crop;
        start_ = p;
        editorScene()->setCropRect(QRectF(p, p));
        event->accept();
        return;
    }

    if (isShapeTool(tool_)) {
        ItemState st;
        st.kind = kindFor(tool_);
        st.props = window_->toolProps(tool_);
        const QList<QGraphicsItem*> items = window_->annotationItems();
        st.z = items.isEmpty() ? 0 : items.last()->zValue() + 1;
        if (st.kind == ItemKind::Line || st.kind == ItemKind::Arrow) st.line = QLineF(p, p);
        else if (st.kind == ItemKind::Pen) st.points << p;
        else st.rect = QRectF(p, p);
        if (st.kind == ItemKind::Redaction) st.source = QStringLiteral("manual");
        creating_ = new ShapeItem(st);
        scene()->clearSelection();
        scene()->addItem(creating_);
        creatingKind_ = st.kind;
        start_ = p;
        createEnd_ = p;
        penLast_ = p;
        penBounds_ = QRectF(p, QSizeF(0, 0));
        mode_ = Mode::Create;
        event->accept();
        return;
    }
    QGraphicsView::mousePressEvent(event);
}

void EditorView::mouseMoveEvent(QMouseEvent* event) {
    if (atNudgePoint(event)) {
        // The move QCursor::setPos produced after a nudge: already applied.
        event->accept();
        return;
    }
    nudgeActive_ = false;
    const QPointF p = mapToScene(event->position().toPoint());
    if (!hasCursor_) takeDrawingFocus();  // e.g. no Enter event after a drag outside
    hasCursor_ = true;
    lastViewPos_ = event->position().toPoint();
    if (mode_ == Mode::Pan) {
        const QPoint pos = event->position().toPoint();
        const QPoint d = pos - panLast_;
        panLast_ = pos;
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - d.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - d.y());
        event->accept();
    } else if (dragTo(p)) {
        event->accept();
    } else {
        QGraphicsView::mouseMoveEvent(event);
    }
    pointerChanged();
}

bool EditorView::dragTo(const QPointF& p) {
    switch (mode_) {
    case Mode::Resize:
        if (!resizeItem_ || resizeItem_->scene() != scene()) {
            // The item left the scene mid-drag (e.g. Ctrl+Z): abandon the resize.
            mode_ = Mode::None;
            resizeItem_ = nullptr;
            nudgeActive_ = false;
        } else {
            asAnnot(resizeItem_)->moveHandle(resizeIndex_, resizeItem_->mapFromScene(p));
        }
        return true;
    case Mode::Crop:
        editorScene()->setCropRect(QRectF(start_, p));
        return true;
    case Mode::Create: {
        if (!creating_ || creating_->scene() != scene()) {
            // The item left the scene mid-drag: abandon the creation.
            mode_ = Mode::None;
            creating_ = nullptr;
            nudgeActive_ = false;
            return true;
        }
        if (creatingKind_ == ItemKind::Line || creatingKind_ == ItemKind::Arrow) {
            creating_->setLine(QLineF(start_, p));
        } else if (creatingKind_ == ItemKind::Pen) {
            if (QLineF(penLast_, p).length() >= 1.0) {
                creating_->addPoint(p);
                penLast_ = p;
                penBounds_ = QRectF(QPointF(std::min(penBounds_.left(), p.x()), std::min(penBounds_.top(), p.y())),
                                    QPointF(std::max(penBounds_.right(), p.x()), std::max(penBounds_.bottom(), p.y())));
            }
        } else {
            creating_->setRect(QRectF(start_, p));
        }
        createEnd_ = p;
        return true;
    }
    default:
        return false;
    }
}

void EditorView::mouseReleaseEvent(QMouseEvent* event) {
    const Mode mode = mode_;
    mode_ = Mode::None;
    eventScenePos(event);  // ends the nudge if the release comes elsewhere
    if (!nudging()) lastViewPos_ = event->position().toPoint();
    struct Notify {
        EditorView* v;
        ~Notify() { v->pointerChanged(); }
    } notify{this};
    switch (mode) {
    case Mode::Pan:
        updateCursor();
        event->accept();
        return;
    case Mode::Resize: {
        if (resizeItem_ && resizeItem_->scene() == scene()) {
            const ItemState after = asAnnot(resizeItem_)->state();
            if (!(after == resizeBefore_)) {
                window_->push(new SetStatesCommand({{resizeItem_, resizeBefore_, after}},
                                                   QStringLiteral("Resize")));
            }
        }
        resizeItem_ = nullptr;
        event->accept();
        return;
    }
    case Mode::Move: {
        QGraphicsView::mouseReleaseEvent(event);
        QVector<StateChange> changes;
        for (const auto& [item, before] : moveBefore_) {
            if (item->scene() != scene()) continue;
            const ItemState after = asAnnot(item)->state();
            if (!(after == before)) changes.append({item, before, after});
        }
        moveBefore_.clear();
        if (!changes.isEmpty()) window_->push(new SetStatesCommand(changes, QStringLiteral("Move")));
        return;
    }
    case Mode::Crop:
        if (editorScene()->cropRect().width() < 2 || editorScene()->cropRect().height() < 2) {
            editorScene()->clearCropRect();
        } else {
            window_->showStatus(QStringLiteral("Press Enter to crop, Esc to cancel."));
        }
        event->accept();
        return;
    case Mode::Create: {
        ShapeItem* item = creating_;
        creating_ = nullptr;
        if (!item || item->scene() != scene()) {
            // The item left the scene mid-drag: nothing to add.
            event->accept();
            return;
        }
        ItemState st = item->state();
        bool valid;
        if (st.kind == ItemKind::Line || st.kind == ItemKind::Arrow) valid = st.line.length() >= 2;
        else if (st.kind == ItemKind::Pen) valid = st.points.size() >= 2;
        else {
            st.rect = st.rect.normalized();
            valid = st.rect.width() >= 2 && st.rect.height() >= 2;
        }
        if (!valid) {
            scene()->removeItem(item);
            delete item;
        } else {
            item->setState(st);
            window_->push(new AddItemsCommand(editorScene(), {item}, QStringLiteral("Draw")));
            item->setSelected(true);
        }
        event->accept();
        return;
    }
    default:
        QGraphicsView::mouseReleaseEvent(event);
    }
}

void EditorView::wheelEvent(QWheelEvent* event) {
    if (event->modifiers() & Qt::ControlModifier) {
        zoomBy(std::pow(1.0015, event->angleDelta().y()));
        event->accept();
        return;
    }
    QGraphicsView::wheelEvent(event);
}

void EditorView::keyPressEvent(QKeyEvent* event) {
    if (!textEditing()) {
        const int key = event->key();
        // Plain or Shift arrows only (keypad arrows too); Ctrl/Alt/Meta+arrow keep their behaviour.
        const Qt::KeyboardModifiers others = event->modifiers() & ~(Qt::ShiftModifier | Qt::KeypadModifier);
        if ((key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up || key == Qt::Key_Down) &&
            others == Qt::NoModifier && arrowKeysMoveCursor() && (hasCursor_ || mode_ != Mode::None)) {
            const int step = (event->modifiers() & Qt::ShiftModifier) ? kNudgeShiftStep : kNudgeStep;
            const int dx = key == Qt::Key_Left ? -step : key == Qt::Key_Right ? step : 0;
            const int dy = key == Qt::Key_Up ? -step : key == Qt::Key_Down ? step : 0;
            nudgeCursor(dx, dy);
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Space) {
            if (!event->isAutoRepeat()) {
                spaceDown_ = true;
                updateCursor();
                pointerChanged();
            }
            event->accept();
            return;
        }
        if (tool_ == Tool::Crop && editorScene()->hasCropRect()) {
            if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
                window_->applyCropTool();
                event->accept();
                return;
            }
            if (event->key() == Qt::Key_Escape) {
                editorScene()->clearCropRect();
                event->accept();
                return;
            }
        }
    }
    QGraphicsView::keyPressEvent(event);
}

void EditorView::keyReleaseEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat() && spaceDown_) {
        spaceDown_ = false;
        updateCursor();
        pointerChanged();
        event->accept();
        return;
    }
    QGraphicsView::keyReleaseEvent(event);
}

}  // namespace aa::editor
