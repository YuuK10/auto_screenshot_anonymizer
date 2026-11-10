// startCapture: full screen, all monitors, or the region overlay.
#include "CaptureApi.h"
#include "CaptureOverlay.h"
#include "ScreenGrabber.h"
#include "WindowList.h"

#include <QCoreApplication>
#include <QTimer>

namespace aa {
namespace {

// Delivers the result on the GUI thread after the current event.
void deliver(const QImage& image, const std::function<void(const QImage&)>& onCaptured) {
    QTimer::singleShot(0, qApp, [image, onCaptured] {
        if (onCaptured && !image.isNull()) onCaptured(image);
    });
}

}  // namespace

void startCapture(CaptureMode mode, const CaptureOptions& options,
                  std::function<void(const QImage&)> onCaptured) {
    if (mode == CaptureMode::FullScreen) {
        deliver(capture::grabScreenRect(capture::monitorUnderCursor()), onCaptured);
        return;
    }
    const QRect desktop = capture::virtualDesktopRect();
    QImage frozen = capture::grabScreenRect(desktop);
    if (mode == CaptureMode::AllMonitors || frozen.isNull()) {
        deliver(frozen, onCaptured);
        return;
    }

    // Region: everything is frozen before the overlay appears.
    auto* session = new capture::RegionSession(std::move(frozen), desktop, capture::snapshotWindows(),
                                               options.showMagnifier);
    QObject::connect(session, &capture::RegionSession::finished, session,
                     [session, onCaptured](const QImage& image) {
                         session->deleteLater();
                         deliver(image, onCaptured);
                     });
    QObject::connect(session, &capture::RegionSession::cancelled, session, [session] { session->deleteLater(); });
    session->show();
}

}  // namespace aa
