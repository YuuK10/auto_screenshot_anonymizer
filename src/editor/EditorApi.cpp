// Implementation of the public editor API (src/common/EditorApi.h).
#include "EditorApi.h"

#include "AppSettings.h"
#include "EditorWindow.h"

namespace aa {

namespace {
AnalysisHandler g_handler;
}  // namespace

namespace editor {
const AnalysisHandler& analysisHandler() { return g_handler; }
}  // namespace editor

void openEditor(const QImage& image, const EditorOptions& options) {
    if (image.isNull()) return;
    auto* window = new editor::EditorWindow(image, options, AppSettings::load());
    window->show();
    window->raise();
    window->activateWindow();
}

int openEditorCount() { return editor::EditorWindow::openCount(); }

void setAnalysisHandler(const AnalysisHandler& handler) { g_handler = handler; }

}  // namespace aa
