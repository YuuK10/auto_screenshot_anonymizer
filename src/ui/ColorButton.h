#pragma once
// Color picker button: shows the current color as a swatch (optionally with a text) and opens a
// drop-down with preset colors, an optional "None" (transparent) entry and "Custom color...".

#include <QColor>
#include <QToolButton>

class QMenu;

namespace aa::ui {

class ColorButton : public QToolButton {
    Q_OBJECT
public:
    struct Options {
        bool allowNone = false;   // offers "None" (alpha 0)
        bool allowAlpha = true;   // the custom color dialog shows the alpha channel
        bool showName = false;    // text = color name (#rrggbb) next to the swatch
    };

    explicit ColorButton(const QString& title, QWidget* parent = nullptr);
    ColorButton(const QString& title, const Options& options, QWidget* parent = nullptr);

    QColor color() const { return color_; }
    // Sets the color without emitting colorPicked.
    void setColor(const QColor& color);

    // Preset colors of the drop-down.
    static QList<QColor> presets();

signals:
    // The user picked a color (preset, None or custom).
    void colorPicked(const QColor& color);

protected:
    void changeEvent(QEvent* event) override;

private:
    void pick(const QColor& color);
    void updateLook();

    QString title_;
    Options options_;
    QColor color_;
    QMenu* menu_ = nullptr;
};

}  // namespace aa::ui
