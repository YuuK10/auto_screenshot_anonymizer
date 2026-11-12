// Analysis integration tests (M4): AnalysisWorker + the AnalysisHandler built by
// makeAnalysisHandler, driven through a fake IEditorDocument and a fake detect function.
#include "AnalysisController.h"
#include "AnalysisWorker.h"

#include <QPainter>
#include <QSemaphore>
#include <QTest>
#include <QThread>

#include <atomic>
#include <memory>

using namespace aa;

namespace {

struct AddCall {
    QVector<RedactionSpec> specs;
    QString undoText;
};

// Records every call; shared so a test can inspect it after the document is deleted.
struct DocLog {
    QVector<AddCall> adds;
    QStringList statuses;
    bool progressRunning = false;
    QString progressText;
    QStringList progressTexts;  // every text passed to setAnalysisProgress, in order
};

class FakeDocument : public IEditorDocument {
public:
    explicit FakeDocument(std::shared_ptr<DocLog> log, QSize size = QSize(200, 100))
        : log_(std::move(log)), image_(size, QImage::Format_ARGB32) {
        image_.fill(Qt::white);
    }
    QImage baseImage() const override { return image_; }
    QImage& image() { return image_; }
    quint64 baseGeneration() const override { return generation; }
    void addRedactions(const QVector<RedactionSpec>& redactions, const QString& undoText) override {
        log_->adds.push_back({redactions, undoText});
    }
    void setAnalysisProgress(bool running, int, const QString& text) override {
        log_->progressRunning = running;
        log_->progressText = text;
        log_->progressTexts << text;
    }
    void showStatus(const QString& message, int) override { log_->statuses << message; }
    QWidget* window() override { return nullptr; }

    quint64 generation = 1;

private:
    std::shared_ptr<DocLog> log_;
    QImage image_;
};

Box makeBox(double x0, double y0, double x1, double y1, const QString& category = QStringLiteral("email")) {
    Box b;
    b.x0 = x0;
    b.y0 = y0;
    b.x1 = x1;
    b.y1 = y1;
    b.category = category;
    b.text = QStringLiteral("secret");
    b.source = QStringLiteral("rules");
    b.reason = QStringLiteral("test");
    return b;
}

// Fake pipeline controlled by the test: optionally blocks until released or cancelled.
struct FakeDetect {
    std::atomic_int calls{0};
    QSemaphore release;
    bool block = false;
    Detection result;
    bool emitPartial = false;  // deliver `partialResult` before blocking (OCR + rules stage done)
    Detection partialResult;

    DetectFunction fn() {
        return [this](const QImage&, const DetectOptions&, const CancelToken& token,
                      const ProgressCallback& progress, const PartialResultCallback& partial) {
            ++calls;
            if (progress) progress(DetectStage::Ocr, QStringLiteral("Reading text (OCR)..."));
            if (emitPartial && partial) partial(partialResult);
            if (block) {
                while (!release.tryAcquire(1, 10)) {
                    if (token.isCancelled()) {
                        // A stage update arriving after the cancel request.
                        if (progress) progress(DetectStage::Ai, QStringLiteral("Asking the AI model..."));
                        Detection d = result;
                        d.cancelled = true;
                        return d;
                    }
                }
            }
            return result;
        };
    }
};

bool g_tightBoxes = true;  // AppSettings::tightBoxes returned by testSettings()

AppSettings testSettings() {
    AppSettings s;
    s.tightBoxes = g_tightBoxes;
    s.padding = 4;
    s.pixelSize = 10;
    s.redactionStyle = RedactionStyle::SolidBox;
    s.boxColor = Qt::red;
    return s;
}

struct Harness {
    FakeDetect detect;
    int askCount = 0;
    int informCount = 0;
    QString lastAskText;
    bool askAnswer = false;
    AnalysisHandler handler;

