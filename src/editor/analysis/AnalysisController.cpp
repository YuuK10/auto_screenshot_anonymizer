#include "AnalysisController.h"

#include "DetectApi.h"

#include <QCoreApplication>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSize>

#include <algorithm>
#include <memory>
#include <unordered_map>

namespace aa {
namespace {

bool messageBoxAsk(QWidget* parent, const QString& title, const QString& text, const QString& acceptText,
                   const QString& rejectText) {
    // Heap box: if the parent editor is destroyed during exec(), it deletes the box with it.
    auto* box = new QMessageBox(QMessageBox::Question, title, text, QMessageBox::NoButton, parent);
    const QPointer<QMessageBox> guard(box);
    QPushButton* accept = box->addButton(acceptText, QMessageBox::AcceptRole);
    box->addButton(rejectText, QMessageBox::RejectRole);
    box->setDefaultButton(accept);
    // Window-modal: blocks this editor only, never a capture or another editor (ui/Dialogs.h).
    box->setWindowModality(Qt::WindowModal);
    box->exec();
    if (!guard) return false;  // the window went away: treat as Cancel
    const bool accepted = box->clickedButton() == accept;
    delete box;
    return accepted;
}

void messageBoxInform(QWidget* parent, const QString& title, const QString& text) {
    auto* box = new QMessageBox(QMessageBox::Warning, title, text, QMessageBox::Ok, parent);
    const QPointer<QMessageBox> guard(box);
    box->setWindowModality(Qt::WindowModal);
    box->exec();
    delete guard.data();
}

// State shared by the three handler functions.
class AnalysisController {
public:
    explicit AnalysisController(AnalysisDeps deps) : deps_(std::move(deps)) {
        if (!deps_.loadSettings) deps_.loadSettings = [] { return AppSettings::load(); };
        if (!deps_.ask) deps_.ask = messageBoxAsk;
        if (!deps_.inform) deps_.inform = messageBoxInform;
    }

    ~AnalysisController() {
        for (auto& [doc, session] : sessions_) dropSession(*session);
    }

    void start(IEditorDocument* doc) {
        if (!doc) return;
        std::shared_ptr<Session>& slot = sessions_[doc];
        if (!slot) {
            slot = std::make_shared<Session>();
            slot->doc = doc;
        }
        Session& s = *slot;
        if (s.worker && s.worker->isRunning()) return;  // one analysis at a time per document

        s.settings = deps_.loadSettings();
        if (const AnalysisChoice choice = doc->analysisChoice(); !choice.useSettings) {
            if (choice.ocrRulesOnly) {
                s.settings.detectionMode = DetectionMode::OcrRulesOnly;
            } else if (!choice.model.isEmpty()) {
                s.settings.detectionMode = DetectionMode::Ollama;
                s.settings.ollamaModel = choice.model;
            }
        }
        const QImage image = doc->baseImage();
        if (image.isNull()) {
            doc->showStatus(QStringLiteral("Nothing to analyze."));
            return;
        }
        s.imageSize = image.size();
        s.image = image;  // implicitly shared: tight padding needs the analyzed pixels

        if (!s.worker) {
            s.worker = new AnalysisWorker(deps_.detect);
            const std::weak_ptr<Session> weak = slot;
            s.worker->setProgressHandler([weak](DetectStage, const QString& message) {
                const auto session = weak.lock();
                if (!session || session->closed || session->cancelling) return;
                session->doc->setAnalysisProgress(true, -1, message);
            });
            s.worker->setPartialHandler([this, weak](const Detection& partial, quint64 generation) {
                if (const auto session = weak.lock(); session && !session->closed)
                    partialReady(session, partial, generation);
            });
            s.worker->setFinishedHandler([this, weak](const Detection& result, quint64 generation) {
                if (const auto session = weak.lock(); session && !session->closed)
                    finished(session, result, generation);
            });
        }
        s.cancelling = false;
        s.early = EarlyResults{};
        doc->setAnalysisProgress(true, -1, QStringLiteral("Analyzing..."));
        s.worker->start(image, doc->baseGeneration(), detectOptionsFrom(s.settings));
    }

