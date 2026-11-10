// M0 stub of CaptureApi.h: grabs the primary screen, no hotkeys. Agent A replaces this file.
#include "CaptureApi.h"

#include <QGuiApplication>
#include <QPixmap>
#include <QScreen>
#include <QTimer>

namespace aa {

void startCapture(CaptureMode, const CaptureOptions&, std::function<void(const QImage&)> onCaptured) {
    QTimer::singleShot(0, [onCaptured] {
        if (QScreen* s = QGuiApplication::primaryScreen()) onCaptured(s->grabWindow(0).toImage());
    });
}

}  // namespace aa
