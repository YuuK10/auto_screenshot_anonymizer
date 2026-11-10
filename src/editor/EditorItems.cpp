#include "EditorItems.h"

#include "DetectApi.h"
#include "EditorScene.h"

#include <QFocusEvent>
#include <QFont>
#include <QGraphicsSceneMouseEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPathStroker>
#include <QStyleOptionGraphicsItem>
#include <QTextCursor>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace aa::editor {

namespace {

const QColor kHandleColor(0x1e, 0x88, 0xe5);

bool isBoxKind(ItemKind k) {
    return k == ItemKind::Frame || k == ItemKind::Rectangle || k == ItemKind::Ellipse ||
           k == ItemKind::Redaction;
}

QVector<QPointF> rectHandles(const QRectF& r) {
    const qreal cx = (r.left() + r.right()) / 2;
    const qreal cy = (r.top() + r.bottom()) / 2;
    return {r.topLeft(), {cx, r.top()},    r.topRight(),   {r.right(), cy},
            r.bottomRight(), {cx, r.bottom()}, r.bottomLeft(), {r.left(), cy}};
}

// Handle order: 0 top-left, 1 top, 2 top-right, 3 right, 4 bottom-right, 5 bottom,
// 6 bottom-left, 7 left. The result is not normalized so the handle keeps its meaning.
QRectF resizeRect(QRectF r, int index, const QPointF& p) {
    switch (index) {
    case 0: r.setTopLeft(p); break;
    case 1: r.setTop(p.y()); break;
    case 2: r.setTopRight(p); break;
    case 3: r.setRight(p.x()); break;
    case 4: r.setBottomRight(p); break;
    case 5: r.setBottom(p.y()); break;
    case 6: r.setBottomLeft(p); break;
    case 7: r.setLeft(p.x()); break;
    default: break;
    }
    return r;
}

qreal arrowLength(int width) { return std::max<qreal>(12.0, width * 3.5); }

// Filled arrow head with its tip at `tip`, pointing away from `from`.
QPolygonF arrowHead(const QPointF& from, const QPointF& tip, int width) {
    const QLineF l(from, tip);
    if (l.length() < 0.01) return {};
    const qreal len = arrowLength(width);
    const qreal half = len * 0.45;
    const QPointF dir = (tip - from) / l.length();
    const QPointF normal(-dir.y(), dir.x());
    const QPointF base = tip - dir * len;
    return QPolygonF({tip, base + normal * half, base - normal * half});
}

void paintHandles(QPainter* painter, const QRectF& outline, const QVector<QPointF>& handles,
                  qreal size) {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);
    QPen dash(kHandleColor, 0, Qt::DashLine);
    dash.setCosmetic(true);
    painter->setPen(dash);
    painter->setBrush(Qt::NoBrush);
    painter->drawRect(outline);
    QPen solid(kHandleColor, 0);
    solid.setCosmetic(true);
    painter->setPen(solid);
    painter->setBrush(Qt::white);
    for (const QPointF& h : handles) {
        painter->drawRect(QRectF(h.x() - size / 2, h.y() - size / 2, size, size));
    }
    painter->restore();
}

EditorScene* editorScene(const QGraphicsItem* item) {
    return dynamic_cast<EditorScene*>(item->scene());
}

}  // namespace

AnnotItem* asAnnot(QGraphicsItem* item) { return dynamic_cast<AnnotItem*>(item); }

QGraphicsItem* createItem(const ItemState& state) {
    if (state.kind == ItemKind::Text) return new TextItem(state);
    return new ShapeItem(state);
}

QString maskedText(const QString& text) {
    if (text.size() <= 2) return QString(text.size(), QLatin1Char('*'));
    return text.left(2) + QString(text.size() - 2, QLatin1Char('*'));
}

void scaleState(ItemState& s, qreal sx, qreal sy) {
    auto sp = [&](const QPointF& p) { return QPointF(p.x() * sx, p.y() * sy); };
    s.pos = sp(s.pos);
    s.rect = QRectF(sp(s.rect.topLeft()), sp(s.rect.bottomRight()));
    s.line = QLineF(sp(s.line.p1()), sp(s.line.p2()));
    for (QPointF& p : s.points) p = sp(p);
    s.props.fontSize = std::max(1, qRound(s.props.fontSize * (sx + sy) / 2));
}