    void cancel(IEditorDocument* doc) {
        const auto it = sessions_.find(doc);
        if (it == sessions_.end()) return;
        Session& s = *it->second;
        if (!s.worker || !s.worker->isRunning()) return;
        s.worker->cancel();
        s.cancelling = true;  // later stage updates must not overwrite "Cancelling..."
        // The progress bar stays until the pipeline returns, so no second run can overlap.
        doc->setAnalysisProgress(true, -1, QStringLiteral("Cancelling..."));
    }

    void closing(IEditorDocument* doc) {
        const auto it = sessions_.find(doc);
        if (it == sessions_.end()) return;
        const std::shared_ptr<Session> session = it->second;
        sessions_.erase(it);
        dropSession(*session);
    }

private:
    // OCR + rules results shown before the AI answered (docs/PLAN.md §3.22).
    struct EarlyResults {
        bool shown = false;       // the partial result was applied to the document
        QVector<Box> rawBoxes;    // its raw boxes (they come back again in the final result)
        QVector<QRect> rects;     // rectangles of the redactions added for them
    };

    struct Session {
        IEditorDocument* doc = nullptr;  // never used once `closed` is set
        AnalysisWorker* worker = nullptr;
        bool closed = false;
        bool cancelling = false;  // cancel requested for the running analysis
        AppSettings settings;  // settings of the last started run
        QSize imageSize;       // size of the last snapshot
        QImage image;          // the last snapshot (tight padding stops before other text)
        EarlyResults early;    // OCR + rules results already added during the current run
    };

    static void dropSession(Session& s) {
        s.closed = true;
        s.doc = nullptr;
        s.image = QImage();  // release the snapshot pixels
        if (s.worker) {
            s.worker->cancel();
            // deleteLater: this may run inside the worker's own finished handler.
            s.worker->deleteLater();
            s.worker = nullptr;
        }
    }

    void finished(const std::shared_ptr<Session>& session, const Detection& result, quint64 generation) {
        IEditorDocument* doc = session->doc;
        doc->setAnalysisProgress(false, 0, QString());

        const EarlyResults& early = session->early;
        const int earlyCount = static_cast<int>(early.rects.size());
        if (result.cancelled) {
            doc->showStatus(earlyCount > 0 ? QStringLiteral("Analysis cancelled. The %1 OCR + rules regions were kept.")
                                                 .arg(earlyCount)
                                           : QStringLiteral("Analysis cancelled."));
            return;
        }
        if (!result.error.isEmpty() && early.shown) {
            // The OCR + rules results are already on the image: no fallback question, only
            // the AI error.
            const QString kept =
                earlyCount > 0
                    ? QStringLiteral("The %1 OCR + rules regions stay on the image (Ctrl+Z removes them).").arg(earlyCount)
                    : QStringLiteral("OCR + rules found nothing.");
            doc->showStatus(QStringLiteral("AI analysis failed: %1").arg(result.error), 15000);
            const QPointer<QWidget> window = doc->window();
            deps_.inform(window, QStringLiteral("AI analysis failed"),
                         QStringLiteral("%1\n\n%2").arg(result.error, kept));
            return;
        }
        if (!result.error.isEmpty() && result.boxes.isEmpty()) {
            // Nothing to fall back to: report the error only.
            doc->showStatus(QStringLiteral("Analysis failed: %1").arg(result.error), 15000);
            const QPointer<QWidget> window = doc->window();
            deps_.inform(window, QStringLiteral("Analysis failed"), result.error);
            return;
        }
        if (!result.error.isEmpty()) {
            const QString text =
                QStringLiteral("%1\n\nThe OCR + rules results (%2 regions) are available without the AI.")
                    .arg(result.error)
                    .arg(result.boxes.size());
            const QPointer<QWidget> window = doc->window();
            const bool hadWindow = !window.isNull();
            const bool useFallback = deps_.ask(window, QStringLiteral("Analysis failed"), text,
                                               QStringLiteral("Use OCR + rules results"),
                                               QStringLiteral("Cancel"));
            // The window may have been closed or destroyed while the message box was open.
            if (session->closed || (hadWindow && window.isNull())) return;
            if (!useFallback) {
                doc->showStatus(QStringLiteral("Analysis failed: %1").arg(result.error));
                return;
            }
        }
        applyBoxes(session, result.boxes, generation, result.warnings);
    }