    Harness() {
        AnalysisDeps deps;
        deps.detect = detect.fn();
        deps.loadSettings = testSettings;
        deps.ask = [this](QWidget*, const QString&, const QString& text, const QString&, const QString&) {
            ++askCount;
            lastAskText = text;
            return askAnswer;
        };
        deps.inform = [this](QWidget*, const QString&, const QString&) { ++informCount; };
        handler = makeAnalysisHandler(deps);
    }
};

// Lets queued signals from finished threads arrive.
void settle(int ms = 100) {
    QTest::qWait(ms);
}

}  // namespace

class TestAnalysis : public QObject {
    Q_OBJECT
private slots:
    void workerRunsOffGuiThreadAndReportsOnGuiThread();
    void workerIgnoresSecondStart();
    void workerDestroyedWhileRunningIsSafe();
    void resultsAddedOnce();
    void secondStartWhileRunningIsIgnored();
    void noResultsShowsStatus();
    void generationChangeDiscards();
    void generationChangeRerunsOnYes();
    void cancelStopsWithoutAdding();
    void closingDuringRunIsSafe();
    void errorFallbackAddsRulesResults();
    void errorCancelAddsNothing();
    void errorWithoutBoxesOnlyInforms();
    void cancellingTextNotOverwritten();
    void shutdownAllStopsRunningThreads();
    void tightPaddingStopsBeforeOtherText();
    void earlyRulesResultsShownBeforeAi();
    void earlyResultsAiBoxUnderRuleBoxNotAddedTwice();
    void earlyResultsCancelKeepsThem();
    void earlyResultsThenAiErrorOnlyInforms();
    void earlyResultsSkippedWhenImageChanged();
    void earlyResultsIgnoredAfterCancel();
};

void TestAnalysis::workerRunsOffGuiThreadAndReportsOnGuiThread() {
    QThread* gui = QThread::currentThread();
    std::atomic<QThread*> detectThread{nullptr};
    AnalysisWorker worker([&](const QImage&, const DetectOptions&, const CancelToken&, const ProgressCallback& p,
                              const PartialResultCallback& partial) {
        detectThread = QThread::currentThread();
        p(DetectStage::Rules, QStringLiteral("rules"));
        Detection d;
        d.boxes << makeBox(1, 1, 5, 5);
        partial(d);
        d.boxes << makeBox(20, 1, 25, 5);
        return d;
    });
    QThread* progressThread = nullptr;
    QThread* finishedThread = nullptr;
    int finishedCount = 0;
    quint64 gotGeneration = 0;
    QThread* partialThread = nullptr;
    int partialCount = 0;
    quint64 partialGeneration = 0;
    worker.setProgressHandler([&](DetectStage, const QString&) { progressThread = QThread::currentThread(); });
    worker.setPartialHandler([&](const Detection& d, quint64 g) {
        partialThread = QThread::currentThread();
        ++partialCount;
        partialGeneration = g;
        QCOMPARE(d.boxes.size(), 1);
        QCOMPARE(finishedCount, 0);  // partial result always before the final one
    });
    worker.setFinishedHandler([&](const Detection& d, quint64 g) {
        finishedThread = QThread::currentThread();
        ++finishedCount;
        gotGeneration = g;
        QCOMPARE(d.boxes.size(), 2);
    });
    QImage img(10, 10, QImage::Format_ARGB32);
    img.fill(Qt::black);
    QVERIFY(worker.start(img, 42, DetectOptions{}));
    QTRY_COMPARE(finishedCount, 1);
    QVERIFY(detectThread.load() != gui);
    QCOMPARE(progressThread, gui);
    QCOMPARE(finishedThread, gui);
    QCOMPARE(gotGeneration, quint64(42));
    QCOMPARE(partialCount, 1);
    QCOMPARE(partialThread, gui);
    QCOMPARE(partialGeneration, quint64(42));
    QVERIFY(!worker.isRunning());
}

void TestAnalysis::workerIgnoresSecondStart() {
    FakeDetect fake;
    fake.block = true;
    AnalysisWorker worker(fake.fn());
    int finishedCount = 0;
    worker.setFinishedHandler([&](const Detection&, quint64) { ++finishedCount; });
    QImage img(10, 10, QImage::Format_ARGB32);
    QVERIFY(worker.start(img, 1, DetectOptions{}));
    QVERIFY(!worker.start(img, 1, DetectOptions{}));
    fake.release.release();
    QTRY_COMPARE(finishedCount, 1);
    settle();
    QCOMPARE(fake.calls.load(), 1);
    QCOMPARE(finishedCount, 1);
}

