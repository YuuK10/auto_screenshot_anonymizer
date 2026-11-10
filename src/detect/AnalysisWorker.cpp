#include "AnalysisWorker.h"

#include <QThread>

#include <exception>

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
          token_(std::move(token)) {}

    // Read only after the thread has finished.
    const Detection& result() const { return result_; }
    quint64 generation() const { return generation_; }

signals:
    void progressed(int stage, const QString& message);

protected:
    void run() override {
        const ProgressCallback progress = [this](DetectStage stage, const QString& message) {
            emit progressed(static_cast<int>(stage), message);
        };
        try {
            result_ = fn_(image_, options_, token_, progress);
        } catch (const std::exception& e) {
            result_ = Detection{};
            result_.error = QStringLiteral("Analysis failed: %1").arg(QString::fromLocal8Bit(e.what()));
        } catch (...) {
            result_ = Detection{};
            result_.error = QStringLiteral("Analysis failed: unknown error.");
        }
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
};

}  // namespace detail

AnalysisWorker::AnalysisWorker(DetectFunction detectFn, QObject* parent)
    : QObject(parent), detect_(std::move(detectFn)) {
    if (!detect_) {
        detect_ = [](const QImage& image, const DetectOptions& options, const CancelToken& cancel,
                     const ProgressCallback& progress) { return detect(image, options, cancel, progress); };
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
    auto* t = new detail::DetectThread(detect_, image, generation, options, token_);
    thread_ = t;
    // Context object = this: the connections are removed automatically if the worker dies first.
    connect(t, &detail::DetectThread::progressed, this, [this](int stage, const QString& message) {
        if (onProgress_) onProgress_(static_cast<DetectStage>(stage), message);
    });
    connect(t, &QThread::finished, this, [this, t] { threadFinished(t); });
    t->start();
    return true;
}

void AnalysisWorker::cancel() {
    if (isRunning()) token_.cancel();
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