// ---------------------------------------------------------------- ShapeItem

ShapeItem::ShapeItem(const ItemState& state) {
    setFlags(ItemIsSelectable | ItemIsMovable);
    setState(state);
}

ItemState ShapeItem::state() const {
    ItemState s = s_;
    s.pos = pos();
    s.z = zValue();
    return s;
}

void ShapeItem::setState(const ItemState& state) {
    prepareGeometryChange();
    s_ = state;
    setPos(state.pos);
    setZValue(state.z);
    updateToolTip();
    update();
}

void ShapeItem::setRect(const QRectF& rect) {
    prepareGeometryChange();
    s_.rect = rect;
    update();
}

void ShapeItem::setLine(const QLineF& line) {
    prepareGeometryChange();
    s_.line = line;
    update();
}

void ShapeItem::addPoint(const QPointF& point) {
    prepareGeometryChange();
    s_.points << point;
    update();
}

bool ShapeItem::isDetected() const {
    return s_.kind == ItemKind::Redaction &&
           (s_.source.contains(QLatin1String("ai")) || s_.source.contains(QLatin1String("rules")));
}

void ShapeItem::updateToolTip() {
    if (!isDetected()) {
        setToolTip(QString());
        return;
    }
    QStringList lines;
    lines << QStringLiteral("Category: %1").arg(s_.category);
    if (!s_.matchText.isEmpty()) lines << QStringLiteral("Text: %1").arg(maskedText(s_.matchText));
    if (!s_.reason.isEmpty()) lines << QStringLiteral("Reason: %1").arg(s_.reason);
    lines << QStringLiteral("Source: %1").arg(s_.source);
    setToolTip(lines.join(QLatin1Char('\n')));
}

QRectF ShapeItem::geometryRect() const {
    switch (s_.kind) {
    case ItemKind::Line:
    case ItemKind::Arrow:
        return QRectF(s_.line.p1(), s_.line.p2()).normalized();
    case ItemKind::Pen:
        return s_.points.boundingRect();
    default:
        return s_.rect.normalized();
    }
}

QVector<QPointF> ShapeItem::handles() const {
    switch (s_.kind) {
    case ItemKind::Line:
    case ItemKind::Arrow:
        return {s_.line.p1(), s_.line.p2()};
    case ItemKind::Pen:
        return rectHandles(s_.points.boundingRect());
    default:
        return rectHandles(s_.rect);
    }
}

void ShapeItem::moveHandle(int index, const QPointF& p) {
    prepareGeometryChange();
    switch (s_.kind) {
    case ItemKind::Line:
    case ItemKind::Arrow:
        if (index == 0) s_.line.setP1(p);
        else s_.line.setP2(p);
        break;
    case ItemKind::Pen: {
        const QRectF old = s_.points.boundingRect();
        QRectF nr = resizeRect(old, index, p);
        // Freehand strokes are not mirrored: keep at least 1 px in each direction.
        if (nr.width() < 1) {
            if (index == 0 || index == 6 || index == 7) nr.setLeft(nr.right() - 1);
            else nr.setRight(nr.left() + 1);
        }
        if (nr.height() < 1) {
            if (index == 0 || index == 1 || index == 2) nr.setTop(nr.bottom() - 1);
            else nr.setBottom(nr.top() + 1);
        }
        const qreal fx = old.width() > 0 ? nr.width() / old.width() : 1;
        const qreal fy = old.height() > 0 ? nr.height() / old.height() : 1;
        for (QPointF& pt : s_.points) {
            pt = QPointF(nr.left() + (pt.x() - old.left()) * fx, nr.top() + (pt.y() - old.top()) * fy);
        }
        break;
    }
    default:
        s_.rect = resizeRect(s_.rect, index, p);
        break;
    }
    update();
}

QRectF ShapeItem::boundingRect() const {
    qreal margin = s_.props.width / 2.0 + 2;
    if (s_.kind == ItemKind::Arrow) margin += arrowLength(s_.props.width);
    if (const EditorScene* es = editorScene(this)) margin += es->handleSize();
    else margin += 8;
    return geometryRect().adjusted(-margin, -margin, margin, margin);
}

