#pragma once
// Analysis integration (M4, agent D): implements the editor's AnalysisHandler on top of the
// detection pipeline. See docs/PLAN.md §3.11, §3.12 and §7 M4.
// OCR + rules results are added as soon as the pipeline delivers them, before the AI answers;
// the AI boxes follow in a second undo macro (docs/PLAN.md §3.22).
//
// The app calls installAnalysisHandler() once at startup, after the QApplication is created.

#include "AnalysisWorker.h"
#include "AppSettings.h"
#include "EditorApi.h"

#include <QString>

#include <functional>

class QWidget;

namespace aa {

// Injection seams. Every empty member falls back to the real implementation.
struct AnalysisDeps {
    // The detection pipeline. Empty = aa::detect.
    DetectFunction detect;
    // Settings read when an analysis starts. Empty = AppSettings::load.
    std::function<AppSettings()> loadSettings;
    // Modal question with two buttons; returns true when `acceptText` was chosen.
    // Empty = a QMessageBox parented to `parent`.
    std::function<bool(QWidget* parent, const QString& title, const QString& text,
                       const QString& acceptText, const QString& rejectText)>
        ask;
    // Modal error message with an OK button. Empty = a QMessageBox parented to `parent`.
    std::function<void(QWidget* parent, const QString& title, const QString& text)> inform;
};

// Builds a handler with its own state (one analysis at a time per document).
AnalysisHandler makeAnalysisHandler(AnalysisDeps deps = {});

// setAnalysisHandler(makeAnalysisHandler()) with the real pipeline, settings and dialogs.
// On QCoreApplication::aboutToQuit it removes the handler and stops every running analysis
// (AnalysisWorker::shutdownAll). Call it after the QApplication is created.
void installAnalysisHandler();

}  // namespace aa
