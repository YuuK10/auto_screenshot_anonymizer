#include "TrayApp.h"

#include "Autostart.h"
#include "Dialogs.h"
#include "Icons.h"
#include "EditorApi.h"
#include "SettingsApi.h"

#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QImageReader>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QScreen>
#include <QSystemTrayIcon>
#include <QTimer>

namespace aa {

QIcon makeAppIcon() {
    QIcon icon;
    for (int size : {16, 20, 24, 32, 48, 64, 256}) {
        QPixmap pm(size, size);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing);
        const qreal m = size * 0.06;
        const QRectF r(m, m, size - 2 * m, size - 2 * m);
        // Camera-frame corners.
        p.setPen(QPen(QColor(0x1e, 0x88, 0xe5), qMax(1.5, size * 0.09), Qt::SolidLine, Qt::RoundCap));
        const qreal c = r.width() * 0.3;
        p.drawLine(r.topLeft(), r.topLeft() + QPointF(c, 0));
        p.drawLine(r.topLeft(), r.topLeft() + QPointF(0, c));
        p.drawLine(r.topRight(), r.topRight() - QPointF(c, 0));
        p.drawLine(r.topRight(), r.topRight() + QPointF(0, c));
        p.drawLine(r.bottomLeft(), r.bottomLeft() + QPointF(c, 0));
        p.drawLine(r.bottomLeft(), r.bottomLeft() - QPointF(0, c));
        p.drawLine(r.bottomRight(), r.bottomRight() - QPointF(c, 0));
        p.drawLine(r.bottomRight(), r.bottomRight() - QPointF(0, c));
        // Pixelated block in the middle (redaction).
        const qreal cell = r.width() * 0.18;
        const QPointF o = r.center() - QPointF(cell * 1.5, cell);
        const QColor shades[] = {QColor(0x37, 0x47, 0x4f), QColor(0x60, 0x7d, 0x8b),
                                 QColor(0x90, 0xa4, 0xae)};
        for (int y = 0; y < 2; ++y)
            for (int x = 0; x < 3; ++x)
                p.fillRect(QRectF(o + QPointF(x * cell, y * cell), QSizeF(cell, cell)),
                           shades[(x + y) % 3]);
        p.end();
        icon.addPixmap(pm);
    }
    return icon;
}

TrayApp::TrayApp(QObject* parent) : QObject(parent), settings_(AppSettings::load()) {}

TrayApp::~TrayApp() { uninstallHotkeys(); }

bool TrayApp::start() {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        QMessageBox::critical(nullptr, QStringLiteral("AutoAnonymizer"),
                              QStringLiteral("No system tray available."));
        return false;
    }

    menu_ = new QMenu;
    using aa::ui::Icon;
    using aa::ui::icon;
    menu_->addAction(icon(Icon::CaptureRegion), QStringLiteral("Capture region"), this,
                     [this] { captureFromTray(CaptureMode::Region); });
    menu_->addAction(icon(Icon::CaptureScreen), QStringLiteral("Capture full screen"), this,
                     [this] { captureFromTray(CaptureMode::FullScreen); });
    menu_->addAction(icon(Icon::CaptureAll), QStringLiteral("Capture all monitors"), this,
                     [this] { captureFromTray(CaptureMode::AllMonitors); });
    menu_->addSeparator();
    menu_->addAction(icon(Icon::OpenImage), QStringLiteral("Open image..."), this, &TrayApp::openImageFile);
    menu_->addAction(icon(Icon::Clipboard), QStringLiteral("Edit image from clipboard"), this,
                     &TrayApp::editClipboardImage);
    menu_->addSeparator();
    menu_->addAction(icon(Icon::Settings), QStringLiteral("Settings..."), this, &TrayApp::showSettings);
    menu_->addAction(icon(Icon::About), QStringLiteral("About AutoAnonymizer..."), this, &TrayApp::showAbout);
    menu_->addSeparator();
    menu_->addAction(icon(Icon::Exit), QStringLiteral("Exit"), this, &TrayApp::exitApp);

    tray_ = new QSystemTrayIcon(makeAppIcon(), this);
    tray_->setToolTip(QStringLiteral("AutoAnonymizer"));
    tray_->setContextMenu(menu_);
    connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::DoubleClick || r == QSystemTrayIcon::Trigger)
            captureFromTray(CaptureMode::Region);
    });
    tray_->show();

    applyHotkeys();
    setStartWithWindows(settings_.startWithWindows);

    if (!settings_.firstRunDone) {
        tray_->showMessage(QStringLiteral("AutoAnonymizer is running"),
                           QStringLiteral("Press PrintScreen to capture a region. The app takes over the "
                                          "PrintScreen key while it runs. Right-click this icon for more."),
                           QSystemTrayIcon::Information, 10000);
        settings_.firstRunDone = true;
        settings_.save();
    }
    return true;
}

void TrayApp::applyHotkeys() {
    QString error;
    const HotkeyBindings b{settings_.hotkeyRegion, settings_.hotkeyFullScreen, settings_.hotkeyAllMonitors};
    if (!installHotkeys(b, [this](CaptureMode m) { capture(m); }, &error) && tray_)
        tray_->showMessage(QStringLiteral("Hotkeys unavailable"), error, QSystemTrayIcon::Warning, 8000);
}

void TrayApp::capture(CaptureMode mode) {
    startCapture(mode, CaptureOptions{settings_.showMagnifier, settings_.arrowKeysMoveCursor},
                 [this](const QImage& img) { onCaptured(img); });
}

