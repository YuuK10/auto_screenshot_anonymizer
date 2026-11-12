// Detection pipeline (python detect.detect) and the hidden test CLI.
#include "DetectInternal.h"
#include "OcrEngine.h"
#include "OllamaClient.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

#include <cstdio>
#include <memory>

#include <windows.h>

namespace aa {

using namespace detail;

Detection detect(const QImage& image, const DetectOptions& options, const CancelToken& cancel,
                 const ProgressCallback& progress, const PartialResultCallback& partial) {
    Detection d;
    const int W = image.width(), H = image.height();
    auto report = [&](DetectStage stage, const QString& msg) {
        if (progress) progress(stage, msg);
    };
    QVector<Box> boxes;
    auto finish = [&]() {
        d.boxes = filterByCategories(normalizeBoxes(boxes), options.enabledCategories);
        if (d.cancelled) report(DetectStage::Done, QStringLiteral("Cancelled"));
        else report(DetectStage::Done, d.error.isEmpty() ? QStringLiteral("Done: %1 items found").arg(d.boxes.size())
                                                         : d.error);
        return d;
    };
    if (image.isNull()) {
        d.error = QStringLiteral("The image is empty.");
        return finish();
    }

    if (options.useOcr) {
        if (cancel.isCancelled()) {
            d.cancelled = true;
            return finish();
        }
        report(DetectStage::Ocr, QStringLiteral("Running OCR..."));
        QString err;
        bool ocrCancelled = false;
        if (!runOcr(image, &d.lines, &err, &cancel, &ocrCancelled)) {
            if (ocrCancelled) d.cancelled = true;
            else d.error = err;
            return finish();
        }
        report(DetectStage::Ocr, QStringLiteral("%1 text lines found.").arg(d.lines.size()));
    }

    // Tight boxes: created after the OCR stage (the refiner keeps pointers to d.lines).
    std::unique_ptr<InkRefiner> refiner;
    if (options.tightBoxes) refiner = std::make_unique<InkRefiner>(image, d.lines);

    if (options.useRules && !d.lines.isEmpty()) {
        if (cancel.isCancelled()) {
            d.cancelled = true;
            return finish();
        }
        report(DetectStage::Rules, QStringLiteral("Applying rules..."));
        const Rules rules(options.customRules);
        d.warnings << rules.warnings();
        boxes += runRules(d.lines, rules, refiner.get(), options.wrappedValues);
        report(DetectStage::Rules, QStringLiteral("%1 items matched by rules.").arg(boxes.size()));
    }

    if (options.useAi) {
        if (cancel.isCancelled()) {
            d.cancelled = true;
            return finish();
        }
        // Show the OCR + rules results while the model works (docs/PLAN.md §3.22). Same
        // normalization and category filter as finish(), which keeps these boxes first.
        if (partial && options.useOcr) {
            Detection p;
            p.lines = d.lines;
            p.warnings = d.warnings;
            p.boxes = filterByCategories(normalizeBoxes(boxes), options.enabledCategories);
            partial(p);
        }
        OllamaRequest req;
        req.host = options.host;
        req.model = options.model;
        req.think = options.think;
        req.timeoutSec = options.timeoutSec;
        req.prompt = buildPrompt(options.useOcr ? &d.lines : nullptr, options.enabledCategories, options.wrappedValues);
        req.schemaJson = buildSchemaJson(options.useOcr, options.wrappedValues);
        req.imagePngBase64 = imagePngBase64(image, options.maxSide);
        const QString asking = QStringLiteral("Asking %1 (thinking %2)...")
                                   .arg(options.model, options.think ? QStringLiteral("on") : QStringLiteral("off"));
        report(DetectStage::Ai, asking);

        QJsonObject data;
        bool parsed = false;
        for (int attempt = 0; attempt < 2 && !parsed; ++attempt) {
            const OllamaResult res = ollamaChat(req, cancel, [&](int thinkingChars, int contentChars) {
                if (contentChars > 0) report(DetectStage::Ai, QStringLiteral("Receiving the answer..."));
                else if (thinkingChars > 0) report(DetectStage::Ai, QStringLiteral("Thinking..."));
            });
            d.thinking = res.thinking;
            d.raw = res.content;
            if (res.cancelled) {
                d.cancelled = true;
                return finish();
            }
            if (!res.error.isEmpty()) {
                d.error = res.error;
                return finish();
            }
            QString err;
            parsed = parseJson(res.content, &data, &err);
            if (!parsed) d.warnings << QStringLiteral("Invalid JSON from model (attempt %1): %2").arg(attempt + 1).arg(err);
        }
        if (!parsed) {
            d.warnings << QStringLiteral("AI answer unusable; continuing with OCR rules only.");
            data = QJsonObject();
        }
        const int aiCount = mapModelAnswer(data, d.lines, W, H, boxes, refiner.get(), options.wrappedValues);
        report(DetectStage::Ai, QStringLiteral("AI flagged %1 items.").arg(aiCount));
    }
    return finish();
}

namespace {

void writeStdout(const QByteArray& data) {
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    if (h == nullptr || h == INVALID_HANDLE_VALUE) {
        // GUI subsystem started from a console without redirection: use the parent console.
        if (AttachConsole(ATTACH_PARENT_PROCESS)) h = GetStdHandle(STD_OUTPUT_HANDLE);
    }
    if (h == nullptr || h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    qsizetype off = 0;
    while (off < data.size()) {
        if (!WriteFile(h, data.constData() + off, DWORD(data.size() - off), &written, nullptr) || written == 0) break;
        off += written;
    }
}

}  // namespace

int runDetectJsonCli(const QStringList& args) {
    QString imagePath;
    DetectOptions options = detectOptionsFrom(AppSettings::load());
    bool usage = false;
    for (const QString& a : args) {
        if (a == QLatin1String("--no-ai")) options.useAi = false;
        else if (a == QLatin1String("--no-rules")) options.useRules = false;
        else if (a == QLatin1String("--no-ocr")) options.useOcr = false;
        else if (a == QLatin1String("--no-tight")) options.tightBoxes = false;
        else if (a == QLatin1String("--no-wrap")) options.wrappedValues = false;
        else if (a.startsWith(QLatin1String("--")) || !imagePath.isEmpty()) usage = true;
        else imagePath = a;
    }
    QJsonObject out;
    int rc = 0;
    if (usage || imagePath.isEmpty()) {
        out.insert(QStringLiteral("error"),
                   QStringLiteral("Usage: AutoAnonymizer.exe --detect-json <image> [--no-ai] [--no-rules] [--no-ocr] [--no-tight] [--no-wrap]"));
        rc = 2;
    } else {
        const QImage image(imagePath);
        if (image.isNull()) {
            out.insert(QStringLiteral("error"), QStringLiteral("Cannot read the image %1").arg(imagePath));
            rc = 1;
        } else {
            const Detection d = detect(image, options, CancelToken());
            QJsonArray lines, boxes;
            for (const OcrLine& l : d.lines) lines.append(lineToJson(l));
            for (const Box& b : d.boxes) {
                QJsonObject o = boxToJson(b);
                o.remove(QStringLiteral("enabled"));
                boxes.append(o);
            }
            out.insert(QStringLiteral("lines"), lines);
            out.insert(QStringLiteral("boxes"), boxes);
            out.insert(QStringLiteral("warnings"), QJsonArray::fromStringList(d.warnings));
            out.insert(QStringLiteral("error"), d.error);
            rc = d.error.isEmpty() ? 0 : 1;
        }
    }
    if (!out.contains(QStringLiteral("lines"))) {
        out.insert(QStringLiteral("lines"), QJsonArray());
        out.insert(QStringLiteral("boxes"), QJsonArray());
        out.insert(QStringLiteral("warnings"), QJsonArray());
    }
    writeStdout(QJsonDocument(out).toJson(QJsonDocument::Compact) + '\n');
    return rc;
}

}  // namespace aa
