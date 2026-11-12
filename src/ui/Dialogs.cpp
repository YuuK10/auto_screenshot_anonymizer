#include "Dialogs.h"

#include <QFileDialog>
#include <QMessageBox>
#include <QPointer>

namespace aa::ui {
namespace {

// Heap dialogs with a guard: if the parent window is destroyed while the nested event loop runs,
// it deletes the dialog with it, and the caller must not touch (or delete) it again.
template <class Dialog>
struct Guarded {
    Dialog* dialog;
    QPointer<Dialog> guard;
    explicit Guarded(Dialog* d) : dialog(d), guard(d) {}
    ~Guarded() { delete guard.data(); }
    Guarded(const Guarded&) = delete;
    Guarded& operator=(const Guarded&) = delete;
};

QString runFileDialog(QFileDialog* raw, QString* selectedFilter) {
    Guarded<QFileDialog> g(raw);
    if (selectedFilter && !selectedFilter->isEmpty()) g.dialog->selectNameFilter(*selectedFilter);
    const int result = execWindowModal(*g.dialog);
    if (!g.guard || result != QDialog::Accepted) return {};
    if (selectedFilter) *selectedFilter = g.dialog->selectedNameFilter();
    return g.dialog->selectedFiles().value(0);
}

}  // namespace

int execWindowModal(QDialog& dialog) {
    // exec() keeps a modality set beforehand; without one it would pick Qt::ApplicationModal.
    dialog.setWindowModality(Qt::WindowModal);
    return dialog.exec();
}

void showWarning(QWidget* parent, const QString& title, const QString& text) {
    Guarded<QMessageBox> g(new QMessageBox(QMessageBox::Warning, title, text, QMessageBox::Ok, parent));
    execWindowModal(*g.dialog);
}

QColor pickColor(QWidget* parent, const QColor& initial, const QString& title,
                 QColorDialog::ColorDialogOptions options) {
    Guarded<QColorDialog> g(new QColorDialog(parent));
    if (!title.isEmpty()) g.dialog->setWindowTitle(title);
    g.dialog->setOptions(options);
    g.dialog->setCurrentColor(initial);
    const int result = execWindowModal(*g.dialog);
    if (!g.guard || result != QDialog::Accepted) return {};
    return g.dialog->selectedColor();
}

QString pickExistingDirectory(QWidget* parent, const QString& caption, const QString& dir) {
    auto* dialog = new QFileDialog(parent, caption, dir);
    dialog->setFileMode(QFileDialog::Directory);
    dialog->setOption(QFileDialog::ShowDirsOnly, true);
    return runFileDialog(dialog, nullptr);
}

QString pickOpenFileName(QWidget* parent, const QString& caption, const QString& path, const QString& filter) {
    auto* dialog = new QFileDialog(parent, caption, path, filter);
    dialog->setAcceptMode(QFileDialog::AcceptOpen);
    dialog->setFileMode(QFileDialog::ExistingFile);
    return runFileDialog(dialog, nullptr);
}

QString pickSaveFileName(QWidget* parent, const QString& caption, const QString& path, const QString& filter,
                         QString* selectedFilter) {
    auto* dialog = new QFileDialog(parent, caption, path, filter);
    dialog->setAcceptMode(QFileDialog::AcceptSave);
    dialog->setFileMode(QFileDialog::AnyFile);
    return runFileDialog(dialog, selectedFilter);
}

}  // namespace aa::ui
