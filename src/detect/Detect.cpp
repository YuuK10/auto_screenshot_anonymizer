// Detection pipeline entry points (python detect.detect) and the hidden test CLI.
#include "DetectInternal.h"

namespace aa {

Detection detect(const QImage&, const DetectOptions&, const CancelToken& cancel, const ProgressCallback& progress) {
    Detection d;
    d.cancelled = cancel.isCancelled();
    d.warnings << QStringLiteral("Detection not implemented yet.");
    if (progress) progress(DetectStage::Done, QStringLiteral("Done"));
    return d;
}

QStringList ollamaModels(const QString&, QString* error) {
    if (error) *error = QStringLiteral("Not implemented yet.");
    return {};
}

int runDetectJsonCli(const QStringList&) { return 2; }

}  // namespace aa