void TrayApp::captureFromTray(CaptureMode mode) {
    // The screen is grabbed as soon as capture() runs; the tray menu's fade-out animation
    // (about 150 ms) would otherwise appear in the frozen image.
    constexpr int kMenuFadeDelayMs = 200;
    QTimer::singleShot(kMenuFadeDelayMs, this, [this, mode] { capture(mode); });
}

void TrayApp::onCaptured(const QImage& image) {
    if (image.isNull()) return;
    EditorOptions opt;
    opt.title = QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    opt.autoAnalyze = settings_.autoAnalyzeAfterCapture;
    openEditor(image, opt);
}

QWidget* TrayApp::dialogOwner() {
    // Tray-level dialogs have no window to belong to. A parentless exec() dialog is
    // application-modal and blocks the capture overlay and the editors; a Qt::WindowModal dialog
    // owned by this invisible window blocks only this window (docs/PLAN.md §3.14).
    if (!dialogOwner_) {
        dialogOwner_ = std::make_unique<QWidget>(nullptr, Qt::Tool | Qt::FramelessWindowHint);
        dialogOwner_->winId();  // native handle: the owner of native (Windows) file dialogs
    }
    // Centered on the screen under the cursor, so the dialogs open there.
    QScreen* screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen) screen = QGuiApplication::primaryScreen();
    if (screen) dialogOwner_->setGeometry(QRect(screen->availableGeometry().center(), QSize(1, 1)));
    return dialogOwner_.get();
}

void TrayApp::openImageFile() {
    if (openingImage_) return;  // the tray menu stays usable while the file dialog is open
    openingImage_ = true;
    QStringList filters;
    for (const QByteArray& f : QImageReader::supportedImageFormats()) filters << "*." + QString::fromLatin1(f);
    const QString path = ui::pickOpenFileName(dialogOwner(), QStringLiteral("Open image"), QString(),
                                              QStringLiteral("Images (%1);;All files (*)").arg(filters.join(' ')));
    openingImage_ = false;
    if (path.isEmpty()) return;
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QImage img = reader.read();
    if (img.isNull()) {
        // Non-modal, like the About box: nothing else waits for this message.
        auto* box = new QMessageBox(QMessageBox::Warning, QStringLiteral("Open image"),
                                    QStringLiteral("Cannot read %1: %2").arg(path, reader.errorString()),
                                    QMessageBox::Ok);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setWindowModality(Qt::NonModal);
        box->show();
        return;
    }
    openEditor(img, EditorOptions{QFileInfo(path).fileName(), false});
}

void TrayApp::editClipboardImage() {
    const QImage img = QApplication::clipboard()->image();
    if (img.isNull()) {
        tray_->showMessage(QStringLiteral("Clipboard"), QStringLiteral("The clipboard contains no image."),
                           QSystemTrayIcon::Information, 4000);
        return;
    }
    openEditor(img, EditorOptions{QStringLiteral("clipboard"), false});
}

void TrayApp::showSettings() {
    // Non-modal: a capture or an editor keeps working while the settings window is open.
    showSettingsDialog(settings_, [this](const AppSettings& s) {
        settings_ = s;
        applyHotkeys();
        setStartWithWindows(settings_.startWithWindows);
    });
}

void TrayApp::showAbout() {
    // Third-party components linked into the single exe (docs/PLAN.md §5).
    const QString text = QStringLiteral(
        "<h3>AutoAnonymizer %1</h3>"
        "<p>Screenshot tool that detects and redacts sensitive data with OCR, regex rules and an "
        "optional local Ollama vision model. Personal / internal use.</p>"
        "<p>Settings: <code>%2</code></p>"
        "<p><b>Third-party components</b></p>"
        "<ul>"
        "<li>Qt %3 (static) &mdash; GNU LGPL v3</li>"
        "<li>ONNX Runtime &mdash; MIT License</li>"
        "<li>PaddleOCR models via RapidOCR (PP-OCRv6 det/rec, mobile cls) &mdash; Apache License 2.0</li>"
        "<li>OpenCV (core, imgproc) &mdash; Apache License 2.0</li>"
        "<li>Polygon offset ported from Clipper 1 / pyclipper (Angus Johnson) &mdash; Boost Software License 1.0</li>"
        "<li>libwebp &mdash; BSD 3-Clause License</li>"
        "<li>libpng &mdash; libpng License; libjpeg-turbo &mdash; IJG and BSD 3-Clause Licenses; "
        "zlib &mdash; zlib License</li>"
        "<li>PCRE2 &mdash; BSD 3-Clause License; double-conversion &mdash; BSD 3-Clause License</li>"
        "</ul>")
        .arg(QStringLiteral(AA_VERSION), QDir::toNativeSeparators(AppSettings::filePath()).toHtmlEscaped(),
             QString::fromLatin1(qVersion()));
    // Non-modal, like the settings window: QMessageBox::about() is application-modal and would
    // block the capture overlay and the editors while it is open.
    if (about_) {
        about_->raise();
        about_->activateWindow();
        return;
    }
    about_ = new QMessageBox(QMessageBox::NoIcon, QStringLiteral("About AutoAnonymizer"), text, QMessageBox::Ok);
    about_->setIconPixmap(makeAppIcon().pixmap(64, 64));
    about_->setAttribute(Qt::WA_DeleteOnClose);
    about_->setWindowModality(Qt::NonModal);
    about_->show();
    about_->raise();
    about_->activateWindow();
}

void TrayApp::showAlreadyRunning() {
    if (tray_)
        tray_->showMessage(QStringLiteral("AutoAnonymizer"), QStringLiteral("Already running in the tray."),
                           QSystemTrayIcon::Information, 3000);
}

void TrayApp::exitApp() {
    uninstallHotkeys();
    if (about_) about_->close();
    if (tray_) tray_->hide();
    QApplication::quit();
}

}  // namespace aa
