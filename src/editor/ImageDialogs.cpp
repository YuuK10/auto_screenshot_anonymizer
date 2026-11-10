#include "ImageDialogs.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QPainter>
#include <QPixmap>
#include <QSpinBox>
#include <QToolButton>

namespace aa::editor {

namespace {

QIcon swatch(const QColor& color) {
    QPixmap pm(16, 16);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.fillRect(QRect(0, 0, 16, 16), QBrush(Qt::lightGray, Qt::Dense4Pattern));
    p.fillRect(QRect(0, 0, 16, 16), color);
    p.setPen(Qt::darkGray);
    p.drawRect(0, 0, 15, 15);
    return QIcon(pm);
}

QSpinBox* spin(int min, int max, int value, const QString& suffix = {}) {
    auto* s = new QSpinBox;
    s->setRange(min, max);
    s->setValue(value);
    s->setSuffix(suffix);
    return s;
}

QDialogButtonBox* okCancel(QDialog* dlg) {
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(box, &QDialogButtonBox::accepted, dlg, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, dlg, &QDialog::reject);
    return box;
}

}  // namespace

ScaleDialog::ScaleDialog(const QSize& current, QWidget* parent) : QDialog(parent), current_(current) {
    setWindowTitle(QStringLiteral("Scale image"));
    percent_ = spin(1, 1000, 100, QStringLiteral(" %"));
    width_ = spin(1, 32000, current.width(), QStringLiteral(" px"));
    height_ = spin(1, 32000, current.height(), QStringLiteral(" px"));
    lock_ = new QCheckBox(QStringLiteral("Keep aspect ratio"));
    lock_->setChecked(true);
    auto* form = new QFormLayout(this);
    form->addRow(QStringLiteral("Percent:"), percent_);
    form->addRow(QStringLiteral("Width:"), width_);
    form->addRow(QStringLiteral("Height:"), height_);
    form->addRow(lock_);
    form->addRow(okCancel(this));
    connect(percent_, &QSpinBox::valueChanged, this, [this] { fromPercent(); });
    connect(width_, &QSpinBox::valueChanged, this, [this] { fromWidth(); });
    connect(height_, &QSpinBox::valueChanged, this, [this] { fromHeight(); });
}

QSize ScaleDialog::result() const { return QSize(width_->value(), height_->value()); }

void ScaleDialog::fromPercent() {
    if (updating_) return;
    updating_ = true;
    const double f = percent_->value() / 100.0;
    width_->setValue(std::max(1, qRound(current_.width() * f)));
    height_->setValue(std::max(1, qRound(current_.height() * f)));
    updating_ = false;
}

void ScaleDialog::fromWidth() {
    if (updating_) return;
    updating_ = true;
    const double f = double(width_->value()) / current_.width();
    if (lock_->isChecked()) height_->setValue(std::max(1, qRound(current_.height() * f)));
    percent_->setValue(qRound(f * 100));
    updating_ = false;
}

void ScaleDialog::fromHeight() {
    if (updating_) return;
    updating_ = true;
    const double f = double(height_->value()) / current_.height();
    if (lock_->isChecked()) width_->setValue(std::max(1, qRound(current_.width() * f)));
    percent_->setValue(qRound(f * 100));
    updating_ = false;
}

ExpandDialog::ExpandDialog(const QColor& color, QWidget* parent) : QDialog(parent), color_(color) {
    setWindowTitle(QStringLiteral("Expand canvas"));
    top_ = spin(0, 10000, 20, QStringLiteral(" px"));
    right_ = spin(0, 10000, 20, QStringLiteral(" px"));
    bottom_ = spin(0, 10000, 20, QStringLiteral(" px"));
    left_ = spin(0, 10000, 20, QStringLiteral(" px"));
    colorButton_ = new QToolButton;
    colorButton_->setIcon(swatch(color_));
    connect(colorButton_, &QToolButton::clicked, this, [this] {
        const QColor c = QColorDialog::getColor(color_, this, QStringLiteral("Margin color"),
                                                QColorDialog::ShowAlphaChannel);
        if (c.isValid()) {
            color_ = c;
            colorButton_->setIcon(swatch(color_));
        }
    });
    auto* form = new QFormLayout(this);
    form->addRow(QStringLiteral("Top:"), top_);
    form->addRow(QStringLiteral("Right:"), right_);
    form->addRow(QStringLiteral("Bottom:"), bottom_);
    form->addRow(QStringLiteral("Left:"), left_);
    form->addRow(QStringLiteral("Color:"), colorButton_);
    form->addRow(okCancel(this));
}

QMargins ExpandDialog::margins() const {
    return QMargins(left_->value(), top_->value(), right_->value(), bottom_->value());
}

}  // namespace aa::editor
