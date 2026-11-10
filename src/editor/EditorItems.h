#pragma once
// Annotation items of the editor. Every item implements AnnotItem so the window and the undo
// commands can read and restore its full state without knowing its concrete type.

#include "EditorTypes.h"

#include <QGraphicsItem>
#include <QGraphicsTextItem>
#include <QImage>
#include <QVector>

#include <functional>

namespace aa::editor {

class EditorScene;

class AnnotItem {
public:
    virtual ~AnnotItem() = default;
    virtual ItemState state() const = 0;
    virtual void setState(const ItemState& state) = 0;
    virtual QGraphicsItem* graphicsItem() = 0;
    // Resize handles in item coordinates (empty = not resizable).
    virtual QVector<QPointF> handles() const { return {}; }
    // Drags handle `index` to `itemPos` (item coordinates).
    virtual void moveHandle(int /*index*/, const QPointF& /*itemPos*/) {}
    // Called when the on-screen handle size changes (zoom), so the bounding rect can grow.
    virtual void handleSizeChanged() {}
};

// AnnotItem of a graphics item, or nullptr for the base image, overlays and child items.
AnnotItem* asAnnot(QGraphicsItem* item);

// Creates the item matching `state.kind` (not added to any scene).
QGraphicsItem* createItem(const ItemState& state);

// Detected text shown in tooltips: first 2 characters, the rest replaced by '*'.
QString maskedText(const QString& text);

// Scales an item state for an image scale by (sx, sy). Line widths are kept; the font size
// follows the mean factor.
void scaleState(ItemState& state, qreal sx, qreal sy);

// Shapes, lines, arrows, freehand strokes and redactions.
class ShapeItem : public QGraphicsItem, public AnnotItem {
public:
    explicit ShapeItem(const ItemState& state);

    ItemState state() const override;
    void setState(const ItemState& state) override;
    QGraphicsItem* graphicsItem() override { return this; }
    QVector<QPointF> handles() const override;
    void moveHandle(int index, const QPointF& itemPos) override;
    void handleSizeChanged() override { prepareGeometryChange(); }

    // Geometry editing while a shape is being drawn.
    void setRect(const QRectF& rect);
    void setLine(const QLineF& line);
    void addPoint(const QPointF& point);

    QRectF boundingRect() const override;
    QPainterPath shape() const override;
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

private:
    QRectF geometryRect() const;
    bool isDetected() const;
    void paintRedaction(QPainter* painter, bool exporting);
    void updateToolTip();

    ItemState s_;
    // Pixelate cache: base image region, generation and pixel size it was computed for.
    QImage cache_;
    QRect cacheRect_;
    quint64 cacheGeneration_ = ~quint64(0);
    int cachePixelSize_ = 0;
};

// Text with inline editing. Esc or a click elsewhere ends the editing.
class TextItem : public QGraphicsTextItem, public AnnotItem {
public:
    explicit TextItem(const ItemState& state);

    ItemState state() const override;
    void setState(const ItemState& state) override;
    QGraphicsItem* graphicsItem() override { return this; }

    void startEditing();
    // Ends inline editing (if active) and reports it through onEditingFinished.
    void endEditing();
    bool isEditing() const;

    // True until the item has been committed to the undo stack (new text being typed).
    bool isNew = false;
    // Called when editing ends, with the state the item had when editing started.
    std::function<void(TextItem*, const ItemState& before)> onEditingFinished;

protected:
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override;

private:
    ItemState s_;  // props and metadata; text/pos/z are read from the item
    ItemState editStart_;
};

}  // namespace aa::editor
