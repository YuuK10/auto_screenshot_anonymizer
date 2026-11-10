#pragma once
// Analysis integration (M4, agent D): implements the editor's AnalysisHandler on top of the
// detection pipeline. See docs/PLAN.md §3.11, §3.12 and §7 M4.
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
};

// Builds a handler with its own state (one analysis at a time per document).
AnalysisHandler makeAnalysisHandler(AnalysisDeps deps = {});

// setAnalysisHandler(makeAnalysisHandler()) with the real pipeline, settings and dialogs.
void installAnalysisHandler();

}  // namespace aa
