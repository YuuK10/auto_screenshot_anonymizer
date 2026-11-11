#pragma once
// Canvas view: zoom, pan and the mouse interaction of every tool.

#include "EditorTypes.h"

#include <QGraphicsView>
#include <QVector>

namespace aa::editor {

class EditorScene;
class EditorWindow;
class ShapeItem;
struct StateChange;

class EditorView : public QGraphicsView {
public:
    EditorView(EditorScene* scene, EditorWindow* window);

    void setTool(Tool tool);
    Tool tool() const { return tool_; }

    void zoomBy(qreal factor);
    void fitToWindow();
    void actualSize();
    // Current zoom, 1.0 = 100 %.
    qreal zoom() const;

    // Scene position of the pointer as the view uses it: the arrow-key nudge point while the
    // nudge is active, else the last mouse position mapped to the scene.
    QPointF cursorScenePos() const;
    // True while the arrow keys can move the cursor (setting on, drawing tool or handle drag,
    // no text editing, no Space-pan).
    bool arrowKeysMoveCursor() const;
    // True while a nudge point is in force (the OS cursor has not moved since the last nudge).
    bool nudgeActive() const;

    // Magnifier loupe (editorMagnifier setting): shown near the cursor with drawing tools.
    // Text and area are updated on every pointer, tool, mode or view change.
    bool loupeVisible() const { return !loupeRect_.isEmpty(); }
    // Loupe area in viewport coordinates (loupe + text box), empty when hidden.
    QRect loupeRect() const { return loupeRect_; }
    // Text under the loupe: "x, y" of the cursor's image pixel, plus "w × h" while creating or
    // cropping. Empty when hidden.
    QString loupeText() const { return loupeText_; }

protected:
    void drawForeground(QPainter* painter, const QRectF& rect) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    bool viewportEvent(QEvent* event) override;
    void scrollContentsBy(int dx, int dy) override;

private:
    enum class Mode { None, Pan, Resize, Move, Create, Crop };

    EditorScene* editorScene() const;
    bool textEditing() const;
    void zoomChanged();
    // Sets the viewport cursor from the tool, the mode and, with the Select tool, the resize
    // handle under the pointer (or being dragged).
    void updateCursor();
    // Resize handle of a selected annotation at scene point `p` (first match in selection order,
    // the same one a press there grabs).
    bool handleAt(const QPointF& p, QGraphicsItem** item, int* index) const;
    // Resize cursor for a handle: diagonal on box corners, vertical / horizontal on box edges,
    // the closest direction for line end points.
    Qt::CursorShape handleCursor(QGraphicsItem* item, int index) const;
    // Frame, Rectangle, Ellipse, Line, Arrow, Pen, Redaction, Crop, or a running handle drag.
    bool drawingActive() const;
    // Scene point of a mouse event; the nudge point when the event comes where the nudge put
    // the cursor (otherwise the nudge ends).
    QPointF eventScenePos(const QMouseEvent* event);
    // The nudge point is set and the base image did not change since.
    bool nudging() const;
    // The event comes at the global point where the last nudge put the OS cursor.
    bool atNudgePoint(const QMouseEvent* event) const;
    // Gives the view keyboard focus with a drawing tool, unless a text item is being edited.
    void takeDrawingFocus();
    // Conditions for showing the loupe.
    bool loupeWanted() const;
    // Applies a pointer position to the running resize / crop / create drag. Returns false when
    // no such drag runs.
    bool dragTo(const QPointF& scenePos);
    // Moves the cursor by (dx, dy) image pixels from its position rounded to whole pixels.
    void nudgeCursor(int dx, int dy);
    // Called whenever the pointer, the tool, the mode or the view transform changes.
    void pointerChanged();
    // Image pixel under the cursor.
    QPoint cursorPixel() const;
    void drawLoupe(QPainter& painter, const QRect& box) const;

    EditorWindow* window_;
    Tool tool_ = Tool::Select;
    Mode mode_ = Mode::None;
    bool spaceDown_ = false;
    QPoint panLast_;
    QPointF start_;
    // Resize
    QGraphicsItem* resizeItem_ = nullptr;
    int resizeIndex_ = -1;
    ItemState resizeBefore_;
    // Move
    QVector<QPair<QGraphicsItem*, ItemState>> moveBefore_;
    // Create
    ShapeItem* creating_ = nullptr;
    ItemKind creatingKind_ = ItemKind::Rectangle;
    QPointF createEnd_;   // last point applied to the created item
    QPointF penLast_;     // last point added to a Pen item
    QRectF penBounds_;    // bounding rect of the Pen points, kept incrementally
    // Pointer tracking (viewport coordinates) and arrow-key nudge.
    bool hasCursor_ = false;
    QPoint lastViewPos_;
    bool nudgeActive_ = false;
    QPointF nudgeScene_;
    QPoint nudgeViewPos_;
    QPointF nudgeGlobal_;
    quint64 nudgeGeneration_ = 0;
    // Loupe cache (viewport area and text), empty when hidden.
    QRect loupeRect_;
    QString loupeText_;
};

}  // namespace aa::editor
