#include "Autostart.h"

#include <QCoreApplication>
#include <QDir>
#include <QSettings>

namespace aa {

namespace {
const char* kRunKey = R"(HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run)";
const char* kValue = "AutoAnonymizer";

QString commandLine() {
    return QStringLiteral("\"%1\"").arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath()));
}
}  // namespace

void setStartWithWindows(bool enabled) {
    QSettings run(QLatin1String(kRunKey), QSettings::NativeFormat);
    if (enabled) {
        if (run.value(QLatin1String(kValue)).toString() != commandLine())
            run.setValue(QLatin1String(kValue), commandLine());
    } else if (run.contains(QLatin1String(kValue))) {
        run.remove(QLatin1String(kValue));
    }
}

bool isStartWithWindowsEnabled() {
    QSettings run(QLatin1String(kRunKey), QSettings::NativeFormat);
    return run.contains(QLatin1String(kValue));
}

}  // namespace aa
