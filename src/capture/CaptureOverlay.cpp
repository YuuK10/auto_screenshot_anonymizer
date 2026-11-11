#include "CaptureOverlay.h"

#include "CursorNudge.h"

#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QtMath>

#include <windows.h>

namespace aa::capture {
namespace {

constexpr int kDragThreshold = 3;     // logical pixels before a press becomes a drag
constexpr int kLoupeSize = 120;       // logical pixels
constexpr int kLoupeZoom = 8;
constexpr int kLoupeSource = kLoupeSize / kLoupeZoom;  // 15 physical pixels, centered
const QColor kAccent(0, 174, 255);

QPoint physicalCursorPos() {
    POINT pt{};
    GetCursorPos(&pt);
    return QPoint(pt.x, pt.y);
}

// Win32 refuses SetForegroundWindow to a background process; attaching to the foreground
// thread's input queue lifts that restriction so the overlay receives Esc.
void forceForeground(QWidget* w) {
    const HWND hwnd = reinterpret_cast<HWND>(w->winId());
    const DWORD fgThread = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
    const DWORD self = GetCurrentThreadId();
    const bool attach = fgThread && fgThread != self && AttachThreadInput(fgThread, self, TRUE);
    SetForegroundWindow(hwnd);
    SetFocus(hwnd);
    if (attach) AttachThreadInput(fgThread, self, FALSE);
    w->activateWindow();
    w->raise();
    w->setFocus(Qt::ActiveWindowFocusReason);
}

const MonitorInfo* findMonitor(const QList<MonitorInfo>& list, QScreen* screen) {
    for (const MonitorInfo& m : list)
        if (m.deviceName.compare(screen->name(), Qt::CaseInsensitive) == 0) return &m;
    // Fallback: same physical size, nearest position.
    const QSize phys = (QSizeF(screen->geometry().size()) * screen->devicePixelRatio()).toSize();
    const MonitorInfo* best = nullptr;
    for (const MonitorInfo& m : list) {
        if (qAbs(m.rect.width() - phys.width()) > 2 || qAbs(m.rect.height() - phys.height()) > 2) continue;
        if (!best || (m.rect.topLeft() - screen->geometry().topLeft()).manhattanLength() <
                         (best->rect.topLeft() - screen->geometry().topLeft()).manhattanLength())
            best = &m;
    }
    return best;
}

}  // namespace

// ---------------------------------------------------------------------------------------------
// RegionSession

RegionSession::RegionSession(QImage frozen, QRect frozenRect, QList<SnapWindow> windows, bool showMagnifier,
                             bool arrowKeysMoveCursor)
    : frozen_(std::move(frozen)), frozenRect_(frozenRect), windows_(std::move(windows)),
      showMagnifier_(showMagnifier), arrowKeysMoveCursor_(arrowKeysMoveCursor) {}

RegionSession::~RegionSession() {
    for (const auto& o : overlays_) delete o.data();
}

void RegionSession::show() {
    const QList<MonitorInfo> mons = monitors();
    const QPoint cursor = physicalCursorPos();
    CaptureOverlay* underCursor = nullptr;
    for (QScreen* screen : QGuiApplication::screens()) {
        const MonitorInfo* m = findMonitor(mons, screen);
        if (!m) {
            qWarning("Capture: no monitor matches screen %s", qPrintable(screen->name()));
            continue;
        }
        auto* o = new CaptureOverlay(this, screen, m->rect.intersected(frozenRect_));
        overlays_.append(o);
        o->show();
        if (m->rect.contains(cursor)) underCursor = o;
    }
    if (overlays_.isEmpty()) {
        cancel();
        return;
    }
    forceForeground(underCursor ? underCursor : overlays_.first().data());
}

std::optional<QRect> RegionSession::snapAt(const QPoint& physical) const {
    return snapHitTest(windows_, physical);
}

void RegionSession::setActiveOverlay(CaptureOverlay* active) {
    for (const auto& o : overlays_)
        if (o && o != active) o->clearHover();
}

bool RegionSession::nudgeCursor(int key, Qt::KeyboardModifiers modifiers) {
    if (!arrowKeysMoveCursor_ || done_) return false;
    // The overlay holding the left button keeps the drag on its monitor, as for a real mouse.
    CaptureOverlay* owner = nullptr;
    for (const auto& o : overlays_)
        if (o && o->isPressed()) owner = o;
    QList<QRect> monitorRects;
    for (const auto& o : overlays_)
        if (o) monitorRects.append(o->monitor());
    const auto target = nudgeOnMonitors(physicalCursorPos(), key, modifiers, monitorRects,
                                        owner ? std::optional(owner->monitor()) : std::nullopt);
    if (!target) return false;
    if (!SetCursorPos(target->x(), target->y()))
        qWarning("Capture: SetCursorPos(%d, %d) failed (error %lu)", target->x(), target->y(), GetLastError());
    // Windows may refuse or adjust the move (ClipCursor, secure desktop): the OS is the truth.
    const QPoint actual = physicalCursorPos();

    if (owner) {
        owner->moveCursorTo(actual);  // clamped to the drag's monitor, as a mouse drag is
        return true;
    }
    CaptureOverlay* dest = nullptr;
    for (const auto& o : overlays_)
        if (o && o->monitor().contains(actual)) dest = o;
    if (dest) dest->moveCursorTo(actual);
    else setActiveOverlay(nullptr);  // on no overlay: no stale hover or magnifier anywhere
    return true;
}

void RegionSession::selectRect(const QRect& rect) {
    if (done_) return;
    const QRect r = rect.intersected(frozenRect_);
    if (r.isEmpty()) return;
    done_ = true;
    // A crop of the frozen capture, never a new grab.
    const QImage image = frozen_.copy(r.translated(-frozenRect_.topLeft()));
    closeOverlays();
    emit finished(image);
}

void RegionSession::cancel() {
    if (done_) return;
    done_ = true;
    closeOverlays();
    emit cancelled();
}

void RegionSession::closeOverlays() {
    for (const auto& o : overlays_) {
        if (!o) continue;
        o->hide();
        o->deleteLater();
    }
    overlays_.clear();
}

// ---------------------------------------------------------------------------------------------
// CaptureOverlay

CaptureOverlay::CaptureOverlay(RegionSession* session, QScreen* screen, const QRect& monitor)
    : QWidget(nullptr, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool),
      session_(session), monitor_(monitor) {
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAttribute(Qt::WA_NoSystemBackground);
    setMouseTracking(true);
    setCursor(Qt::CrossCursor);
    setFocusPolicy(Qt::StrongFocus);
    setScreen(screen);
    setGeometry(screen->geometry());

    const QSize expected = (QSizeF(screen->geometry().size()) * screen->devicePixelRatio()).toSize();
    if (qAbs(expected.width() - monitor_.width()) > 2 || qAbs(expected.height() - monitor_.height()) > 2)
        qWarning("Capture: screen %s is %dx%d physical, monitor rect is %dx%d", qPrintable(screen->name()),
                 expected.width(), expected.height(), monitor_.width(), monitor_.height());

    const QImage slice = session_->frozen().copy(monitor_.translated(-session_->frozenRect().topLeft()));
    bright_ = QPixmap::fromImage(slice);
    QImage dim = slice.convertToFormat(QImage::Format_RGB32);
    {
        QPainter p(&dim);
        p.fillRect(dim.rect(), QColor(0, 0, 0, 110));
    }
    dimmed_ = QPixmap::fromImage(dim);

    const QPoint cursor = physicalCursorPos();
    if (monitor_.contains(cursor)) {
        cursor_ = cursor;
        hasCursor_ = true;
        updateHover(cursor);
    }
}

void CaptureOverlay::clearHover() {
    if (!hover_ && !hasCursor_) return;
    hover_.reset();
    hasCursor_ = false;
    update();
}

QPoint CaptureOverlay::toPhysical(const QPointF& logical) const {
    const double sx = double(monitor_.width()) / qMax(1, width());
    const double sy = double(monitor_.height()) / qMax(1, height());
    const int x = monitor_.left() + qFloor(logical.x() * sx);
    const int y = monitor_.top() + qFloor(logical.y() * sy);
    return QPoint(qBound(monitor_.left(), x, monitor_.right()), qBound(monitor_.top(), y, monitor_.bottom()));
}

QPoint CaptureOverlay::eventPhysical(const QPointF& logical) const {
    const QPoint p = toPhysical(logical);
    // Integer scaling maps logical positions to physical pixels exactly: nothing to fix.
    const qreal dpr = devicePixelRatio();
    if (qFuzzyCompare(dpr, qreal(qRound(dpr)))) return p;
    const QPoint os = physicalCursorPos();
    if (monitor_.contains(os) && qAbs(os.x() - p.x()) <= 1 && qAbs(os.y() - p.y()) <= 1) return os;
    return p;
}

void CaptureOverlay::moveCursorTo(const QPoint& physical) {
    const QPoint p(qBound(monitor_.left(), physical.x(), monitor_.right()),
                   qBound(monitor_.top(), physical.y(), monitor_.bottom()));
    // A nudge with the left button held is a deliberate move: it starts the drag at once,
    // without the mouse drag threshold, so each press changes the selection by one pixel.
    if (pressed_) dragging_ = true;
    trackCursor(p, toLogical(QRect(p, QSize(1, 1))).topLeft());
}

QRectF CaptureOverlay::toLogical(const QRect& physical) const {
    const double sx = double(qMax(1, width())) / monitor_.width();
    const double sy = double(qMax(1, height())) / monitor_.height();
    return QRectF((physical.left() - monitor_.left()) * sx, (physical.top() - monitor_.top()) * sy,
                  physical.width() * sx, physical.height() * sy);
}

void CaptureOverlay::updateHover(const QPoint& physical) {
    hover_.reset();
    if (const auto r = session_->snapAt(physical)) {
        const QRect clipped = r->intersected(monitor_);
        if (!clipped.isEmpty()) hover_ = clipped;
    }
}

QRect CaptureOverlay::selection() const {
    if (!dragging_) return {};
    // Both the press pixel and the cursor pixel are inside the selection.
    return QRect(pressPhysical_, cursor_).normalized();
}

void CaptureOverlay::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const QRectF all(QPointF(0, 0), QSizeF(size()));
    p.drawPixmap(all, dimmed_, QRectF(dimmed_.rect()));

