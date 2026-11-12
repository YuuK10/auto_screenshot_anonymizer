#pragma once
// Detection pipeline API (OCR + regex rules + Ollama) and redaction helpers.
// Declared here, implemented by the detect module (src/detect, agent C).
// FROZEN CONTRACT (M0): only the orchestrator changes this file.
//
// Functional spec: python/auto_anonymizer/detect.py, ocr.py, rules.py, redact.py,
// providers/ollama.py. Behaviour must match the Python code (golden tests in tests/golden/).

#include "AppSettings.h"
#include "Models.h"

#include <QImage>
#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>
#include <functional>
#include <memory>

namespace aa {

struct DetectOptions {
    bool useOcr = true;    // false = pure AI boxes (python --no-ocr)
    bool useRules = true;  // false = no regex safety net (python --no-rules)
    bool useAi = true;     // false = OCR + rules only (python --no-ai)
    QString host = QStringLiteral("http://localhost:11434");
    QString model = QStringLiteral("gemma4:e4b");
    bool think = true;
    int timeoutSec = 600;
    int maxSide = 1600;
    // Fit every box to the text pixels of the image (see AppSettings::tightBoxes).
    // false = boxes exactly as the Python pipeline computes them (parity tests, --no-tight).
    bool tightBoxes = true;
    // Values wrapped over several OCR lines (see AppSettings::wrappedValues): rules across
    // stacked lines, "end_line_id" in the AI answer, one box for the first line and one for the
    // other lines. false = the Python pipeline (parity tests, --no-wrap).
    bool wrappedValues = true;
    // Categories kept in the prompt and in the results. Empty = all sensitiveCategories().
    QStringList enabledCategories;
    QVector<CustomRule> customRules;  // appended after the built-in rules
};

// Builds DetectOptions from the user settings (implemented in src/common).
DetectOptions detectOptionsFrom(const AppSettings& settings);

struct Detection {
    QVector<Box> boxes;     // raw boxes, normalized, not padded, not merged (like python detect())
    QVector<OcrLine> lines;
    QString thinking;       // model thinking text, if any
    QString raw;            // raw model answer
    QStringList warnings;   // non-fatal problems (e.g. invalid JSON from the model)
    QString error;          // fatal problem (e.g. Ollama unreachable, model missing); empty = OK
    bool cancelled = false;
};

// Thread-safe cancellation flag, cheap to copy (shared state).
class CancelToken {
public:
    CancelToken() : flag_(std::make_shared<std::atomic_bool>(false)) {}
    void cancel() const { flag_->store(true); }
    bool isCancelled() const { return flag_->load(); }

private:
    std::shared_ptr<std::atomic_bool> flag_;
};

enum class DetectStage { Ocr, Rules, Ai, Done };
// Called from the worker thread. `message` is a short human-readable status line.
using ProgressCallback = std::function<void(DetectStage stage, const QString& message)>;

// Called from the worker thread, at most once per run, when the OCR + rules stage is done and
// the AI stage is about to start (only when options.useAi and the OCR ran), so the caller can
// show those results while the model is still working. `partial` has the OCR lines and the
// rule boxes found so far, in the same form as the final Detection::boxes (normalized,
// filtered by category, not padded, not merged). The final Detection still contains these
// boxes, in the same order, followed by the AI boxes. Added 2026-11-12 (docs/PLAN.md §3.22).
using PartialResultCallback = std::function<void(const Detection& partial)>;

// Runs the full pipeline. Blocking: call it from a worker thread.
// Checks `cancel` between stages and aborts the HTTP request when cancelled.
Detection detect(const QImage& image, const DetectOptions& options, const CancelToken& cancel,
                 const ProgressCallback& progress = {}, const PartialResultCallback& partial = {});

// Loads ONNX Runtime and the OCR sessions (thread-safe, idempotent). Call it once from a
// background thread at app start so the first analysis does not pay the model load time.
// Returns false and sets `error` when the runtime or a model cannot be loaded.
bool warmUpDetector(QString* error = nullptr);

// Pads every box by `padding` (clamped to the image) then merges duplicates
// (python: merge_boxes([b.padded(padding, W, H) for b in boxes])).
QVector<Box> finalizeBoxes(const QVector<Box>& boxes, int padding, int width, int height);

// Tight-box variant (AppSettings::tightBoxes): pads each side of each box by up to `padding`
// pixels but stops a side before it reaches text pixels (ink) that are not already inside the
// box, so the padding never covers a neighbouring line or character; then merges like
// finalizeBoxes(). Boxes are clamped to the image rectangle.
QVector<Box> finalizeBoxes(const QVector<Box>& boxes, int padding, const QImage& image);

// python redact.merge_boxes.
QVector<Box> mergeBoxes(const QVector<Box>& boxes);

// python redact._pixelate, in place. Used by the editor to render pixelate redactions.
void pixelateRect(QImage& image, const QRect& rect, int pixelSize);

// python redact.apply_redaction: returns a copy with every enabled box redacted.
QImage applyRedaction(const QImage& image, const QVector<Box>& boxes, RedactionStyle style,
                      int pixelSize, const QColor& boxColor);

// Ollama: names of the installed models (GET /api/tags). Blocking; empty + error on failure.
QStringList ollamaModels(const QString& host, QString* error = nullptr);

// Hidden test CLI, called by main() when the first argument is "--detect-json":
//   AutoAnonymizer.exe --detect-json <image> [--no-ai] [--no-rules] [--no-ocr] [--no-tight] [--no-wrap]
// Prints {"lines": [...], "boxes": [...], "warnings": [...], "error": "..."} as UTF-8 JSON on
// stdout (line: id, text, x0, y0, x1, y1, words[]; box: x0, y0, x1, y1, category, text,
// source, reason). Uses the settings file for host/model. Returns the process exit code.
int runDetectJsonCli(const QStringList& args);

}  // namespace aa
