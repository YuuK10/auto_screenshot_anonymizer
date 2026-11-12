#include "AnalysisWorker.h"

#include <QCoreApplication>
#include <QDeadlineTimer>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>

#include <exception>
#include <utility>
#include <unordered_set>

namespace aa {
namespace detail {

// The thread object itself lives on the GUI thread; run() executes on the new thread.
// Signals emitted from run() are therefore queued to receivers on the GUI thread.
class DetectThread : public QThread {
    Q_OBJECT
public:
    DetectThread(DetectFunction fn, QImage image, quint64 generation, DetectOptions options,
                 CancelToken token)
        : fn_(std::move(fn)),
          image_(std::move(image)),
          generation_(generation),
          options_(std::move(options)),
          token_(std::move(token)) {
        liveThreads().insert(this);
    }
    ~DetectThread() override { liveThreads().erase(this); }

    // Every DetectThread object not yet deleted. Created and deleted on the GUI thread only.
    static std::unordered_set<DetectThread*>& liveThreads() {
        static std::unordered_set<DetectThread*> threads;
        return threads;
    }

    const CancelToken& token() const { return token_; }

    // Read only after the thread has finished.
    const Detection& result() const { return result_; }
    quint64 generation() const { return generation_; }

    // Partial result stored by run() just before partialReady() is emitted.
    Detection takePartial() {
        QMutexLocker lock(&partialMutex_);
        return std::exchange(partial_, Detection{});
    }

signals:
    void progressed(int stage, const QString& message);
    void partialReady();

protected:
    void run() override {
        const ProgressCallback progress = [this](DetectStage stage, const QString& message) {
            emit progressed(static_cast<int>(stage), message);
        };
        // Passed through a member (not a signal argument) so Detection needs no metatype.
        const PartialResultCallback partial = [this](const Detection& p) {
            {
                QMutexLocker lock(&partialMutex_);
                partial_ = p;
            }
            emit partialReady();
        };
        try {
            result_ = fn_(image_, options_, token_, progress, partial);
        } catch (const std::exception& e) {
            result_ = Detection{};
            result_.error = QStringLiteral("Analysis failed: %1").arg(QString::fromLocal8Bit(e.what()));
        } catch (...) {
            result_ = Detection{};
            result_.error = QStringLiteral("Analysis failed: unknown error.");
        }
        // A cancel that races with completion still marks the run cancelled, so its result is
        // discarded on purpose: once the user pressed Cancel, nothing must be added.
        if (token_.isCancelled()) result_.cancelled = true;
        image_ = QImage();  // release the snapshot early
    }

private:
    DetectFunction fn_;
    QImage image_;
    quint64 generation_;
    DetectOptions options_;
    CancelToken token_;
    Detection result_;
    QMutex partialMutex_;
    Detection partial_;
};

}  // namespace detail

AnalysisWorker::AnalysisWorker(DetectFunction detectFn, QObject* parent)
    : QObject(parent), detect_(std::move(detectFn)) {
    if (!detect_) {
        detect_ = [](const QImage& image, const DetectOptions& options, const CancelToken& cancel,
                     const ProgressCallback& progress, const PartialResultCallback& partial) {
            return detect(image, options, cancel, progress, partial);
        };
    }
}

AnalysisWorker::~AnalysisWorker() {
    if (detail::DetectThread* t = thread_.data()) {
        token_.cancel();
        // Our connections die with us; the thread cleans itself up when detect() returns.
        disconnect(t, nullptr, this, nullptr);
        if (t->isFinished()) {
            t->deleteLater();
        } else {
            connect(t, &QThread::finished, t, &QObject::deleteLater);
        }
    }
}

bool AnalysisWorker::start(const QImage& image, quint64 generation, const DetectOptions& options) {
    if (isRunning()) return false;
    token_ = CancelToken();
    // Once per process: stop every run before the application object and statics go away.
    static bool quitHooked = false;
    if (!quitHooked && QCoreApplication::instance()) {
        quitHooked = true;
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit,
                         QCoreApplication::instance(), [] { AnalysisWorker::shutdownAll(); });
    }
    auto* t = new detail::DetectThread(detect_, image, generation, options, token_);
    thread_ = t;
    // Context object = this: the connections are removed automatically if the worker dies first.
    connect(t, &detail::DetectThread::progressed, this, [this](int stage, const QString& message) {
        if (onProgress_) onProgress_(static_cast<DetectStage>(stage), message);
    });
    connect(t, &detail::DetectThread::partialReady, this, [this, t] {
        const Detection partial = t->takePartial();
        if (thread_ == t && onPartial_) onPartial_(partial, t->generation());
    });
    connect(t, &QThread::finished, this, [this, t] { threadFinished(t); });
    t->start();
    return true;
}

void AnalysisWorker::cancel() {
    if (isRunning()) token_.cancel();
}

bool AnalysisWorker::shutdownAll(int timeoutMs) {
    const auto& threads = detail::DetectThread::liveThreads();
    for (detail::DetectThread* t : threads) t->token().cancel();
    const QDeadlineTimer deadline(timeoutMs);
    bool allFinished = true;
    for (detail::DetectThread* t : threads) allFinished = t->wait(deadline) && allFinished;
    return allFinished;
}

void AnalysisWorker::threadFinished(detail::DetectThread* t) {
    const Detection result = t->result();
    const quint64 generation = t->generation();
    if (thread_ == t) thread_.clear();
    t->deleteLater();
    // The handler may start a new analysis or destroy this worker: call it last.
    if (onFinished_) {
        const FinishedHandler handler = onFinished_;
        handler(result, generation);
    }
}

}  // namespace aa

#include "AnalysisWorker.moc"