    std::optional<QRect> shown;
    if (dragging_) shown = selection();
    else if (hasCursor_) shown = hover_;

    if (shown && !shown->isEmpty()) {
        const QRectF target = toLogical(*shown);
        p.drawPixmap(target, bright_, QRectF(shown->translated(-monitor_.topLeft())));
        p.setPen(QPen(kAccent, 2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(target.adjusted(1, 1, -1, -1));
        drawLabel(p, target, QStringLiteral("%1 × %2").arg(shown->width()).arg(shown->height()));
    }

    if (hasCursor_ && session_->showMagnifier()) drawMagnifier(p);
}

void CaptureOverlay::drawLabel(QPainter& p, const QRectF& anchor, const QString& text) {
    const QFontMetrics fm(font());
    QRectF box(0, 0, fm.horizontalAdvance(text) + 12, fm.height() + 6);
    box.moveBottomLeft(anchor.topLeft() - QPointF(0, 4));
    if (box.top() < 0) box.moveTopLeft(anchor.topLeft() + QPointF(4, 4));  // inside if no room above
    if (box.right() > width()) box.moveRight(width());
    if (box.left() < 0) box.moveLeft(0);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 190));
    p.drawRoundedRect(box, 3, 3);
    p.setPen(Qt::white);
    p.drawText(box, Qt::AlignCenter, text);
}

