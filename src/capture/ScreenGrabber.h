#pragma once
// Screen grab and monitor list, in physical pixels (the process is Per-Monitor-V2 DPI aware,
// which Qt 6 sets by default, so GDI coordinates are physical).

#include <QImage>
#include <QList>
#include <QPoint>
#include <QRect>
#include <QString>

namespace aa::capture {

struct MonitorInfo {
    QString deviceName;  // e.g. "\\.\DISPLAY1" (matches QScreen::name() on Windows)
    QRect rect;          // physical pixels, virtual-desktop coordinates
};

// All monitors (EnumDisplayMonitors + GetMonitorInfo).
QList<MonitorInfo> monitors();

// Bounding rectangle of the whole virtual desktop, physical pixels.
QRect virtualDesktopRect();

// Rectangle of the monitor under the mouse cursor, physical pixels.
QRect monitorUnderCursor();

// BitBlt of `rect` (physical virtual-desktop coordinates) into an RGB32 image of the same size.
// Returns a null image on failure.
QImage grabScreenRect(const QRect& rect);

}  // namespace aa::capture