void TestAnalysis::workerDestroyedWhileRunningIsSafe() {
    auto fake = std::make_shared<FakeDetect>();
    fake->block = true;
    int finishedCount = 0;
    CancelToken token;
    {
        AnalysisWorker worker(fake->fn());
        worker.setFinishedHandler([&](const Detection&, quint64) { ++finishedCount; });
        QVERIFY(worker.start(QImage(10, 10, QImage::Format_ARGB32), 1, DetectOptions{}));
        token = worker.token();
    }
    QVERIFY(token.isCancelled());
    settle(200);
    QCOMPARE(finishedCount, 0);
}

void TestAnalysis::resultsAddedOnce() {
    Harness h;
    h.detect.result.boxes << makeBox(10, 10, 50, 20) << makeBox(100, 40, 150, 60, QStringLiteral("ip"));
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    QVERIFY(log->progressRunning);
    QTRY_COMPARE(log->adds.size(), 1);
    settle();
    QCOMPARE(log->adds.size(), 1);
    QCOMPARE(h.detect.calls.load(), 1);
    QVERIFY(!log->progressRunning);

    const AddCall& add = log->adds.first();
    QCOMPARE(add.undoText, QStringLiteral("AI analysis (2 regions)"));
    QCOMPARE(add.specs.size(), 2);
    // Padded by 4 and clamped to the 200 x 100 image.
    QCOMPARE(add.specs[0].rect, QRect(QPoint(6, 6), QPoint(53, 23)));
    QCOMPARE(add.specs[0].style, RedactionStyle::SolidBox);
    QCOMPARE(add.specs[0].pixelSize, 10);
    QCOMPARE(add.specs[0].color, QColor(Qt::red));
    QCOMPARE(add.specs[0].category, QStringLiteral("email"));
    QCOMPARE(add.specs[0].source, QStringLiteral("rules"));
    QCOMPARE(add.specs[0].text, QStringLiteral("secret"));
    QCOMPARE(add.specs[0].reason, QStringLiteral("test"));
    QCOMPARE(log->statuses.last(), QStringLiteral("2 sensitive regions found"));
    QCOMPARE(h.askCount, 0);
    h.handler.closing(&doc);
}

void TestAnalysis::secondStartWhileRunningIsIgnored() {
    Harness h;
    h.detect.block = true;
    h.detect.result.boxes << makeBox(10, 10, 50, 20);
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    h.handler.start(&doc);
    h.detect.release.release();
    QTRY_COMPARE(log->adds.size(), 1);
    settle();
    QCOMPARE(h.detect.calls.load(), 1);
    QCOMPARE(log->adds.size(), 1);
    h.handler.closing(&doc);
}

void TestAnalysis::noResultsShowsStatus() {
    Harness h;
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    QTRY_VERIFY(!log->progressRunning);
    QTRY_VERIFY(!log->statuses.isEmpty());
    QCOMPARE(log->adds.size(), 0);
    QCOMPARE(log->statuses.last(), QStringLiteral("No sensitive information detected"));
    h.handler.closing(&doc);
}

void TestAnalysis::generationChangeDiscards() {
    Harness h;
    h.detect.block = true;
    h.detect.result.boxes << makeBox(10, 10, 50, 20);
    h.askAnswer = false;
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    doc.generation = 2;  // e.g. the user cropped the image
    h.detect.release.release();
    QTRY_COMPARE(h.askCount, 1);
    settle();
    QCOMPARE(h.lastAskText, QStringLiteral("The image changed during the analysis. Run it again?"));
    QCOMPARE(log->adds.size(), 0);
    QCOMPARE(h.detect.calls.load(), 1);
    QVERIFY(!log->progressRunning);
    h.handler.closing(&doc);
}