void CaptureOverlay::drawMagnifier(QPainter& p) {
    const QRectF cursorLogical = toLogical(QRect(cursor_, QSize(1, 1)));
    const QFontMetrics fm(font());
    const QString coords = QStringLiteral("%1, %2").arg(cursor_.x()).arg(cursor_.y());
    QString sizeText;
    if (dragging_) {
        const QRect s = selection();
        sizeText = QStringLiteral("%1 × %2").arg(s.width()).arg(s.height());
    }
    const int textLines = sizeText.isEmpty() ? 1 : 2;
    const QSizeF total(kLoupeSize, kLoupeSize + textLines * fm.height() + 6);

    // Bottom-right of the cursor, flipped to stay on this monitor.
    constexpr double kOffset = 20;
    QPointF topLeft = cursorLogical.center() + QPointF(kOffset, kOffset);
    if (topLeft.x() + total.width() > width()) topLeft.setX(cursorLogical.center().x() - kOffset - total.width());
    if (topLeft.y() + total.height() > height()) topLeft.setY(cursorLogical.center().y() - kOffset - total.height());
    const QRectF loupe(topLeft, QSizeF(kLoupeSize, kLoupeSize));

    // Source pixels centred on the cursor, from the whole frozen capture (black outside it).
    const QPoint src = cursor_ - session_->frozenRect().topLeft() - QPoint(kLoupeSource / 2, kLoupeSource / 2);
    const QImage zoom = session_->frozen().copy(QRect(src, QSize(kLoupeSource, kLoupeSource)));
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    p.drawImage(loupe, zoom);

    const double cell = double(kLoupeSize) / kLoupeSource;
    const QRectF centre(loupe.left() + (kLoupeSource / 2) * cell, loupe.top() + (kLoupeSource / 2) * cell, cell, cell);
    p.setPen(QPen(QColor(255, 255, 255, 120), 1));
    p.drawLine(QPointF(loupe.left(), centre.center().y()), QPointF(centre.left(), centre.center().y()));
    p.drawLine(QPointF(centre.right(), centre.center().y()), QPointF(loupe.right(), centre.center().y()));
    p.drawLine(QPointF(centre.center().x(), loupe.top()), QPointF(centre.center().x(), centre.top()));
    p.drawLine(QPointF(centre.center().x(), centre.bottom()), QPointF(centre.center().x(), loupe.bottom()));
    p.setPen(QPen(kAccent, 1));
    p.drawRect(centre);
    p.setPen(QPen(kAccent, 2));
    p.drawRect(loupe);

    QRectF textBox(loupe.left(), loupe.bottom() + 2, kLoupeSize, total.height() - kLoupeSize - 2);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 190));
    p.drawRect(textBox);
    p.setPen(Qt::white);
    p.drawText(textBox, Qt::AlignCenter, sizeText.isEmpty() ? coords : coords + QLatin1Char('\n') + sizeText);
    p.restore();
}

