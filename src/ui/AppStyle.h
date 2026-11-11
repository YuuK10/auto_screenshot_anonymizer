#pragma once
// Application style: Fusion with flat, rounded controls drawn from the theme tokens (Theme.h).
//
// Drawn here instead of with a style sheet because Qt style sheets cannot recolor the arrows of
// spin boxes and combo boxes without image files; this style paints them as theme-colored
// chevrons, on wider buttons, in both light and dark mode.
//
// Widget properties understood by the style:
//  - "aaPrimary" (bool) on a QToolButton: filled accent button (e.g. Analyze).
//  - "aaRail" (bool) on a QToolButton: tool of the editor's tool rail; when checked it gets the
//    viewfinder-corner marker of the app icon.

#include <QProxyStyle>

namespace aa::ui {

class AppStyle : public QProxyStyle {
public:
    explicit AppStyle(QStyle* base);

    void drawPrimitive(PrimitiveElement pe, const QStyleOption* opt, QPainter* p,
                       const QWidget* w) const override;
    void drawControl(ControlElement ce, const QStyleOption* opt, QPainter* p, const QWidget* w) const override;
    void drawComplexControl(ComplexControl cc, const QStyleOptionComplex* opt, QPainter* p,
                            const QWidget* w) const override;
    QRect subControlRect(ComplexControl cc, const QStyleOptionComplex* opt, SubControl sc,
                         const QWidget* w) const override;
    QSize sizeFromContents(ContentsType ct, const QStyleOption* opt, const QSize& size,
                           const QWidget* w) const override;
    int pixelMetric(PixelMetric pm, const QStyleOption* opt, const QWidget* w) const override;
    int styleHint(StyleHint sh, const QStyleOption* opt, const QWidget* w,
                  QStyleHintReturn* ret) const override;
    QIcon standardIcon(StandardPixmap sp, const QStyleOption* opt, const QWidget* w) const override;
    void polish(QWidget* w) override;
    using QProxyStyle::polish;
};

}  // namespace aa::ui
