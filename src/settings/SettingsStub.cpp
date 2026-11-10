// M0 stub of SettingsApi.h. Agent E replaces this file.
#include "SettingsApi.h"

#include <QMessageBox>

namespace aa {

bool openSettingsDialog(QWidget* parent, AppSettings&) {
    QMessageBox::information(parent, QStringLiteral("Settings"),
                             QStringLiteral("Settings dialog not implemented yet.\nFile: %1")
                                 .arg(AppSettings::filePath()));
    return false;
}

}  // namespace aa