void TestAnalysis::generationChangeRerunsOnYes() {
    Harness h;
    h.detect.block = true;
    h.detect.result.boxes << makeBox(10, 10, 50, 20);
    h.askAnswer = true;
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    doc.generation = 2;
    h.detect.release.release();
    QTRY_COMPARE(h.askCount, 1);
    QTRY_COMPARE(h.detect.calls.load(), 2);  // re-run started on the new image
    h.detect.release.release();
    QTRY_COMPARE(log->adds.size(), 1);
    settle();
    QCOMPARE(log->adds.size(), 1);
    QCOMPARE(h.askCount, 1);
    h.handler.closing(&doc);
}

void TestAnalysis::cancelStopsWithoutAdding() {
    Harness h;
    h.detect.block = true;
    h.detect.result.boxes << makeBox(10, 10, 50, 20);
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    QVERIFY(log->progressRunning);
    h.handler.cancel(&doc);
    QTRY_VERIFY(!log->progressRunning);
    settle();
    QCOMPARE(log->adds.size(), 0);
    QCOMPARE(h.askCount, 0);
    QCOMPARE(log->statuses.last(), QStringLiteral("Analysis cancelled."));

    // A new analysis can start after the cancelled one.
    h.detect.block = false;
    h.handler.start(&doc);
    QTRY_COMPARE(log->adds.size(), 1);
    h.handler.closing(&doc);
}

void TestAnalysis::closingDuringRunIsSafe() {
    Harness h;
    h.detect.block = true;
    h.detect.result.boxes << makeBox(10, 10, 50, 20);
    auto log = std::make_shared<DocLog>();
    auto* doc = new FakeDocument(log);
    h.handler.start(doc);
    h.handler.closing(doc);
    delete doc;  // the window is gone: the handler must never touch it again
    h.detect.release.release();
    settle(300);
    QCOMPARE(log->adds.size(), 0);
    QCOMPARE(h.askCount, 0);
    QVERIFY(log->progressRunning);  // last state set before closing, never touched after
    QCOMPARE(h.detect.calls.load(), 1);

    // cancel / closing on an unknown document are no-ops.
    h.handler.cancel(doc);
    h.handler.closing(doc);
}

void TestAnalysis::errorFallbackAddsRulesResults() {
    Harness h;
    h.detect.result.error = QStringLiteral("Ollama is not reachable at http://localhost:11434.");
    h.detect.result.boxes << makeBox(10, 10, 50, 20);
    h.askAnswer = true;
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    QTRY_COMPARE(log->adds.size(), 1);
    settle();
    QCOMPARE(h.askCount, 1);
    QVERIFY(h.lastAskText.startsWith(QStringLiteral("Ollama is not reachable")));
    QCOMPARE(log->adds.first().undoText, QStringLiteral("AI analysis (1 regions)"));
    QCOMPARE(h.detect.calls.load(), 1);  // no re-run
    h.handler.closing(&doc);
}

void TestAnalysis::errorCancelAddsNothing() {
    Harness h;
    h.detect.result.error = QStringLiteral("Model gemma4:e4b is not installed.");
    h.detect.result.boxes << makeBox(10, 10, 50, 20);
    h.detect.result.warnings << QStringLiteral("ignored");
    h.askAnswer = false;
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    QTRY_COMPARE(h.askCount, 1);
    settle();
    QCOMPARE(log->adds.size(), 0);
    QVERIFY(!log->progressRunning);
    h.handler.closing(&doc);
}

void TestAnalysis::errorWithoutBoxesOnlyInforms() {
    Harness h;
    h.detect.result.error = QStringLiteral("OCR models could not be loaded.");
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    QTRY_COMPARE(h.informCount, 1);
    settle();
    QCOMPARE(h.askCount, 0);
    QCOMPARE(log->adds.size(), 0);
    QVERIFY(!log->progressRunning);
    h.handler.closing(&doc);
}

