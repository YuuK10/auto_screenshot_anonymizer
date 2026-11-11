#include "Icons.h"

#include "Theme.h"

#include <QIconEngine>
#include <QLineF>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace aa::ui {

namespace {

constexpr qreal kStroke = 1.8;

void polyline(QPainter* p, std::initializer_list<QPointF> pts, bool closed = false) {
    const QPolygonF poly = QList<QPointF>(pts);
    if (closed) p->drawPolygon(poly);
    else p->drawPolyline(poly);
}

// Filled triangular arrow head with its tip at `tip`, pointing away from `from`.
void arrowHead(QPainter* p, const QPointF& tip, const QPointF& from, qreal length, qreal halfWidth) {
    QLineF axis(tip, from);
    axis.setLength(length);
    const QPointF base = axis.p2();
    const QLineF normal = axis.normalVector();
    QPointF n = normal.p2() - normal.p1();
    const qreal nl = std::hypot(n.x(), n.y());
    if (nl > 0) n *= halfWidth / nl;
    p->save();
    p->setBrush(p->pen().color());
    QPen pen = p->pen();
    pen.setWidthF(1.0);
    p->setPen(pen);
    polyline(p, {tip, base + n, base - n}, true);
    p->restore();
}

// Open chevron head (two strokes) at `tip`, pointing away from `from`.
void openHead(QPainter* p, const QPointF& tip, const QPointF& from, qreal length) {
    QLineF axis(tip, from);
    axis.setLength(length);
    QLineF a = axis, b = axis;
    a.setAngle(axis.angle() + 40);
    b.setAngle(axis.angle() - 40);
    p->drawLine(a);
    p->drawLine(b);
}

// Clips everything outside `rect` grown by `gap`, so a shape drawn next can pass "behind" it.
void clipOut(QPainter* p, const QRectF& rect, qreal gap) {
    QPainterPath all;
    all.addRect(QRectF(-4, -4, 32, 32));
    QPainterPath hole;
    hole.addRoundedRect(rect.adjusted(-gap, -gap, gap, gap), 2, 2);
    p->setClipPath(all.subtracted(hole));
}

void corners(QPainter* p, qreal a, qreal b, qreal len) {
    polyline(p, {{a, a + len}, {a, a}, {a + len, a}});
    polyline(p, {{b - len, a}, {b, a}, {b, a + len}});
    polyline(p, {{b, b - len}, {b, b}, {b - len, b}});
    polyline(p, {{a + len, b}, {a, b}, {a, b - len}});
}

void mosaic(QPainter* p, const QColor& c) {
    const QRectF r(4, 4, 16, 16);
    QPainterPath clip;
    clip.addRoundedRect(r, 2.5, 2.5);
    p->save();
    p->setClipPath(clip);
    const qreal cell = r.width() / 3;
    for (int y = 0; y < 3; ++y) {
        for (int x = 0; x < 3; ++x) {
            QColor cc = c;
            if ((x + y) % 2) cc.setAlphaF(c.alphaF() * 0.35);
            p->fillRect(QRectF(r.left() + x * cell, r.top() + y * cell, cell + 0.05, cell + 0.05), cc);
        }
    }
    p->restore();
    p->drawRoundedRect(r, 2.5, 2.5);
}

void sparkle(QPainter* p, const QPointF& c, qreal r) {
    const qreal k = r * 0.16;
    QPainterPath path;
    path.moveTo(c.x(), c.y() - r);
    path.quadTo(c.x() + k, c.y() - k, c.x() + r, c.y());
    path.quadTo(c.x() + k, c.y() + k, c.x(), c.y() + r);
    path.quadTo(c.x() - k, c.y() + k, c.x() - r, c.y());
    path.quadTo(c.x() - k, c.y() - k, c.x(), c.y() - r);
    p->save();
    p->setBrush(p->pen().color());
    QPen pen = p->pen();
    pen.setWidthF(1.0);
    p->setPen(pen);
    p->drawPath(path);
    p->restore();
}

void label(QPainter* p, const QString& text, int pixelSize, bool bold) {
    QFont f(QStringLiteral("Segoe UI"));
    f.setPixelSize(pixelSize);
    f.setBold(bold);
    f.setWeight(bold ? QFont::Black : QFont::DemiBold);
    p->setFont(f);
    p->drawText(QRectF(0, 0, 24, 24), Qt::AlignCenter, text);
}

void curvedArrow(QPainter* p) {  // undo shape, pointing left
    polyline(p, {{9, 14}, {4, 9}, {9, 4}});
    QPainterPath path;
    path.moveTo(4, 9);
    path.lineTo(14.5, 9);
    path.arcTo(QRectF(9, 9, 11, 11), 90, -180);
    path.lineTo(11, 20);
    p->drawPath(path);
}

void monitor(QPainter* p, const QRectF& screen, qreal standLength) {
    p->drawRoundedRect(screen, 1.5, 1.5);
    const qreal cx = screen.center().x();
    p->drawLine(QPointF(cx, screen.bottom()), QPointF(cx, screen.bottom() + standLength));
    p->drawLine(QPointF(cx - 3.5, screen.bottom() + standLength), QPointF(cx + 3.5, screen.bottom() + standLength));
}

class VectorIconEngine : public QIconEngine {
public:
    VectorIconEngine(Icon id, const QColor& fixed) : id_(id), fixed_(fixed) {}

