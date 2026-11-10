// M0 stub of EditorApi.h: shows the image in a plain window. Agent B replaces this file.
#include "EditorApi.h"

#include <QLabel>
#include <QPixmap>
#include <QScrollArea>

namespace aa {

namespace {
int g_open = 0;
AnalysisHandler g_handler;
}  // namespace

void openEditor(const QImage& image, const EditorOptions& options) {
    auto* area = new QScrollArea;
    area->setAttribute(Qt::WA_DeleteOnClose);
    auto* label = new QLabel;
    label->setPixmap(QPixmap::fromImage(image));
    area->setWidget(label);
    area->setWindowTitle(QStringLiteral("AutoAnonymizer editor (stub) %1").arg(options.title));
    area->resize(qMin(image.width() + 40, 1400), qMin(image.height() + 40, 900));
    ++g_open;
    QObject::connect(area, &QObject::destroyed, [] { --g_open; });
    area->show();
}

int openEditorCount() { return g_open; }

void setAnalysisHandler(const AnalysisHandler& handler) { g_handler = handler; }

}  // namespace aa
