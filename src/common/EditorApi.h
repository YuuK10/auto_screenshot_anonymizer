#pragma once
// Editor window API. Declared here, implemented by the editor module (src/editor, agent B).
// The analysis integration (M4, src/editor/analysis, agent D) plugs in through
// IEditorDocument + setAnalysisHandler, so it never needs to touch EditorWindow internals.
// FROZEN CONTRACT (M0): only the orchestrator changes this file.

#include "Models.h"

#include <QImage>
#include <QString>
#include <QVector>

#include <functional>

class QWidget;

namespace aa {

struct EditorOptions {
    QString title;              // window title suffix (e.g. file name); empty = capture time
    bool autoAnalyze = false;   // start the analysis as soon as the window is shown
};

// Opens a new, independent editor window on `image` (several can be open at once).
// The window deletes itself when closed. Editor defaults are read from AppSettings::load().
void openEditor(const QImage& image, const EditorOptions& options = {});

// Number of editor windows currently open (the tray uses it, e.g. on exit).
int openEditorCount();

// Detection backend chosen in one editor window (Analyze drop-down), overriding the settings
// for that window only. Added 2026-11-11 (UI redesign, docs/PLAN.md §3.18).
struct AnalysisChoice {
    bool useSettings = true;    // true: mode and model come from AppSettings
    bool ocrRulesOnly = false;  // when !useSettings: OCR + rules without the AI
    QString model;              // when !useSettings && !ocrRulesOnly: Ollama model name
};

// View of one editor window for the analysis integration. Valid until
// AnalysisHandler::closing is called for it. All methods must be called on the GUI thread.
class IEditorDocument {
public:
    virtual ~IEditorDocument() = default;

    // Base image without annotations, at the current geometry (after crop/scale/expand).
    virtual QImage baseImage() const = 0;
    // Incremented every time the base image geometry or pixels change (crop, scale, expand,
    // and their undo/redo). Lets the analysis detect that its snapshot is outdated.
    virtual quint64 baseGeneration() const = 0;
    // Adds redaction objects in ONE undo macro named `undoText`. Rects in base image pixels.
    virtual void addRedactions(const QVector<RedactionSpec>& redactions, const QString& undoText) = 0;
    // Shows/hides the analysis progress bar with a Cancel button.
    // percent: 0..100, or -1 for an indeterminate (busy) bar. text: stage description.
    virtual void setAnalysisProgress(bool running, int percent, const QString& text) = 0;
    // Temporary message in the status bar.
    virtual void showStatus(const QString& message, int timeoutMs = 5000) = 0;
    // Window to use as parent for dialogs / message boxes.
    virtual QWidget* window() = 0;
    // Backend override chosen in this window; the default keeps the settings.
    virtual AnalysisChoice analysisChoice() const { return {}; }
};

// Set once at startup by the app. The editor calls:
//  - start(doc)   when the user presses Analyze, or on open when EditorOptions::autoAnalyze;
//  - cancel(doc)  when the user presses Cancel on the progress bar;
//  - closing(doc) when the window closes (the handler must stop using `doc`).
// If no handler is set, the Analyze button is disabled.
struct AnalysisHandler {
    std::function<void(IEditorDocument*)> start;
    std::function<void(IEditorDocument*)> cancel;
    std::function<void(IEditorDocument*)> closing;
};
void setAnalysisHandler(const AnalysisHandler& handler);

}  // namespace aa