    void applyBoxes(const std::shared_ptr<Session>& session, const QVector<Box>& boxes, quint64 generation,
                    const QStringList& warnings) {
        IEditorDocument* doc = session->doc;
        if (doc->baseGeneration() != generation) {
            const QPointer<QWidget> window = doc->window();
            const bool hadWindow = !window.isNull();
            const bool rerun = deps_.ask(window, QStringLiteral("Analysis"),
                                         QStringLiteral("The image changed during the analysis. Run it again?"),
                                         QStringLiteral("Yes"), QStringLiteral("No"));
            if (session->closed || (hadWindow && window.isNull())) return;
            if (rerun) start(doc);
            else doc->showStatus(QStringLiteral("Analysis results discarded: the image changed."));
            return;
        }

        const EarlyResults& early = session->early;
        if (early.shown) {
            applyAiBoxes(session, boxes, warnings);
            return;
        }
        const QVector<RedactionSpec> specs = toSpecs(*session, boxes);

        QString message;
        if (specs.isEmpty()) {
            message = QStringLiteral("No sensitive information detected");
        } else {
            const int n = static_cast<int>(specs.size());
            doc->addRedactions(specs, QStringLiteral("AI analysis (%1 regions)").arg(n));
            message = n == 1 ? QStringLiteral("1 sensitive region found")
                             : QStringLiteral("%1 sensitive regions found").arg(n);
        }
        if (!warnings.isEmpty()) message += QStringLiteral(" (warning: %1)").arg(warnings.join(QStringLiteral("; ")));
        doc->showStatus(message, warnings.isEmpty() ? 5000 : 10000);
    }

    // Padded + merged redaction specs for `boxes` (only the enabled ones), with the style of the
    // run's settings.
    static QVector<RedactionSpec> toSpecs(const Session& session, const QVector<Box>& boxes) {
        const AppSettings& st = session.settings;
        QVector<Box> enabled;
        for (const Box& b : boxes)
            if (b.enabled) enabled << b;
        const QVector<Box> merged =
            st.tightBoxes ? finalizeBoxes(enabled, st.padding, session.image)
                          : finalizeBoxes(enabled, st.padding, session.imageSize.width(), session.imageSize.height());

        QVector<RedactionSpec> specs;
        for (const Box& b : merged) {
            const QRect rect = b.rect();
            if (rect.isEmpty()) continue;
            RedactionSpec spec;
            spec.rect = rect;
            spec.style = st.redactionStyle;
            spec.pixelSize = std::max(2, st.pixelSize);
            spec.color = st.boxColor;
            spec.category = b.category;
            spec.text = b.text;
            spec.source = b.source;
            spec.reason = b.reason;
            specs << spec;
        }
        return specs;
    }

    static bool sameBox(const Box& a, const Box& b) {
        return a.x0 == b.x0 && a.y0 == b.y0 && a.x1 == b.x1 && a.y1 == b.y1 && a.category == b.category &&
               a.text == b.text && a.source == b.source;
    }

