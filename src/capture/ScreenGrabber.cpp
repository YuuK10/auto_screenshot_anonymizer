#include "ScreenGrabber.h"

#include <windows.h>

namespace aa::capture {
namespace {

QRect toQRect(const RECT& r) { return QRect(r.left, r.top, r.right - r.left, r.bottom - r.top); }

BOOL CALLBACK monitorEnumProc(HMONITOR monitor, HDC, LPRECT, LPARAM data) {
    auto* list = reinterpret_cast<QList<MonitorInfo>*>(data);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, &info))
        list->append({QString::fromWCharArray(info.szDevice), toQRect(info.rcMonitor)});
    return TRUE;
}

}  // namespace

QList<MonitorInfo> monitors() {
    QList<MonitorInfo> list;
    EnumDisplayMonitors(nullptr, nullptr, monitorEnumProc, reinterpret_cast<LPARAM>(&list));
    return list;
}

QRect virtualDesktopRect() {
    return QRect(GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN),
                 GetSystemMetrics(SM_CXVIRTUALSCREEN), GetSystemMetrics(SM_CYVIRTUALSCREEN));
}

QRect monitorUnderCursor() {
    POINT pt{};
    GetCursorPos(&pt);
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY), &info))
        return toQRect(info.rcMonitor);
    return virtualDesktopRect();
}

QImage grabScreenRect(const QRect& rect) {
    if (rect.isEmpty()) return {};
    HDC screen = GetDC(nullptr);
    if (!screen) return {};
    HDC mem = CreateCompatibleDC(screen);
    if (!mem) {
        ReleaseDC(nullptr, screen);
        return {};
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = rect.width();
    bmi.bmiHeader.biHeight = -rect.height();  // top-down rows, like QImage
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bitmap = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);

    QImage image;
    HGDIOBJ old = (bitmap && bits) ? SelectObject(mem, bitmap) : nullptr;
    if (old && old != HGDI_ERROR) {
        // CAPTUREBLT includes layered (translucent) windows.
        if (BitBlt(mem, 0, 0, rect.width(), rect.height(), screen, rect.x(), rect.y(),
                   SRCCOPY | CAPTUREBLT)) {
            GdiFlush();
            // BGRX rows of 4*width bytes match QImage::Format_RGB32; copy() detaches from the DIB.
            image = QImage(static_cast<const uchar*>(bits), rect.width(), rect.height(),
                           rect.width() * 4, QImage::Format_RGB32)
                        .copy();
        }
        SelectObject(mem, old);
    }
    if (bitmap) DeleteObject(bitmap);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return image;
}

}  // namespace aa::capture
