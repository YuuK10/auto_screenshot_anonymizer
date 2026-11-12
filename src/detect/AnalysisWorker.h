#pragma once
// Runs the detection pipeline on a background thread for one editor document (M4, agent D).
//
// The worker lives on the GUI thread. start() takes a snapshot of the base image and the base
// generation, runs the detect function on a dedicated QThread and reports progress and the
// result back on the GUI thread through callbacks. Only one analysis runs at a time: start()
// returns false while a run is in progress.
//
// Destroying the worker while a run is in progress is safe: the run is cancelled, its callbacks
// are never called, and the thread object deletes itself once detect() has returned.

#include "DetectApi.h"

#include <QImage>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

namespace aa {

// Same signature as aa::detect(); the seam used by the tests to inject a fake pipeline.
using DetectFunction = std::function<Detection(const QImage&, const DetectOptions&, const CancelToken&,
                                               const ProgressCallback&, const PartialResultCallback&)>;

namespace detail {
class DetectThread;
}

class AnalysisWorker : public QObject {
public:
    // Called on the GUI thread.
    using ProgressHandler = std::function<void(DetectStage stage, const QString& message)>;
    using FinishedHandler = std::function<void(const Detection& result, quint64 generation)>;
    // OCR + rules results delivered before the AI stage (aa::PartialResultCallback). Always
    // called before the finished handler of the same run, never after it.
    using PartialHandler = std::function<void(const Detection& partial, quint64 generation)>;

    // `detectFn` empty = aa::detect.
    explicit AnalysisWorker(DetectFunction detectFn = {}, QObject* parent = nullptr);
    ~AnalysisWorker() override;

    AnalysisWorker(const AnalysisWorker&) = delete;
    AnalysisWorker& operator=(const AnalysisWorker&) = delete;

    void setProgressHandler(ProgressHandler handler) { onProgress_ = std::move(handler); }
    void setFinishedHandler(FinishedHandler handler) { onFinished_ = std::move(handler); }
    void setPartialHandler(PartialHandler handler) { onPartial_ = std::move(handler); }

    // Starts an analysis of `image` (a snapshot taken at `generation`). Returns false and does
    // nothing when an analysis is already running.
    bool start(const QImage& image, quint64 generation, const DetectOptions& options);
    // Requests cancellation of the running analysis (no-op when idle). The finished handler is
    // still called, with Detection::cancelled set when the pipeline noticed the request.
    void cancel();
    bool isRunning() const { return !thread_.isNull(); }
    // Cancels every analysis still running in the process (all workers, including the threads
    // of destroyed workers) and waits for them, `timeoutMs` in total. Returns true when every
    // detection thread has finished. Called automatically on QCoreApplication::aboutToQuit.
    static bool shutdownAll(int timeoutMs = 3000);
    // Token of the current (or last) run.
    CancelToken token() const { return token_; }

private:
    void threadFinished(detail::DetectThread* thread);

    DetectFunction detect_;
    ProgressHandler onProgress_;
    FinishedHandler onFinished_;
    PartialHandler onPartial_;
    QPointer<detail::DetectThread> thread_;
    CancelToken token_;
};

}  // namespace aa
