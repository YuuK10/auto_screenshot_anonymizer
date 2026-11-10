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

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;

private:
    enum class Mode { None, Pan, Resize, Move, Create, Crop };

    EditorScene* editorScene() const;
    bool textEditing() const;
    void zoomChanged();
    void updateCursor();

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
};

}  // namespace aa::editor
