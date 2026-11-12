#pragma once
// Application settings: every key, its type and its default value.
// Stored with QSettings (INI) in %APPDATA%\AutoAnonymizer\settings.ini.
// FROZEN CONTRACT (M0): only the orchestrator changes this file.

#include "Models.h"

#include <QColor>
#include <QString>
#include <QStringList>
#include <QVector>

namespace aa {

// Sensitive categories, same list and order as python/auto_anonymizer/config.py.
const QStringList& sensitiveCategories();

enum class DetectionMode { Ollama, OcrRulesOnly };

// A user-defined regex rule (settings, Detection tab). Same semantics as python rules.RULES:
// `group` is the capture group to redact, 0 = whole match.
struct CustomRule {
    QString pattern;
    QString category = QStringLiteral("other");
    int group = 0;
};

struct AppSettings {
    // --- General
    bool startWithWindows = false;
    bool closeEditorAfterCopyOrSave = false;
    bool autoAnalyzeAfterCapture = false;
    bool firstRunDone = false;  // first-run tray balloon shown

    // --- Hotkeys (QKeySequence portable text, e.g. "Print", "Ctrl+Print", "Shift+Print")
    QString hotkeyRegion = QStringLiteral("Print");
    QString hotkeyFullScreen = QStringLiteral("Ctrl+Print");
    QString hotkeyAllMonitors = QStringLiteral("Shift+Print");

    // --- Capture
    bool showMagnifier = true;
    // Arrow keys move the mouse cursor by one pixel (capture overlay: one screen pixel; editor
    // drawing tools: one image pixel) for precise placement. Shift+arrow moves 10 pixels.
    bool arrowKeysMoveCursor = true;

    // --- Output
    QString saveFolder;  // default: <Pictures>/AutoAnonymizer (set by defaults())
    QString filenamePattern = QStringLiteral("{yyyy}-{MM}-{dd}_{HH}-{mm}-{ss}");
    QString defaultFormat = QStringLiteral("png");  // png | jpg
    int jpgQuality = 90;                             // 1..100

    // --- Editor defaults
    QColor strokeColor = QColor(QStringLiteral("#e53935"));
    QColor fillColor = QColor(QStringLiteral("#e53935"));
    int lineWidth = 3;
    QString fontFamily = QStringLiteral("Segoe UI");
    int fontSize = 14;
    RedactionStyle redactionStyle = RedactionStyle::Pixelate;
    // Magnifier loupe near the cursor while a drawing tool (shapes, pen, redaction, crop) is
    // active in the editor.
    bool editorMagnifier = true;

    // --- Detection (defaults = python/auto_anonymizer/config.py)
    DetectionMode detectionMode = DetectionMode::Ollama;
    QString ollamaHost = QStringLiteral("http://localhost:11434");
    QString ollamaModel = QStringLiteral("gemma4:e4b");
    bool think = true;
    int timeoutSec = 600;
    int maxSide = 1600;                  // longest side of the image sent to the AI
    QStringList enabledCategories;       // default: all sensitiveCategories()
    int padding = 4;                     // extra pixels around each detected box
    // Fit each detected box to the text pixels of the image (ink snapping) and stop the
    // padding before other text. false = the Python pipeline's boxes, unchanged.
    bool tightBoxes = true;
    // Detect values wrapped over several lines (a Bearer token cut by the window width): rules
    // and AI results continue across stacked OCR lines. false = Python parity.
    bool wrappedValues = true;
    int pixelSize = 12;                  // pixelate block size (>= 2)
    QColor boxColor = Qt::black;         // solid box color
    QVector<CustomRule> customRules;

    // Default values (fills the fields that depend on the system, e.g. saveFolder).
    static AppSettings defaults();
    // Load from the INI file; missing keys keep their default.
    static AppSettings load();
    void save() const;
    // Path of the INI file.
    static QString filePath();
};

}  // namespace aa
