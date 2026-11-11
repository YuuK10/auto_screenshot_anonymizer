#include "EditorScene.h"

#include "EditorItems.h"

#include <QGraphicsPathItem>
#include <QGraphicsPixmapItem>
#include <QPainter>
#include <QPen>

#include <algorithm>
#include <limits>

namespace aa::editor {

namespace {

// Crop shade: editor-only, skipped while the scene renders without decorations.
class CropShadeItem : public QGraphicsPathItem {
public:
    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override {
        auto* es = static_cast<EditorScene*>(scene());
        if (es && es->isExporting()) return;
        QGraphicsPathItem::paint(painter, option, widget);
    }
};

}  // namespace

EditorScene::EditorScene(const QImage& base, QObject* parent) : QGraphicsScene(parent) {
    // Few items, and their bounding rect depends on the zoom (handle size): no BSP index.
    setItemIndexMethod(QGraphicsScene::NoIndex);
    pixmapItem_ = addPixmap(QPixmap());
    pixmapItem_->setZValue(-std::numeric_limits<qreal>::max());
    pixmapItem_->setTransformationMode(Qt::FastTransformation);
    pixmapItem_->setShapeMode(QGraphicsPixmapItem::BoundingRectShape);

    cropOverlay_ = new CropShadeItem;
    cropOverlay_->setZValue(std::numeric_limits<qreal>::max());
    cropOverlay_->setBrush(QColor(0, 0, 0, 120));
    QPen pen(Qt::white, 0, Qt::DashLine);
    pen.setCosmetic(true);
    cropOverlay_->setPen(pen);
    cropOverlay_->setVisible(false);
    addItem(cropOverlay_);

    base_ = base;
    // Scene units are image pixels: a HiDPI capture must not be drawn at size / DPR.
    base_.setDevicePixelRatio(1);
    pixmapItem_->setPixmap(QPixmap::fromImage(base_));
    setSceneRect(QRectF(base_.rect()));
}

void EditorScene::setBaseImage(const QImage& image) {
    base_ = image;
    base_.setDevicePixelRatio(1);
    ++generation_;
    pixmapItem_->setPixmap(QPixmap::fromImage(base_));
    setSceneRect(QRectF(base_.rect()));
    clearCropRect();
    update();
}

void EditorScene::setHandleSize(qreal size) {
    if (qFuzzyCompare(size, handleSize_)) return;
    handleSize_ = size;
    for (QGraphicsItem* item : annotationItems()) {
        if (AnnotItem* a = asAnnot(item)) a->handleSizeChanged();
    }
    update();
}

QList<QGraphicsItem*> EditorScene::annotationItems() const {
    QList<QGraphicsItem*> out;
    const QList<QGraphicsItem*> all = items(Qt::AscendingOrder);
    for (QGraphicsItem* item : all) {
        if (!item->parentItem() && asAnnot(item)) out << item;
    }
    // The cached stacking order of items() can be stale right after z changes: sort by z
    // (stable, so equal z values keep the insertion order).
    std::stable_sort(out.begin(), out.end(),
                     [](QGraphicsItem* a, QGraphicsItem* b) { return a->zValue() < b->zValue(); });
    return out;
}

void EditorScene::setCropRect(const QRectF& rect) {
    cropRect_ = rect.normalized().intersected(QRectF(base_.rect()));
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    path.addRect(QRectF(base_.rect()));
    path.addRect(cropRect_);
    cropOverlay_->setPath(path);
    cropOverlay_->setVisible(true);
}

void EditorScene::clearCropRect() {
    cropRect_ = QRectF();
    cropOverlay_->setVisible(false);
}

bool EditorScene::hasCropRect() const {
    return cropOverlay_->isVisible() && !cropRect_.isEmpty();
}

void EditorScene::renderClean(QPainter* painter, const QRectF& target, const QRectF& source) {
    // Only a flag read by the items' paint(): no item changes, so no repaint is scheduled
    // (this runs inside the view's paint event).
    const bool wasExporting = exporting_;
    exporting_ = true;
    render(painter, target, source, Qt::IgnoreAspectRatio);
    exporting_ = wasExporting;
}

QImage EditorScene::renderExport() {
    QImage out(base_.size(), QImage::Format_ARGB32_Premultiplied);
    out.fill(Qt::transparent);
    const bool overlayVisible = cropOverlay_->isVisible();
    cropOverlay_->setVisible(false);
    exporting_ = true;
    {
        QPainter p(&out);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::TextAntialiasing);
        render(&p, QRectF(out.rect()), QRectF(base_.rect()), Qt::IgnoreAspectRatio);
    }
    exporting_ = false;
    cropOverlay_->setVisible(overlayVisible);
    return out.convertToFormat(QImage::Format_ARGB32);
}

}  // namespace aa::editor
