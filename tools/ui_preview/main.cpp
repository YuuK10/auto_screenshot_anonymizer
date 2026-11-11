// Dev tool: renders the editor and the settings dialog in light and dark mode to PNG files, so
// the look can be reviewed without clicking through the tray app (which is single-instance).
//
//   build/default/bin/ui_preview.exe <image> <output folder>

#include "AppSettings.h"
#include "ColorButton.h"
#include "EditorApi.h"
#include "EditorWindow.h"
#include "SettingsDialog.h"
#include "Theme.h"

#include <QApplication>
#include <QDir>
#include <QGraphicsItem>
#include <QLineEdit>
#include <QMenu>
#include <QTabWidget>
#include <QThread>
#include <QToolButton>

#include <cstdio>

using namespace aa::editor;
using aa::AppSettings;
using aa::CustomRule;

namespace {

void settle() {
    for (int i = 0; i < 6; ++i) {
        QCoreApplication::processEvents();
        QThread::msleep(25);
    }
}

void popupAndGrab(QToolButton* button, const QString& path) {
    QMenu* menu = button->menu();
    if (!menu) return;
    menu->popup(button->mapToGlobal(QPoint(0, button->height())));
    settle();
    menu->grab().save(path);
    menu->hide();
    settle();
}

}  // namespace

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    if (argc < 3) {
        std::fprintf(stderr, "usage: ui_preview <image> <output folder>\n");
        return 2;
    }
    aa::ui::installTheme(app);
    aa::setAnalysisHandler({[](aa::IEditorDocument*) {}, {}, {}});  // enables the Analyze button

    const QImage image(QString::fromLocal8Bit(argv[1]));
    if (image.isNull()) {
        std::fprintf(stderr, "cannot read %s\n", argv[1]);
        return 1;
    }
    QDir out(QString::fromLocal8Bit(argv[2]));
    out.mkpath(QStringLiteral("."));

    AppSettings settings = AppSettings::defaults();
    settings.customRules = {CustomRule{QStringLiteral("ACME-\\d+"), QStringLiteral("other"), 0}};

    auto save = [&out](QWidget* w, const QString& name) {
        settle();
        w->grab().save(out.filePath(name + QStringLiteral(".png")));
    };

    for (bool dark : {false, true}) {
        aa::ui::setDarkMode(dark);
        const QString sfx = dark ? QStringLiteral("-dark") : QStringLiteral("-light");

        auto* win = new EditorWindow(image, {}, settings);
        win->resize(1180, 760);
        win->show();
        settle();

        ItemState frame;
        frame.kind = ItemKind::Frame;
        frame.rect = QRectF(30, 30, 260, 80);
        frame.props = win->toolProps(Tool::Frame);
        win->addItem(frame);
        ItemState arrow;
        arrow.kind = ItemKind::Arrow;
        arrow.line = QLineF(420, 230, 300, 120);
        arrow.props = win->toolProps(Tool::Arrow);
        win->addItem(arrow);
        ItemState redaction;
        redaction.kind = ItemKind::Redaction;
        redaction.rect = QRectF(image.width() * 0.45, image.height() * 0.4, 220, 40);
        redaction.props = win->toolProps(Tool::Redaction);
        QGraphicsItem* redactionItem = win->addItem(redaction);

        save(win, QStringLiteral("editor-select") + sfx);
        win->setTool(Tool::Text);
        save(win, QStringLiteral("editor-text") + sfx);
        win->setTool(Tool::Arrow);
        save(win, QStringLiteral("editor-arrow") + sfx);
        win->setTool(Tool::Crop);
        save(win, QStringLiteral("editor-crop") + sfx);
        win->setTool(Tool::Select);
        redactionItem->setSelected(true);
        save(win, QStringLiteral("editor-redaction-selected") + sfx);
        redactionItem->setSelected(false);

        for (QToolButton* b : win->findChildren<QToolButton*>()) {
            if (b->property("aaPrimary").toBool()) popupAndGrab(b, out.filePath(QStringLiteral("menu-analyze") + sfx + QStringLiteral(".png")));
        }
        win->setTool(Tool::Frame);
        settle();
        for (aa::ui::ColorButton* c : win->findChildren<aa::ui::ColorButton*>()) {
            if (c->isVisible()) {
                popupAndGrab(c, out.filePath(QStringLiteral("menu-color") + sfx + QStringLiteral(".png")));
                break;
            }
        }
        win->setTool(Tool::Select);
        win->resize(640, 460);
        save(win, QStringLiteral("editor-narrow") + sfx);
        win->close();
        settle();

        aa::settings::SettingsDialog dialog(settings, nullptr, false);
        if (auto* input = dialog.findChild<QLineEdit*>(QStringLiteral("ruleTestInput")))
            input->setText(QStringLiteral("Ticket ACME-1234 for bob"));
        dialog.resize(660, 640);
        dialog.show();
        if (auto* tabs = dialog.findChild<QTabWidget*>()) {
            for (int i = 0; i < tabs->count(); ++i) {
                tabs->setCurrentIndex(i);
                save(&dialog, QStringLiteral("settings-%1%2").arg(tabs->tabText(i).toLower(), sfx));
            }
        }
        dialog.hide();
        settle();
    }
    std::printf("previews written to %s\n", qPrintable(QDir::toNativeSeparators(out.absolutePath())));
    return 0;
}
