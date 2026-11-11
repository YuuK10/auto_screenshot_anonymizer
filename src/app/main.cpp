#include "AnalysisController.h"
#include "DetectApi.h"
#include "EditorApi.h"
#include "Theme.h"
#include "TrayApp.h"

#include <QApplication>
#include <QCoreApplication>
#include <QFuture>
#include <QLocalServer>
#include <QLocalSocket>
#include <QtConcurrent/QtConcurrentRun>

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
    aa::ui::installTheme(app);  // style, palette and font; follows Windows light/dark mode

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

    // Editor "Analyze" button -> detection pipeline (M4). Must run before any editor opens.
    aa::installAnalysisHandler();

    aa::TrayApp tray;
    QObject::connect(&server, &QLocalServer::newConnection, &tray, [&] {
        while (QLocalSocket* s = server.nextPendingConnection()) {
            QObject::connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
            tray.showAlreadyRunning();
        }
    });
    if (!tray.start()) return 1;

    // Load ONNX Runtime and the OCR models in the background so the first analysis does not
    // pay the load time. warmUpDetector() is thread-safe and idempotent: an analysis started
    // meanwhile simply waits for the same load. A failure is reported again by that analysis.
    QFuture<void> warmUp = QtConcurrent::run([] {
        QString error;
        if (!aa::warmUpDetector(&error)) qWarning("Detector warm-up failed: %s", qPrintable(error));
    });
    // The load cannot be interrupted; wait for it before static teardown at exit.
    QObject::connect(&app, &QCoreApplication::aboutToQuit, [&warmUp] { warmUp.waitForFinished(); });

    return QApplication::exec();
}