    void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State state) override {
        paintIcon(painter, rect, id_, colorFor(mode, state));
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        return scaledPixmap(size, mode, state, 1.0);
    }

    QPixmap scaledPixmap(const QSize& size, QIcon::Mode mode, QIcon::State state, qreal scale) override {
        QPixmap pm(size * scale);
        pm.setDevicePixelRatio(scale);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        paint(&p, QRect(QPoint(0, 0), size), mode, state);
        return pm;
    }

    QSize actualSize(const QSize& size, QIcon::Mode, QIcon::State) override { return size; }
    QIconEngine* clone() const override { return new VectorIconEngine(id_, fixed_); }
    QString key() const override { return QStringLiteral("aa-vector"); }

private:
    QColor colorFor(QIcon::Mode mode, QIcon::State state) const {
        const Tokens& t = tokens();
        QColor c = fixed_.isValid() ? fixed_ : (state == QIcon::On ? t.accent : t.text);
        if (mode == QIcon::Disabled) {
            c = fixed_.isValid() ? fixed_ : t.muted;
            c.setAlpha(t.dark ? 120 : 140);
        }
        return c;
    }

    Icon id_;
    QColor fixed_;
};

}  // namespace

void paintIcon(QPainter* p, const QRectF& rect, Icon id, const QColor& c) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setRenderHint(QPainter::TextAntialiasing);
    const qreal s = std::min(rect.width(), rect.height()) / 24.0;
    p->translate(rect.center() - QPointF(12 * s, 12 * s));
    p->scale(s, s);
    p->setPen(QPen(c, kStroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->setBrush(Qt::NoBrush);

    switch (id) {
    case Icon::Select:
        polyline(p, {{5, 4.5}, {19.5, 10.5}, {13, 12.8}, {10.8, 19.5}}, true);
        break;
    case Icon::Frame:
        p->drawRoundedRect(QRectF(4, 4, 16, 16), 1.5, 1.5);
        break;
    case Icon::Rectangle:
    case Icon::SolidBox:
        p->setBrush(c);
        p->drawRoundedRect(QRectF(4, 5, 16, 14), 1.5, 1.5);
        break;
    case Icon::Ellipse:
        p->drawEllipse(QPointF(12, 12), 8.5, 8.5);
        break;
    case Icon::Line:
        p->drawLine(QPointF(5, 19), QPointF(19, 5));
        break;
    case Icon::Arrow:
        p->drawLine(QPointF(5, 19), QPointF(18.5, 5.5));
        polyline(p, {{10, 5.5}, {18.5, 5.5}, {18.5, 14}});
        break;
    case Icon::Pen:
        polyline(p, {{4, 20}, {5, 15.5}, {15.5, 5}, {19, 8.5}, {8.5, 19}}, true);
        p->drawLine(QPointF(13.5, 7), QPointF(17, 10.5));
        break;
    case Icon::Text:
        polyline(p, {{6, 7.5}, {6, 5.5}, {18, 5.5}, {18, 7.5}});
        p->drawLine(QPointF(12, 5.5), QPointF(12, 19));
        p->drawLine(QPointF(9.5, 19), QPointF(14.5, 19));
        break;
    case Icon::Redact:
    case Icon::Pixelate:
        mosaic(p, c);
        break;
    case Icon::Crop:
        polyline(p, {{7, 3}, {7, 17}, {21, 17}});
        polyline(p, {{17, 21}, {17, 7}, {3, 7}});
        break;
    case Icon::Copy: {
        const QRectF front(9, 9, 12, 12);
        p->drawRoundedRect(front, 2, 2);
        clipOut(p, front, 2.2);
        p->drawRoundedRect(QRectF(3, 3, 12, 12), 2, 2);
        break;
    }
    case Icon::Save:
        polyline(p, {{3.5, 3.5}, {16, 3.5}, {20.5, 8}, {20.5, 20.5}, {3.5, 20.5}}, true);
        polyline(p, {{7.5, 20.5}, {7.5, 14}, {16.5, 14}, {16.5, 20.5}});
        polyline(p, {{7.5, 3.5}, {7.5, 8}, {14, 8}});
        break;
    case Icon::SaveAs:
    case Icon::Folder:
        polyline(p, {{3, 5}, {9.5, 5}, {11.5, 7.5}, {21, 7.5}, {21, 19}, {3, 19}}, true);
        break;
    case Icon::Undo:
        curvedArrow(p);
        break;
    case Icon::Redo:
        p->translate(24, 0);
        p->scale(-1, 1);
        curvedArrow(p);
        break;
    case Icon::Scale:
        p->drawRoundedRect(QRectF(3.5, 11.5, 9, 9), 1.5, 1.5);
        p->drawLine(QPointF(12, 12), QPointF(20, 4));
        polyline(p, {{14, 4}, {20, 4}, {20, 10}});
        break;
    case Icon::Expand: {
        p->drawRoundedRect(QRectF(8, 8, 8, 8), 1, 1);
        QPen dashed = p->pen();
        dashed.setDashPattern({1.2, 1.6});
        dashed.setCapStyle(Qt::FlatCap);
        p->setPen(dashed);
        p->drawRect(QRectF(3.5, 3.5, 17, 17));
        break;
    }
    case Icon::BringForward: {
        const QRectF front(9, 3.5, 11.5, 11.5);
        p->setBrush(c);
        p->drawRoundedRect(front, 2, 2);
        p->setBrush(Qt::NoBrush);
        clipOut(p, front, 2.0);
        p->drawRoundedRect(QRectF(3.5, 9, 11.5, 11.5), 2, 2);
        break;
    }
    case Icon::SendBackward: {
        const QRectF front(3.5, 9, 11.5, 11.5);
        p->drawRoundedRect(front, 2, 2);
        clipOut(p, front, 2.0);
        p->setBrush(c);
        p->drawRoundedRect(QRectF(9, 3.5, 11.5, 11.5), 2, 2);
        break;
    }
    case Icon::Delete:
        p->drawLine(QPointF(3.5, 6.5), QPointF(20.5, 6.5));
        polyline(p, {{9, 6.5}, {9, 3.5}, {15, 3.5}, {15, 6.5}});
        polyline(p, {{5.5, 6.5}, {6.5, 20.5}, {17.5, 20.5}, {18.5, 6.5}});
        p->drawLine(QPointF(10, 10.5), QPointF(10, 16.5));
        p->drawLine(QPointF(14, 10.5), QPointF(14, 16.5));
        break;
    case Icon::Fit:
        corners(p, 3.5, 20.5, 4.5);
        p->drawRoundedRect(QRectF(8, 9, 8, 6), 1, 1);
        break;
    case Icon::ActualSize:
        p->drawRoundedRect(QRectF(3, 5, 18, 14), 2, 2);
        label(p, QStringLiteral("1:1"), 9, true);
        break;
    case Icon::Analyze:
        sparkle(p, QPointF(10, 13.5), 7.5);
        sparkle(p, QPointF(18.5, 5.5), 3.2);
        break;
    case Icon::Cancel:
        p->drawLine(QPointF(6.5, 6.5), QPointF(17.5, 17.5));
        p->drawLine(QPointF(17.5, 6.5), QPointF(6.5, 17.5));
        break;
    case Icon::More:
        p->setBrush(c);
        p->setPen(Qt::NoPen);
        for (qreal x : {5.5, 12.0, 18.5}) p->drawEllipse(QPointF(x, 12), 1.8, 1.8);
        break;
    case Icon::Refresh: {
        const QRectF r(4, 4, 16, 16);
        QPainterPath path;
        path.arcMoveTo(r, 80);
        path.arcTo(r, 80, 300);
        p->drawPath(path);
        const QPointF end = path.currentPosition();
        const qreal a = qDegreesToRadians(20.0);  // end angle (80 + 300 - 360)
        // Tangent of a counter-clockwise arc at angle a, in screen coordinates (y down).
        const QPointF tangent(-std::sin(a), -std::cos(a));
        openHead(p, end, end - tangent * 5, 5);
        break;
    }
    case Icon::Bold:
        label(p, QStringLiteral("B"), 19, true);
        break;
    case Icon::Check:
        polyline(p, {{5, 12.5}, {10, 17.5}, {19.5, 7}});
        break;
    case Icon::Add:
        p->drawLine(QPointF(12, 5), QPointF(12, 19));
        p->drawLine(QPointF(5, 12), QPointF(19, 12));
        break;
    case Icon::Remove:
        p->drawLine(QPointF(5, 12), QPointF(19, 12));
        break;
    case Icon::ArrowNone:
        p->drawLine(QPointF(3, 12), QPointF(21, 12));
        break;
    case Icon::ArrowEnd:
        p->drawLine(QPointF(3, 12), QPointF(16, 12));
        arrowHead(p, QPointF(21.5, 12), QPointF(3, 12), 7, 4);
        break;
    case Icon::ArrowBoth:
        p->drawLine(QPointF(8, 12), QPointF(16, 12));
        arrowHead(p, QPointF(21.5, 12), QPointF(3, 12), 7, 4);
        arrowHead(p, QPointF(2.5, 12), QPointF(21, 12), 7, 4);
        break;
    case Icon::CaptureRegion:
        corners(p, 3.5, 20.5, 4.5);
        p->drawLine(QPointF(12, 8.5), QPointF(12, 15.5));
        p->drawLine(QPointF(8.5, 12), QPointF(15.5, 12));
        break;
    case Icon::CaptureScreen:
        monitor(p, QRectF(2.5, 4, 19, 12.5), 4);
        break;
    case Icon::CaptureAll: {
        const QRectF back(9.5, 3.5, 12, 8.5);
        const QRectF front(2.5, 8, 12, 8.5);
        monitor(p, front, 3.5);
        clipOut(p, front, 1.8);
        p->drawRoundedRect(back, 1.5, 1.5);
        break;
    }
    case Icon::OpenImage:
        p->drawRoundedRect(QRectF(3, 4, 18, 16), 2, 2);
        polyline(p, {{3.5, 17}, {9, 11.5}, {14, 16.5}, {16.5, 14}, {20.5, 18}});
        p->drawEllipse(QPointF(16, 8.8), 1.6, 1.6);
        break;
    case Icon::Clipboard: {
        const QRectF clip(8.5, 2.5, 7, 4);
        p->drawRoundedRect(clip, 1, 1);
        clipOut(p, clip, 0.8);
        p->drawRoundedRect(QRectF(4.5, 4.5, 15, 17), 2, 2);
        break;
    }
    case Icon::Settings: {
        const struct { qreal y, knob; } rows[] = {{6.5, 9}, {12, 15.5}, {17.5, 7.5}};
        for (const auto& r : rows) {
            if (r.knob - 2.3 > 3.5) p->drawLine(QPointF(3.5, r.y), QPointF(r.knob - 2.3, r.y));
            if (r.knob + 2.3 < 20.5) p->drawLine(QPointF(r.knob + 2.3, r.y), QPointF(20.5, r.y));
            p->drawEllipse(QPointF(r.knob, r.y), 2.1, 2.1);
        }
        break;
    }
    case Icon::About:
        p->drawEllipse(QPointF(12, 12), 9, 9);
        p->drawLine(QPointF(12, 11), QPointF(12, 16.5));
        p->setBrush(c);
        p->setPen(Qt::NoPen);
        p->drawEllipse(QPointF(12, 7.6), 1.2, 1.2);
        break;
    case Icon::Exit: {
        const QRectF r(4, 5, 16, 16);
        QPainterPath path;
        path.arcMoveTo(r, 125);
        path.arcTo(r, 125, 290);
        p->drawPath(path);
        p->drawLine(QPointF(12, 3), QPointF(12, 11.5));
        break;
    }
    case Icon::Keyboard:
        p->drawRoundedRect(QRectF(2.5, 6, 19, 12), 2, 2);
        p->drawLine(QPointF(8.5, 14.5), QPointF(15.5, 14.5));
        p->setBrush(c);
        p->setPen(Qt::NoPen);
        for (qreal x : {6.5, 9.5, 12.5, 15.5, 18.5}) p->drawEllipse(QPointF(x - 0.5, 9.5), 0.9, 0.9);
        for (qreal x : {6.5, 17.5}) p->drawEllipse(QPointF(x, 14.5), 0.9, 0.9);
        break;
    }
    p->restore();
}

QIcon icon(Icon id) { return QIcon(new VectorIconEngine(id, QColor())); }

QIcon icon(Icon id, const QColor& color) { return QIcon(new VectorIconEngine(id, color)); }

QIcon swatchIcon(const QColor& color) {
    QIcon result;
    for (qreal dpr : {1.0, 1.25, 1.5, 2.0}) {
        const int logical = 16;
        QPixmap pm(QSize(logical, logical) * dpr);
        pm.setDevicePixelRatio(dpr);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r(0.5, 0.5, logical - 1, logical - 1);
        QPainterPath shape;
        shape.addRoundedRect(r, 3, 3);
        p.setClipPath(shape);
        if (color.alpha() < 255) {
            p.fillRect(r, Qt::white);
            if (color.alpha() == 0) {
                p.setPen(QPen(QColor(0xd3, 0x2f, 0x2f), 1.6));
                p.drawLine(r.bottomLeft(), r.topRight());
            } else {
                const qreal cell = logical / 4.0;
                for (int y = 0; y < 4; ++y)
                    for (int x = 0; x < 4; ++x)
                        if ((x + y) % 2) p.fillRect(QRectF(x * cell, y * cell, cell, cell), QColor(0xc8, 0xc8, 0xc8));
            }
        }
        p.fillRect(r, color);
        p.setClipping(false);
        p.setPen(QPen(tokens().borderStrong, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 3, 3);
        p.end();
        result.addPixmap(pm);
    }
    return result;
}

}  // namespace aa::ui
