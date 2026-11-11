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
#include <QPolygonF>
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
}

EditorScene* EditorView::editorScene() const { return static_cast<EditorScene*>(scene()); }

bool EditorView::textEditing() const {
    auto* t = dynamic_cast<TextItem*>(scene()->focusItem());
    return t && t->isEditing();
}

void EditorView::setTool(Tool tool) {
    if (tool_ == Tool::Crop && tool != Tool::Crop) editorScene()->clearCropRect();
    tool_ = tool;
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

QPointF EditorView::cursorScenePos() const {
    return nudgeActive_ ? nudgeScene_ : mapToScene(lastViewPos_);
}

QPointF EditorView::eventScenePos(const QMouseEvent* event) {
    // The OS cursor sits where the last nudge put it (within rounding of the logical/physical
    // pixel conversion): the nudged scene point is the truth, it can be finer than a screen pixel.
    if (nudgeActive_ && (event->position() - QPointF(nudgeViewPos_)).manhattanLength() <= 1.0) {
        return nudgeScene_;
    }
    nudgeActive_ = false;
    return mapToScene(event->position().toPoint());
}

void EditorView::pointerChanged() {
    // Repaint only the old and the new loupe areas (the frame pen reaches 1 px outside).
    const QRect now = loupeRect();
    if (!loupeShown_.isEmpty() && loupeShown_ != now) viewport()->update(loupeShown_.adjusted(-2, -2, 2, 2));
    if (!now.isEmpty()) viewport()->update(now.adjusted(-2, -2, 2, 2));
    loupeShown_ = now;
}

bool EditorView::loupeVisible() const {
    // hasCursor_ first: this also runs from the constructor, before the window is complete.
    return hasCursor_ && window_->settings().editorMagnifier && drawingActive() && !textEditing() &&
           !spaceDown_ && mode_ != Mode::Pan;
}

QPoint EditorView::cursorPixel() const {
    const QPointF p = cursorScenePos();
    return QPoint(int(std::floor(p.x())), int(std::floor(p.y())));
}

QString EditorView::loupeText() const {
    if (!loupeVisible()) return {};
    const QPoint px = cursorPixel();
    QString text = QStringLiteral("%1, %2").arg(px.x()).arg(px.y());
    QSizeF size;
    if (mode_ == Mode::Crop) {
        size = editorScene()->cropRect().size();
    } else if (mode_ == Mode::Create && creating_) {
        const ItemState st = creating_->state();
        if (st.kind == ItemKind::Line || st.kind == ItemKind::Arrow) {
            size = QSizeF(std::abs(st.line.dx()), std::abs(st.line.dy()));
        } else if (st.kind == ItemKind::Pen) {
            size = QPolygonF(st.points).boundingRect().size();
        } else {
            size = st.rect.normalized().size();
        }
    } else {
        return text;
    }
    return text + QStringLiteral("\n%1 × %2").arg(qRound(size.width())).arg(qRound(size.height()));
}

QRect EditorView::loupeRect() const {
    if (!loupeVisible()) return {};
    const int lines = loupeText().count(QLatin1Char('\n')) + 1;
    const QSize total(kLoupeSize, kLoupeSize + lines * QFontMetrics(font()).height() + 6);
    // Bottom-right of the cursor, flipped to stay inside the viewport.
    const QPointF c = viewportTransform().map(cursorScenePos());
    QPointF topLeft = c + QPointF(kLoupeOffset, kLoupeOffset);
    if (topLeft.x() + total.width() > viewport()->width()) topLeft.setX(c.x() - kLoupeOffset - total.width());
    if (topLeft.y() + total.height() > viewport()->height()) topLeft.setY(c.y() - kLoupeOffset - total.height());
    return QRect(topLeft.toPoint(), total);
}

void EditorView::drawForeground(QPainter* painter, const QRectF& rect) {
    QGraphicsView::drawForeground(painter, rect);
    const QRect box = loupeRect();
    if (box.isEmpty()) return;
    // Viewport coordinates: the loupe is a view decoration, never part of the scene (export).
    painter->save();
    painter->resetTransform();
    drawLoupe(*painter, box);
    painter->restore();
}

void EditorView::drawLoupe(QPainter& p, const QRect& box) const {
    const QRectF loupe(box.topLeft(), QSizeF(kLoupeSize, kLoupeSize));

    // Image pixels around the cursor's pixel, as the scene shows them (base image, annotations,
    // crop shade), at 1:1; the canvas color outside the image.
    const QPoint px = cursorPixel();
    QImage source(kLoupeSource, kLoupeSource, QImage::Format_ARGB32_Premultiplied);
    source.fill(backgroundBrush().color());
    {
        QPainter sp(&source);
        sp.setRenderHint(QPainter::Antialiasing);
        sp.setRenderHint(QPainter::TextAntialiasing);
        const QRectF from(px.x() - kLoupeSource / 2, px.y() - kLoupeSource / 2, kLoupeSource, kLoupeSource);
        scene()->render(&sp, QRectF(source.rect()), from, Qt::IgnoreAspectRatio);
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
    p.drawText(textBox, Qt::AlignCenter, loupeText());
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
    }
    return QGraphicsView::viewportEvent(event);
}

void EditorView::updateCursor() {
    if (spaceDown_ || mode_ == Mode::Pan) {
        viewport()->setCursor(mode_ == Mode::Pan ? Qt::ClosedHandCursor : Qt::OpenHandCursor);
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
    if (!nudgeActive_) lastViewPos_ = event->position().toPoint();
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
        const qreal hs = editorScene()->handleSize();
        for (QGraphicsItem* item : window_->selectedAnnotations()) {
            AnnotItem* a = asAnnot(item);
            const QVector<QPointF> hl = a->handles();
            for (int i = 0; i < hl.size(); ++i) {
                const QPointF sp = item->mapToScene(hl[i]);
                if (std::abs(sp.x() - p.x()) <= hs && std::abs(sp.y() - p.y()) <= hs) {
                    mode_ = Mode::Resize;
                    resizeItem_ = item;
                    resizeIndex_ = i;
                    resizeBefore_ = a->state();
                    event->accept();
                    return;
                }
            }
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
        start_ = p;
        mode_ = Mode::Create;
        event->accept();
        return;
    }
    QGraphicsView::mousePressEvent(event);
}

void EditorView::mouseMoveEvent(QMouseEvent* event) {
    const QPointF p = eventScenePos(event);
    hasCursor_ = true;
    if (!nudgeActive_) lastViewPos_ = event->position().toPoint();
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
        } else {
            asAnnot(resizeItem_)->moveHandle(resizeIndex_, resizeItem_->mapFromScene(p));
        }
        return true;
    case Mode::Crop:
        editorScene()->setCropRect(QRectF(start_, p));
        return true;
    case Mode::Create: {
        const ItemState st = creating_->state();
        if (st.kind == ItemKind::Line || st.kind == ItemKind::Arrow) creating_->setLine(QLineF(start_, p));
        else if (st.kind == ItemKind::Pen) {
            if (QLineF(st.points.last(), p).length() >= 1.0) creating_->addPoint(p);
        } else creating_->setRect(QRectF(start_, p));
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
    if (!nudgeActive_) lastViewPos_ = event->position().toPoint();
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
        if ((key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up || key == Qt::Key_Down) &&
            arrowKeysMoveCursor() && (hasCursor_ || mode_ != Mode::None)) {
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
