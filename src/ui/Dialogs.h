#pragma once
// Modal dialogs that block only the window they belong to, never the whole application.
//
// QDialog::exec() without an explicit modality, and the static helpers (QMessageBox::warning(),
// QFileDialog::getSaveFileName(), QColorDialog::getColor(), ...) are application-modal: while one
// is open, Qt drops every mouse and keyboard event sent to any other window. A capture started
// with the hotkey then shows a frozen overlay that only Esc can leave, and new editors cannot be
// used (bug reported by the user on 2026-11-12, docs/PLAN.md §3.14).
//
// Use these helpers instead of the static Qt ones. Each runs its dialog Qt::WindowModal: it blocks
// `parent`'s window (and that window's own parents) only. `parent` must not be null. A window
// that has no parent window to block (the tray) passes an invisible owner widget, see
// TrayApp::dialogOwner().

#include <QColor>
#include <QColorDialog>
#include <QString>

class QDialog;
class QWidget;

namespace aa::ui {

// Sets Qt::WindowModal on `dialog`, then runs dialog.exec(). Returns the exec() result.
int execWindowModal(QDialog& dialog);

// Warning message box with an OK button.
void showWarning(QWidget* parent, const QString& title, const QString& text);

// Same results as QColorDialog::getColor(): an invalid QColor when cancelled.
QColor pickColor(QWidget* parent, const QColor& initial, const QString& title,
                 QColorDialog::ColorDialogOptions options = {});

// Same results as the QFileDialog static functions: an empty string when cancelled.
// `path` may name a file (pre-selected) or a folder. `selectedFilter`, when given, holds the
// filter to pre-select and receives the filter the user chose.
QString pickExistingDirectory(QWidget* parent, const QString& caption, const QString& dir);
QString pickOpenFileName(QWidget* parent, const QString& caption, const QString& path, const QString& filter);
QString pickSaveFileName(QWidget* parent, const QString& caption, const QString& path, const QString& filter,
                         QString* selectedFilter = nullptr);

}  // namespace aa::ui
