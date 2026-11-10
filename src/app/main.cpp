#include "DetectApi.h"
#include "EditorApi.h"
#include "TrayApp.h"

#include <QApplication>
#include <QCoreApplication>
#include <QLocalServer>
#include <QLocalSocket>

namespace {
// One instance per Windows user session.
QString instanceKey() { return QStringLiteral("AutoAnonymizer-%1").arg(qEnvironmentVariable("USERNAME")); }
}  // namespace

int main(int argc, char* argv[]) {
    // Hidden test CLI (no GUI, no tray).
    if (argc >= 2 && QByteArray(argv[1]) == "--detect-json") {
        QCoreApplication app(argc, argv);
        QStringList args = QCoreApplication::arguments();
        args.removeFirst();  // program
        args.removeFirst();  // --detect-json
        return aa::runDetectJsonCli(args);
    }

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("AutoAnonymizer"));
    QApplication::setOrganizationName(QStringLiteral("AutoAnonymizer"));
    QApplication::setApplicationVersion(QStringLiteral(AA_VERSION));
    QApplication::setQuitOnLastWindowClosed(false);  // the tray keeps the app alive
    QApplication::setWindowIcon(aa::makeAppIcon());

    // Single instance: if another instance answers, tell it and exit.
    {
        QLocalSocket probe;
        probe.connectToServer(instanceKey());
        if (probe.waitForConnected(300)) {
            probe.write("show\n");
            probe.waitForBytesWritten(300);
            return 0;
        }
    }
    QLocalServer::removeServer(instanceKey());
    QLocalServer server;
    server.listen(instanceKey());

    aa::TrayApp tray;
    QObject::connect(&server, &QLocalServer::newConnection, &tray, [&] {
        while (QLocalSocket* s = server.nextPendingConnection()) {
            QObject::connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
            tray.showAlreadyRunning();
        }
    });
    if (!tray.start()) return 1;
    return QApplication::exec();
}
