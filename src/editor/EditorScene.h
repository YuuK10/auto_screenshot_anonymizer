#pragma once
// Graphics scene of one editor window: the base image (bottom-most pixmap item), the
// annotation items and the editor-only crop overlay.

#include <QGraphicsScene>
#include <QImage>

class QGraphicsPixmapItem;
class QGraphicsPathItem;

namespace aa::editor {

class EditorScene : public QGraphicsScene {
public:
    explicit EditorScene(const QImage& base, QObject* parent = nullptr);

    const QImage& baseImage() const { return base_; }
    quint64 baseGeneration() const { return generation_; }
    // Replaces the base image and increments the generation.
    void setBaseImage(const QImage& image);

    // True while renderExport() runs: items skip selection handles and editor-only markers.
    bool isExporting() const { return exporting_; }

    // Size of the resize handles in scene units (constant on screen whatever the zoom).
    qreal handleSize() const { return handleSize_; }
    void setHandleSize(qreal size);

    // Annotation items (top-level AnnotItem objects in this scene), bottom to top.
    QList<QGraphicsItem*> annotationItems() const;

    // Crop tool overlay (editor-only).
    void setCropRect(const QRectF& rect);
    void clearCropRect();
    bool hasCropRect() const;
    QRectF cropRect() const { return cropRect_; }

    // Renders the base image and the annotations at 1:1, without selection handles, text
    // cursors or editor-only decorations.
    QImage renderExport();
    // Renders `source` (scene) into `target` like renderExport (no handles, text cursors or crop
    // shade), without changing any item. Used by the editor magnifier.
    void renderClean(QPainter* painter, const QRectF& target, const QRectF& source);

private:
    QImage base_;
    quint64 generation_ = 0;
    bool exporting_ = false;
    qreal handleSize_ = 8;
    QGraphicsPixmapItem* pixmapItem_ = nullptr;
    QGraphicsPathItem* cropOverlay_ = nullptr;
    QRectF cropRect_;
};

}  // namespace aa::editor
