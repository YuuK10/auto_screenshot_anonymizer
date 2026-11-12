#pragma once

#include "AppSettings.h"
#include "CaptureApi.h"

#include <QIcon>
#include <QObject>
#include <QPointer>

#include <memory>

class QSystemTrayIcon;
class QMenu;
class QMessageBox;
class QWidget;

namespace aa {

// Owns the tray icon and wires the modules together (capture -> editor, settings, hotkeys).
class TrayApp : public QObject {
    Q_OBJECT
public:
    explicit TrayApp(QObject* parent = nullptr);
    ~TrayApp() override;

    bool start();  // shows the tray icon and installs the hotkeys

public slots:
    void capture(aa::CaptureMode mode);
    // Same as capture(), started after the tray menu / tray click has faded out, so that the
    // menu is not part of the screen grab.
    void captureFromTray(aa::CaptureMode mode);
    void openImageFile();
    void editClipboardImage();
    void showSettings();
    void showAbout();
    void showAlreadyRunning();
    void exitApp();

private:
    void applyHotkeys();
    void onCaptured(const QImage& image);
    QWidget* dialogOwner();  // invisible owner of tray-level window-modal dialogs

    AppSettings settings_;
    QSystemTrayIcon* tray_ = nullptr;
    QMenu* menu_ = nullptr;
    QPointer<QMessageBox> about_;  // non-modal About box, at most one
    std::unique_ptr<QWidget> dialogOwner_;
    bool openingImage_ = false;
};

// Programmatic app icon (no binary asset needed).
QIcon makeAppIcon();

}  // namespace aa