    // OCR + rules results of the running analysis, shown before the AI answers (§3.22). They
    // become normal redaction objects in their own undo macro; the AI boxes follow later.
    void partialReady(const std::shared_ptr<Session>& session, const Detection& partial, quint64 generation) {
        Session& s = *session;
        if (s.cancelling || s.early.shown) return;
        IEditorDocument* doc = s.doc;
        // Outdated snapshot: show nothing now; the final result asks to re-run as before.
        if (doc->baseGeneration() != generation) return;

        const QVector<RedactionSpec> specs = toSpecs(s, partial.boxes);
        s.early.shown = true;
        s.early.rawBoxes = partial.boxes;
        for (const RedactionSpec& spec : specs) s.early.rects << spec.rect;
        const int n = static_cast<int>(specs.size());
        if (n > 0) doc->addRedactions(specs, QStringLiteral("OCR + rules (%1 regions)").arg(n));
        // Stays until the final status replaces it (the AI can take minutes).
        doc->showStatus(n == 0   ? QStringLiteral("OCR + rules found nothing. Waiting for the AI...")
                        : n == 1 ? QStringLiteral("1 region found by OCR + rules. Waiting for the AI...")
                                 : QStringLiteral("%1 regions found by OCR + rules. Waiting for the AI...").arg(n),
                        0);
    }

    // Final result of a run whose OCR + rules boxes were already added: adds only what the AI
    // found on top of them, in a second undo macro.
    void applyAiBoxes(const std::shared_ptr<Session>& session, const QVector<Box>& boxes, const QStringList& warnings) {
        IEditorDocument* doc = session->doc;
        const EarlyResults& early = session->early;
        // Drop the boxes that were already shown (the final result repeats them first).
        QVector<Box> remaining = boxes;
        for (const Box& e : early.rawBoxes) {
            const auto it = std::find_if(remaining.begin(), remaining.end(), [&](const Box& b) { return sameBox(b, e); });
            if (it != remaining.end()) remaining.erase(it);
        }
        // An AI box already covered by an OCR + rules redaction adds nothing.
        QVector<RedactionSpec> specs;
        for (const RedactionSpec& spec : toSpecs(*session, remaining)) {
            const bool covered = std::any_of(early.rects.begin(), early.rects.end(),
                                             [&](const QRect& r) { return r.contains(spec.rect); });
            if (!covered) specs << spec;
        }

        const int earlyCount = static_cast<int>(early.rects.size());
        const int n = static_cast<int>(specs.size());
        QString message;
        if (n > 0) {
            doc->addRedactions(specs, QStringLiteral("AI analysis (%1 regions)").arg(n));
            message = n == 1 ? QStringLiteral("The AI found 1 more region (%1 in total)").arg(earlyCount + n)
                             : QStringLiteral("The AI found %1 more regions (%2 in total)").arg(n).arg(earlyCount + n);
        } else if (earlyCount > 0) {
            message = QStringLiteral("The AI found nothing more (%1 regions from OCR + rules)").arg(earlyCount);
        } else {
            message = QStringLiteral("No sensitive information detected");
        }
        if (!warnings.isEmpty()) message += QStringLiteral(" (warning: %1)").arg(warnings.join(QStringLiteral("; ")));
        doc->showStatus(message, warnings.isEmpty() ? 5000 : 10000);
    }

    AnalysisDeps deps_;
    std::unordered_map<IEditorDocument*, std::shared_ptr<Session>> sessions_;
};

}  // namespace

AnalysisHandler makeAnalysisHandler(AnalysisDeps deps) {
    auto controller = std::make_shared<AnalysisController>(std::move(deps));
    AnalysisHandler h;
    h.start = [controller](IEditorDocument* doc) { controller->start(doc); };
    h.cancel = [controller](IEditorDocument* doc) { controller->cancel(doc); };
    h.closing = [controller](IEditorDocument* doc) { controller->closing(doc); };
    return h;
}

void installAnalysisHandler() {
    setAnalysisHandler(makeAnalysisHandler());
    if (QCoreApplication* app = QCoreApplication::instance()) {
        // On exit: drop the controller (cancels every session) before the statics go away,
        // then stop the detection threads. Connected first, so it runs before the worker hook.
        QObject::connect(app, &QCoreApplication::aboutToQuit, app, [] {
            setAnalysisHandler(AnalysisHandler{});
            AnalysisWorker::shutdownAll();
        });
    }
}

}  // namespace aa