void TestAnalysis::cancellingTextNotOverwritten() {
    Harness h;
    h.detect.block = true;
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    settle();  // let the first stage update arrive
    h.handler.cancel(&doc);
    QCOMPARE(log->progressText, QStringLiteral("Cancelling..."));
    QTRY_VERIFY(!log->progressRunning);
    const qsizetype i = log->progressTexts.indexOf(QStringLiteral("Cancelling..."));
    QVERIFY(i >= 0);
    QCOMPARE(log->progressTexts.size(), i + 2);  // only the final "hide" call follows
    QVERIFY(!log->progressTexts.contains(QStringLiteral("Asking the AI model...")));
    h.handler.closing(&doc);
}

void TestAnalysis::shutdownAllStopsRunningThreads() {
    FakeDetect fake;
    fake.block = true;
    AnalysisWorker worker(fake.fn());
    QVERIFY(worker.start(QImage(10, 10, QImage::Format_ARGB32), 1, DetectOptions{}));
    QTRY_COMPARE(fake.calls.load(), 1);
    QVERIFY(AnalysisWorker::shutdownAll(3000));
    QVERIFY(worker.token().isCancelled());
    settle();
    QVERIFY(!worker.isRunning());
}

// Tight boxes: the padding stops before neighbouring ink; without tight boxes the padding is the
// plain clamped padding of the Python pipeline.
void TestAnalysis::tightPaddingStopsBeforeOtherText() {
    for (const bool tight : {true, false}) {
        g_tightBoxes = tight;
        Harness h;
        h.detect.result.boxes << makeBox(62, 30, 90, 40);
        auto log = std::make_shared<DocLog>();
        FakeDocument doc(log);
        doc.image().fill(Qt::white);
        {
            QPainter p(&doc.image());
            p.fillRect(QRect(50, 30, 11, 10), Qt::black);  // label glyph ending at x = 60
            p.fillRect(QRect(62, 30, 28, 10), Qt::black);  // the redacted value
            p.fillRect(QRect(60, 42, 40, 6), Qt::black);   // next line, two blank rows below
        }
        h.handler.start(&doc);
        QTRY_COMPARE(log->adds.size(), 1);
        const QRect r = log->adds.first().specs.first().rect;
        if (tight) QCOMPARE(r, QRect(QPoint(61, 26), QPoint(93, 41)));
        else QCOMPARE(r, QRect(QPoint(58, 26), QPoint(93, 43)));
        h.handler.closing(&doc);
    }
    g_tightBoxes = true;
}

// OCR + rules results while the AI runs (docs/PLAN.md §3.22).
void TestAnalysis::earlyRulesResultsShownBeforeAi() {
    Harness h;
    h.detect.block = true;
    h.detect.emitPartial = true;
    h.detect.partialResult.boxes << makeBox(10, 10, 50, 20);
    Box ai = makeBox(100, 40, 150, 60, QStringLiteral("ip"));
    ai.source = QStringLiteral("ai");
    h.detect.result.boxes << makeBox(10, 10, 50, 20) << ai;
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);

    // The rule box appears while the AI stage is still running.
    QTRY_COMPARE(log->adds.size(), 1);
    QVERIFY(log->progressRunning);
    QCOMPARE(log->adds[0].undoText, QStringLiteral("OCR + rules (1 regions)"));
    QCOMPARE(log->adds[0].specs.size(), 1);
    QCOMPARE(log->adds[0].specs[0].rect, QRect(QPoint(6, 6), QPoint(53, 23)));
    QCOMPARE(log->statuses.last(), QStringLiteral("1 region found by OCR + rules. Waiting for the AI..."));

    // The AI answer adds only its own box, in a second undo step.
    h.detect.release.release();
    QTRY_VERIFY(!log->progressRunning);
    settle();
    QCOMPARE(log->adds.size(), 2);
    QCOMPARE(log->adds[1].undoText, QStringLiteral("AI analysis (1 regions)"));
    QCOMPARE(log->adds[1].specs.size(), 1);
    QCOMPARE(log->adds[1].specs[0].source, QStringLiteral("ai"));
    QCOMPARE(log->adds[1].specs[0].rect, QRect(QPoint(96, 36), QPoint(153, 63)));
    QCOMPARE(log->statuses.last(), QStringLiteral("The AI found 1 more region (2 in total)"));
    QCOMPARE(h.askCount, 0);
    h.handler.closing(&doc);
}