QPainterPath ShapeItem::shape() const {
    QPainterPath path;
    switch (s_.kind) {
    case ItemKind::Line:
    case ItemKind::Arrow:
    case ItemKind::Pen: {
        if (s_.kind == ItemKind::Pen) {
            if (s_.points.isEmpty()) return path;
            path.addPolygon(s_.points);
        } else {
            path.moveTo(s_.line.p1());
            path.lineTo(s_.line.p2());
        }
        QPainterPathStroker stroker;
        stroker.setWidth(std::max(s_.props.width, 8) + (s_.kind == ItemKind::Arrow ? 8 : 0));
        stroker.setCapStyle(Qt::RoundCap);
        stroker.setJoinStyle(Qt::RoundJoin);
        return stroker.createStroke(path);
    }
    default:
        path.addRect(s_.rect.normalized());
        return path;
    }
}

void ShapeItem::paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*) {
    const EditorScene* es = editorScene(this);
    const bool exporting = es && es->isExporting();
    const ItemProps& pr = s_.props;
    painter->setRenderHint(QPainter::Antialiasing);

    QPen pen(pr.stroke, pr.width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    switch (s_.kind) {
    case ItemKind::Frame:
        pen.setJoinStyle(Qt::MiterJoin);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(s_.rect.normalized());
        break;
    case ItemKind::Rectangle:
        painter->setPen(Qt::NoPen);
        painter->setBrush(pr.fill);
        painter->drawRect(s_.rect.normalized());
        break;
    case ItemKind::Ellipse:
        painter->setPen(pen);
        painter->setBrush(pr.fill.alpha() > 0 ? QBrush(pr.fill) : QBrush(Qt::NoBrush));
        painter->drawEllipse(s_.rect.normalized());
        break;
    case ItemKind::Line:
        painter->setPen(pen);
        painter->drawLine(s_.line);
        break;
    case ItemKind::Arrow: {
        const QPointF p1 = s_.line.p1(), p2 = s_.line.p2();
        const bool end = pr.arrows != ArrowHeads::None;
        const bool start = pr.arrows == ArrowHeads::Both;
        // Shorten the shaft under the heads so the round cap does not stick out of the tip.
        const qreal len = s_.line.length();
        const qreal cut = std::min(arrowLength(pr.width) * 0.8, len / 2);
        QPointF a = p1, b = p2;
        if (len > 0.01) {
            const QPointF dir = (p2 - p1) / len;
            if (end) b = p2 - dir * cut;
            if (start) a = p1 + dir * cut;
        }
        painter->setPen(pen);
        painter->drawLine(a, b);
        painter->setPen(Qt::NoPen);
        painter->setBrush(pr.stroke);
        if (end) painter->drawPolygon(arrowHead(p1, p2, pr.width));
        if (start) painter->drawPolygon(arrowHead(p2, p1, pr.width));
        break;
    }
    case ItemKind::Pen:
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        if (s_.points.size() == 1) painter->drawPoint(s_.points.first());
        else painter->drawPolyline(s_.points);
        break;
    case ItemKind::Redaction:
        paintRedaction(painter, exporting);
        break;
    case ItemKind::Text:
        break;
    }

    if (isSelected() && !exporting) {
        paintHandles(painter, geometryRect(), handles(), es ? es->handleSize() : 8);
    }
}

void ShapeItem::paintRedaction(QPainter* painter, bool exporting) {
    const ItemProps& pr = s_.props;
    // Snap outward to the pixel grid (floor left/top, ceil right/bottom in scene coordinates)
    // and paint without antialiasing, so edge pixels are fully covered.
    const QRect sceneGrid = mapRectToScene(s_.rect.normalized()).toAlignedRect();
    const QRectF local = mapRectFromScene(QRectF(sceneGrid));
    QColor solid = pr.redactionColor;
    solid.setAlpha(255);  // a translucent box would leak the original pixels
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, false);
    bool painted = false;
    const EditorScene* es = editorScene(this);
    if (pr.redactionStyle == RedactionStyle::Pixelate && es) {
        // Always sample the BASE image (never a cached render of the scene), so the export
        // is really redacted whatever lies on top.
        const QRect region = sceneGrid.intersected(es->baseImage().rect());
        if (!region.isEmpty()) {
            if (cache_.isNull() || cacheRect_ != region || cacheGeneration_ != es->baseGeneration() ||
                cachePixelSize_ != pr.pixelSize) {
                cache_ = es->baseImage().copy(region);
                aa::pixelateRect(cache_, cache_.rect(), std::max(2, pr.pixelSize));
                cacheRect_ = region;
                cacheGeneration_ = es->baseGeneration();
                cachePixelSize_ = pr.pixelSize;
            }
            painter->drawImage(mapRectFromScene(QRectF(region)), cache_);
            painted = true;
        }
    }
    // Solid style, and fail-closed fallback when pixelation cannot sample the base image.
    if (!painted) painter->fillRect(local, solid);
    painter->restore();

    if (!exporting && isDetected()) {
        // Editor-only marker for detected regions: tinted fill + dashed outline.
        const QColor tint = s_.source.contains(QLatin1String("ai")) ? QColor(0xd5, 0x00, 0xf9)
                                                                    : QColor(0x00, 0x91, 0xea);
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, false);
        QColor fill = tint;
        fill.setAlpha(50);
        painter->fillRect(local, fill);
        QPen dash(tint, 2, Qt::DashLine);
        dash.setCosmetic(true);
        painter->setPen(dash);
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(local);
        painter->restore();
    }
}

