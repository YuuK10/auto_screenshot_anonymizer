#pragma once
// Dialogs of the image operations: Scale and Expand canvas.

#include <QColor>
#include <QDialog>
#include <QMargins>
#include <QSize>

class QCheckBox;
class QSpinBox;
class QToolButton;

namespace aa::editor {

class ScaleDialog : public QDialog {
public:
    ScaleDialog(const QSize& current, QWidget* parent = nullptr);
    QSize result() const;

private:
    void fromPercent();
    void fromWidth();
    void fromHeight();

    QSize current_;
    QSpinBox* percent_;
    QSpinBox* width_;
    QSpinBox* height_;
    QCheckBox* lock_;
    bool updating_ = false;
};

class ExpandDialog : public QDialog {
public:
    ExpandDialog(const QColor& color, QWidget* parent = nullptr);
    QMargins margins() const;
    QColor color() const { return color_; }

private:
    QSpinBox* top_;
    QSpinBox* right_;
    QSpinBox* bottom_;
    QSpinBox* left_;
    QToolButton* colorButton_;
    QColor color_;
};

}  // namespace aa::editor