void TestAnalysis::earlyResultsAiBoxUnderRuleBoxNotAddedTwice() {
    Harness h;
    h.detect.emitPartial = true;
    h.detect.partialResult.boxes << makeBox(10, 10, 50, 20);
    Box ai = makeBox(20, 12, 40, 18);  // same value, found again by the AI
    ai.source = QStringLiteral("ai");
    h.detect.result.boxes << makeBox(10, 10, 50, 20) << ai;
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    QTRY_VERIFY(!log->progressRunning);
    settle();
    QCOMPARE(log->adds.size(), 1);
    QCOMPARE(log->statuses.last(), QStringLiteral("The AI found nothing more (1 regions from OCR + rules)"));
    h.handler.closing(&doc);
}

void TestAnalysis::earlyResultsCancelKeepsThem() {
    Harness h;
    h.detect.block = true;
    h.detect.emitPartial = true;
    h.detect.partialResult.boxes << makeBox(10, 10, 50, 20);
    h.detect.result.boxes << makeBox(10, 10, 50, 20) << makeBox(100, 40, 150, 60);
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    QTRY_COMPARE(log->adds.size(), 1);
    h.handler.cancel(&doc);
    QTRY_VERIFY(!log->progressRunning);
    settle();
    QCOMPARE(log->adds.size(), 1);
    QCOMPARE(log->statuses.last(), QStringLiteral("Analysis cancelled. The 1 OCR + rules regions were kept."));
    h.handler.closing(&doc);
}

void TestAnalysis::earlyResultsThenAiErrorOnlyInforms() {
    Harness h;
    h.detect.emitPartial = true;
    h.detect.partialResult.boxes << makeBox(10, 10, 50, 20);
    h.detect.result.boxes << makeBox(10, 10, 50, 20);
    h.detect.result.error = QStringLiteral("Ollama is not reachable at http://localhost:11434.");
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    QTRY_COMPARE(h.informCount, 1);
    settle();
    QCOMPARE(h.askCount, 0);  // no fallback question: the rule boxes are already there
    QCOMPARE(log->adds.size(), 1);
    QCOMPARE(log->adds[0].undoText, QStringLiteral("OCR + rules (1 regions)"));
    QVERIFY(!log->progressRunning);
    h.handler.closing(&doc);
}

void TestAnalysis::earlyResultsSkippedWhenImageChanged() {
    Harness h;
    h.detect.block = true;
    h.detect.emitPartial = true;
    h.detect.partialResult.boxes << makeBox(10, 10, 50, 20);
    h.detect.result.boxes << makeBox(10, 10, 50, 20);
    h.askAnswer = false;
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    doc.generation = 2;  // cropped before the partial result arrives
    settle();
    QCOMPARE(log->adds.size(), 0);
    h.detect.release.release();
    QTRY_COMPARE(h.askCount, 1);
    settle();
    QCOMPARE(h.lastAskText, QStringLiteral("The image changed during the analysis. Run it again?"));
    QCOMPARE(log->adds.size(), 0);
    h.handler.closing(&doc);
}

void TestAnalysis::earlyResultsIgnoredAfterCancel() {
    Harness h;
    h.detect.block = true;
    h.detect.emitPartial = true;
    h.detect.partialResult.boxes << makeBox(10, 10, 50, 20);
    auto log = std::make_shared<DocLog>();
    FakeDocument doc(log);
    h.handler.start(&doc);
    h.handler.cancel(&doc);  // before the queued partial result is delivered
    QTRY_VERIFY(!log->progressRunning);
    settle();
    QCOMPARE(log->adds.size(), 0);
    QCOMPARE(log->statuses.last(), QStringLiteral("Analysis cancelled."));
    h.handler.closing(&doc);
}

QTEST_MAIN(TestAnalysis)
#include "test_analysis.moc"