void CaptureOverlay::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::RightButton) {
        session_->cancel();
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    pressed_ = true;
    dragging_ = false;
    pressLogical_ = e->position();
    pressPhysical_ = eventPhysical(e->position());
    cursor_ = pressPhysical_;
    hasCursor_ = true;
}

void CaptureOverlay::mouseMoveEvent(QMouseEvent* e) {
    trackCursor(eventPhysical(e->position()), e->position());
}

void CaptureOverlay::trackCursor(const QPoint& physical, const QPointF& logical) {
    cursor_ = physical;
    hasCursor_ = true;
    session_->setActiveOverlay(this);
    if (pressed_ && !dragging_ && (logical - pressLogical_).manhattanLength() > kDragThreshold)
        dragging_ = true;
    if (!dragging_) updateHover(cursor_);
    update();
}

void CaptureOverlay::mouseReleaseEvent(QMouseEvent* e) {
    if (e->button() != Qt::LeftButton || !pressed_) return;
    pressed_ = false;
    if (dragging_) {
        const QRect sel = selection();
        dragging_ = false;
        session_->selectRect(sel);  // may delete this overlay later (deleteLater)
        return;
    }
    if (hover_) session_->selectRect(*hover_);
}

void CaptureOverlay::keyPressEvent(QKeyEvent* e) {
    if (e->key() == Qt::Key_Escape) {
        session_->cancel();
        return;
    }
    // Auto-repeat is allowed: holding an arrow key keeps moving the cursor.
    if (session_->nudgeCursor(e->key(), e->modifiers())) {
        e->accept();
        return;
    }
    QWidget::keyPressEvent(e);
}

void CaptureOverlay::enterEvent(QEnterEvent* e) {
    session_->setActiveOverlay(this);
    cursor_ = eventPhysical(e->position());
    hasCursor_ = true;
    updateHover(cursor_);
    update();
}

void CaptureOverlay::leaveEvent(QEvent*) {
    if (pressed_) return;  // keep the selection while dragging outside
    clearHover();
}

}  // namespace aa::capture
