#include "ColorButton.h"

#include "Dialogs.h"
#include "Icons.h"

#include <QColorDialog>
#include <QEvent>
#include <QGridLayout>
#include <QMenu>
#include <QWidgetAction>

namespace aa::ui {

QList<QColor> ColorButton::presets() {
    return {QColor(0xe5, 0x39, 0x35), QColor(0xfb, 0x8c, 0x00), QColor(0xfd, 0xd8, 0x35), QColor(0x43, 0xa0, 0x47),
            QColor(0x00, 0xac, 0xc1), QColor(0x1e, 0x88, 0xe5), QColor(0x5e, 0x35, 0xb1), QColor(0xd8, 0x1b, 0x60),
            QColor(0x00, 0x00, 0x00), QColor(0x37, 0x47, 0x4f), QColor(0x78, 0x90, 0x9c), QColor(0xb0, 0xbe, 0xc5),
            QColor(0xff, 0xff, 0xff), QColor(0x6d, 0x4c, 0x41), QColor(0x8b, 0xc3, 0x4a), QColor(0xff, 0x70, 0x43)};
}

ColorButton::ColorButton(const QString& title, QWidget* parent) : ColorButton(title, Options{}, parent) {}

ColorButton::ColorButton(const QString& title, const Options& options, QWidget* parent)
    : QToolButton(parent), title_(title), options_(options) {
    setToolTip(title);
    setPopupMode(QToolButton::InstantPopup);
    setAutoRaise(!options.showName);
    setIconSize(QSize(16, 16));

    menu_ = new QMenu(this);
    auto* grid = new QWidget(menu_);
    auto* layout = new QGridLayout(grid);
    layout->setContentsMargins(8, 8, 8, 4);
    layout->setSpacing(4);
    const QList<QColor> colors = presets();
    for (int i = 0; i < colors.size(); ++i) {
        auto* swatch = new QToolButton(grid);
        swatch->setAutoRaise(true);
        swatch->setIcon(swatchIcon(colors[i]));
        swatch->setIconSize(QSize(18, 18));
        swatch->setToolTip(colors[i].name());
        swatch->setFixedSize(30, 30);
        const QColor c = colors[i];
        connect(swatch, &QToolButton::clicked, this, [this, c] {
            menu_->close();
            pick(c);
        });
        layout->addWidget(swatch, i / 8, i % 8);
    }
    auto* gridAction = new QWidgetAction(menu_);
    gridAction->setDefaultWidget(grid);
    menu_->addAction(gridAction);
    menu_->addSeparator();
    if (options.allowNone) {
        menu_->addAction(swatchIcon(QColor(0, 0, 0, 0)), QStringLiteral("None"), this,
                         [this] { pick(QColor(0, 0, 0, 0)); });
    }
    menu_->addAction(aa::ui::icon(Icon::Settings), QStringLiteral("Custom color..."), this, [this] {
        // Window-modal: an application-modal color dialog would block a capture (Dialogs.h).
        const QColor c = pickColor(window(), color_.alpha() == 0 ? QColor(color_.rgb()) : color_, title_,
                                   options_.allowAlpha ? QColorDialog::ShowAlphaChannel
                                                       : QColorDialog::ColorDialogOptions());
        if (c.isValid()) pick(c);
    });
    setMenu(menu_);
    setColor(Qt::black);
}

void ColorButton::setColor(const QColor& color) {
    color_ = color;
    updateLook();
}

void ColorButton::pick(const QColor& color) {
    QColor c = color;
    if (!options_.allowAlpha && c.alpha() != 0) c.setAlpha(255);
    setColor(c);
    emit colorPicked(c);
}

void ColorButton::updateLook() {
    setIcon(swatchIcon(color_));
    if (options_.showName) {
        setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        setText(color_.alpha() == 0 ? QStringLiteral("None")
                                    : color_.name(color_.alpha() < 255 ? QColor::HexArgb : QColor::HexRgb));
    } else {
        setToolButtonStyle(Qt::ToolButtonIconOnly);
    }
}

void ColorButton::changeEvent(QEvent* event) {
    QToolButton::changeEvent(event);
    // The swatch border follows the theme.
    if (event->type() == QEvent::PaletteChange) setIcon(swatchIcon(color_));
}

}  // namespace aa::ui
