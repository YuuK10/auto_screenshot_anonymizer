#pragma once
// Region selection overlay: one frameless top-most tool window per monitor showing the frozen
// capture dimmed, with window snapping, drag selection and a magnifier loupe.

#include "ScreenGrabber.h"
#include "WindowList.h"

#include <QImage>
#include <QList>
#include <QObject>
#include <QPixmap>
#include <QPointer>
#include <QWidget>

#include <optional>

class QScreen;

namespace aa::capture {

class CaptureOverlay;

// Shared state of one region capture: the frozen image and the window snapshot, both taken
// before any overlay is shown. Emits exactly one of finished() or cancelled(), then deletes its
// overlays.
class RegionSession : public QObject {
    Q_OBJECT
public:
    RegionSession(QImage frozen, QRect frozenRect, QList<SnapWindow> windows, bool showMagnifier);
    ~RegionSession() override;

    void show();

    // Called by the overlays. `rect` is in physical virtual-desktop coordinates.
    void selectRect(const QRect& rect);
    void cancel();

    const QImage& frozen() const { return frozen_; }
    const QRect& frozenRect() const { return frozenRect_; }  // virtual desktop, physical pixels
    bool showMagnifier() const { return showMagnifier_; }
    std::optional<QRect> snapAt(const QPoint& physical) const;
    // Hides the hover highlight on every overlay except `active` (the cursor left them).
    void setActiveOverlay(CaptureOverlay* active);

signals:
    void finished(const QImage& image);
    void cancelled();

private:
    void closeOverlays();

    QImage frozen_;
    QRect frozenRect_;
    QList<SnapWindow> windows_;
    bool showMagnifier_;
    QList<QPointer<CaptureOverlay>> overlays_;
    bool done_ = false;
};

class CaptureOverlay : public QWidget {
    Q_OBJECT
public:
    // `monitor` = physical rectangle of `screen`, from monitors().
    CaptureOverlay(RegionSession* session, QScreen* screen, const QRect& monitor);

    void clearHover();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    void enterEvent(QEnterEvent*) override;
    void leaveEvent(QEvent*) override;

private:
    QPoint toPhysical(const QPointF& logical) const;  // clamped to the monitor
    QRectF toLogical(const QRect& physical) const;
    void updateHover(const QPoint& physical);
    QRect selection() const;  // physical, empty if not dragging
    void drawMagnifier(QPainter& p);
    void drawLabel(QPainter& p, const QRectF& anchor, const QString& text);

    RegionSession* session_;
    QRect monitor_;      // physical
    QPixmap bright_;     // frozen slice of this monitor
    QPixmap dimmed_;
    QPoint cursor_;      // physical
    bool hasCursor_ = false;
    std::optional<QRect> hover_;  // physical, clipped to the monitor
    bool pressed_ = false;
    bool dragging_ = false;
    QPointF pressLogical_;
    QPoint pressPhysical_;
};

}  // namespace aa::capture
