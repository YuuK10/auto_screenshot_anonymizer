// startCapture: full screen, all monitors, or the region overlay.
#include "CaptureApi.h"
#include "CaptureOverlay.h"
#include "ScreenGrabber.h"
#include "WindowList.h"

#include <QCoreApplication>
#include <QTimer>

namespace aa {
namespace {

// True from startCapture until the result is delivered or the overlay is cancelled.
bool g_inProgress = false;

// Delivers the result on the GUI thread after the current event, then ends the capture.
void deliver(const QImage& image, const std::function<void(const QImage&)>& onCaptured) {
    QTimer::singleShot(0, qApp, [image, onCaptured] {
        g_inProgress = false;
        if (onCaptured && !image.isNull()) onCaptured(image);
    });
}

}  // namespace

void startCapture(CaptureMode mode, const CaptureOptions& options,
                  std::function<void(const QImage&)> onCaptured) {
    if (g_inProgress) return;  // a capture (e.g. an open overlay) is already running
    g_inProgress = true;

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
                                               options.showMagnifier, options.arrowKeysMoveCursor);
    QObject::connect(session, &capture::RegionSession::finished, session,
                     [session, onCaptured](const QImage& image) {
                         session->deleteLater();
                         deliver(image, onCaptured);
                     });
    QObject::connect(session, &capture::RegionSession::cancelled, session, [session] {
        session->deleteLater();
        g_inProgress = false;
    });
    session->show();
}

}  // namespace aa