// ---------------------------------------------------------------- TextItem

TextItem::TextItem(const ItemState& state) {
    setFlags(ItemIsSelectable | ItemIsMovable | ItemIsFocusable);
    setTextInteractionFlags(Qt::NoTextInteraction);
    setState(state);
}

ItemState TextItem::state() const {
    ItemState s = s_;
    s.kind = ItemKind::Text;
    s.text = toPlainText();
    s.pos = pos();
    s.z = zValue();
    return s;
}

void TextItem::setState(const ItemState& state) {
    s_ = state;
    s_.kind = ItemKind::Text;
    setPos(state.pos);
    setZValue(state.z);
    if (toPlainText() != state.text) setPlainText(state.text);
    QFont font(state.props.fontFamily);
    font.setPixelSize(std::max(1, state.props.fontSize));
    font.setBold(state.props.bold);
    setFont(font);
    setDefaultTextColor(state.props.stroke);
    update();
}

void TextItem::startEditing() {
    editStart_ = state();
    setTextInteractionFlags(Qt::TextEditorInteraction);
    setFocus(Qt::MouseFocusReason);
    QTextCursor c = textCursor();
    c.movePosition(QTextCursor::End);
    setTextCursor(c);
}

bool TextItem::isEditing() const { return textInteractionFlags() != Qt::NoTextInteraction; }

void TextItem::paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) {
    const EditorScene* es = editorScene(this);
    const bool exporting = es && es->isExporting();
    if (s_.props.textBackground.alpha() > 0) painter->fillRect(boundingRect(), s_.props.textBackground);
    QStyleOptionGraphicsItem o(*option);
    o.state &= ~(QStyle::State_Selected | QStyle::State_HasFocus);
    QGraphicsTextItem::paint(painter, &o, widget);
    if (isSelected() && !exporting) paintHandles(painter, boundingRect(), {}, 0);
}

void TextItem::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape) {
        clearFocus();
        event->accept();
        return;
    }
    QGraphicsTextItem::keyPressEvent(event);
}

void TextItem::endEditing() {
    if (!isEditing()) return;
    setTextInteractionFlags(Qt::NoTextInteraction);
    QTextCursor c = textCursor();
    c.clearSelection();
    setTextCursor(c);
    if (hasFocus()) clearFocus();
    if (onEditingFinished) onEditingFinished(this, editStart_);
}

void TextItem::focusOutEvent(QFocusEvent* event) {
    QGraphicsTextItem::focusOutEvent(event);
    endEditing();
}

void TextItem::mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) {
    if (!isEditing()) startEditing();
    QGraphicsTextItem::mouseDoubleClickEvent(event);
}

}  // namespace aa::editor
