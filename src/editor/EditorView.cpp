#include "EditorView.h"

#include "EditorCommands.h"
#include "EditorItems.h"
#include "EditorScene.h"
#include "EditorWindow.h"

#include <QKeyEvent>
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
}

void EditorView::mousePressEvent(QMouseEvent* event) {
    const QPointF p = mapToScene(event->position().toPoint());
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
    const QPointF p = mapToScene(event->position().toPoint());
    switch (mode_) {
    case Mode::Pan: {
        const QPoint pos = event->position().toPoint();
        const QPoint d = pos - panLast_;
        panLast_ = pos;
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - d.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - d.y());
        event->accept();
        return;
    }
    case Mode::Resize:
        if (!resizeItem_ || resizeItem_->scene() != scene()) {
            // The item left the scene mid-drag (e.g. Ctrl+Z): abandon the resize.
            mode_ = Mode::None;
            resizeItem_ = nullptr;
        } else {
            asAnnot(resizeItem_)->moveHandle(resizeIndex_, resizeItem_->mapFromScene(p));
        }
        event->accept();
        return;
    case Mode::Crop:
        editorScene()->setCropRect(QRectF(start_, p));
        event->accept();
        return;
    case Mode::Create: {
        const ItemState st = creating_->state();
        if (st.kind == ItemKind::Line || st.kind == ItemKind::Arrow) creating_->setLine(QLineF(start_, p));
        else if (st.kind == ItemKind::Pen) {
            if (QLineF(st.points.last(), p).length() >= 1.0) creating_->addPoint(p);
        } else creating_->setRect(QRectF(start_, p));
        event->accept();
        return;
    }
    default:
        QGraphicsView::mouseMoveEvent(event);
    }
}

void EditorView::mouseReleaseEvent(QMouseEvent* event) {
    const Mode mode = mode_;
    mode_ = Mode::None;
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
        if (event->key() == Qt::Key_Space) {
            if (!event->isAutoRepeat()) {
                spaceDown_ = true;
                updateCursor();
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
        event->accept();
        return;
    }
    QGraphicsView::keyReleaseEvent(event);
}

}  // namespace aa::editor
