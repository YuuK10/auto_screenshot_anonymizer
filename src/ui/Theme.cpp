#include "Theme.h"

#include "AppStyle.h"

#include <QApplication>
#include <QFont>
#include <QFontDatabase>
#include <QPalette>
#include <QStyleFactory>
#include <QStyleHints>
#include <QWidget>

namespace aa::ui {

namespace {

Tokens g_tokens = makeTokens(false);
const char* const kTextRole = "aaTextRole";

QColor alpha(QColor c, int a) {
    c.setAlpha(a);
    return c;
}

QPalette makePalette(const Tokens& t) {
    QPalette p;
    auto both = [&p](QPalette::ColorRole role, const QColor& c) {
        p.setColor(QPalette::Active, role, c);
        p.setColor(QPalette::Inactive, role, c);
    };
    both(QPalette::Window, t.window);
    both(QPalette::WindowText, t.text);
    both(QPalette::Base, t.surface);
    both(QPalette::AlternateBase, t.hover);
    both(QPalette::ToolTipBase, t.raised);
    both(QPalette::ToolTipText, t.text);
    both(QPalette::PlaceholderText, t.muted);
    both(QPalette::Text, t.text);
    both(QPalette::Button, t.raised);
    both(QPalette::ButtonText, t.text);
    both(QPalette::BrightText, t.onAccent);
    both(QPalette::Highlight, t.accentFill);
    both(QPalette::HighlightedText, t.onAccent);
    both(QPalette::Link, t.accent);
    both(QPalette::LinkVisited, t.accent);
    both(QPalette::Accent, t.accentFill);
    // Fusion derives bevels and frames from these.
    both(QPalette::Light, t.dark ? t.hover : QColor(Qt::white));
    both(QPalette::Midlight, t.hover);
    both(QPalette::Mid, t.border);
    both(QPalette::Dark, t.borderStrong);
    both(QPalette::Shadow, t.dark ? QColor(0, 0, 0) : t.borderStrong);

    // Disabled group: same surfaces, muted text.
    for (int r = 0; r < QPalette::NColorRoles; ++r) {
        const auto role = static_cast<QPalette::ColorRole>(r);
        p.setColor(QPalette::Disabled, role, p.color(QPalette::Active, role));
    }
    const QColor disabledText = alpha(t.muted, t.dark ? 150 : 170);
    for (QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText,
                                     QPalette::PlaceholderText, QPalette::HighlightedText})
        p.setColor(QPalette::Disabled, role, disabledText);
    p.setColor(QPalette::Disabled, QPalette::Base, t.window);
    p.setColor(QPalette::Disabled, QPalette::Button, t.window);
    p.setColor(QPalette::Disabled, QPalette::Highlight, t.border);
    return p;
}

}  // namespace

Tokens makeTokens(bool dark) {
    Tokens t;
    t.dark = dark;
    if (dark) {
        t.canvas = QColor(0x15, 0x1b, 0x1f);
        t.window = QColor(0x1f, 0x27, 0x2c);
        t.surface = QColor(0x18, 0x1f, 0x23);
        t.raised = QColor(0x29, 0x33, 0x39);
        t.hover = QColor(0x31, 0x3d, 0x44);
        t.pressed = QColor(0x3a, 0x48, 0x50);
        t.border = QColor(0x36, 0x43, 0x4a);
        t.borderStrong = QColor(0x5a, 0x6b, 0x74);
        t.text = QColor(0xe2, 0xe8, 0xeb);
        t.muted = QColor(0x90, 0xa1, 0xa9);
        t.accent = QColor(0x5c, 0xab, 0xf2);
        t.accentSoft = alpha(QColor(0x5c, 0xab, 0xf2), 46);
        t.accentFill = QColor(0x26, 0x78, 0xcc);
        t.accentFillHover = QColor(0x31, 0x86, 0xdb);
        t.onAccent = QColor(Qt::white);
        t.danger = QColor(0xf2, 0x7b, 0x7b);
        t.dangerSoft = alpha(QColor(0xf2, 0x7b, 0x7b), 60);
        t.match = QColor(0xf2, 0xc9, 0x4c);
        t.onMatch = QColor(0x1b, 0x24, 0x29);
    } else {
        t.canvas = QColor(0xd3, 0xdb, 0xe0);
        t.window = QColor(0xf1, 0xf4, 0xf6);
        t.surface = QColor(Qt::white);
        t.raised = QColor(Qt::white);
        t.hover = QColor(0xe2, 0xe8, 0xec);
        t.pressed = QColor(0xd2, 0xdb, 0xe1);
        t.border = QColor(0xc8, 0xd2, 0xd8);
        t.borderStrong = QColor(0x8f, 0xa0, 0xa9);
        t.text = QColor(0x1b, 0x24, 0x29);
        t.muted = QColor(0x58, 0x69, 0x72);
        t.accent = QColor(0x17, 0x6c, 0xc4);
        t.accentSoft = alpha(QColor(0x17, 0x6c, 0xc4), 34);
        t.accentFill = QColor(0x17, 0x6c, 0xc4);
        t.accentFillHover = QColor(0x12, 0x5e, 0xad);
        t.onAccent = QColor(Qt::white);
        t.danger = QColor(0xc6, 0x28, 0x28);
        t.dangerSoft = alpha(QColor(0xc6, 0x28, 0x28), 40);
        t.match = QColor(0xff, 0xe0, 0x66);
        t.onMatch = QColor(0x1b, 0x24, 0x29);
    }
    return t;
}

const Tokens& tokens() { return g_tokens; }

namespace {

QColor roleColor(TextRole role) {
    switch (role) {
    case TextRole::Muted: return g_tokens.muted;
    case TextRole::Danger: return g_tokens.danger;
    case TextRole::Normal: break;
    }
    return g_tokens.text;
}

void applyTextRole(QWidget* w) {
    const QVariant v = w->property(kTextRole);
    if (!v.isValid()) return;
    QPalette p = w->palette();
    const QColor c = roleColor(static_cast<TextRole>(v.toInt()));
    p.setColor(QPalette::WindowText, c);
    p.setColor(QPalette::Text, c);
    w->setPalette(p);
}

void applyScheme(bool dark) {
    g_tokens = makeTokens(dark);
    QApplication::setPalette(makePalette(g_tokens));
    for (QWidget* w : QApplication::allWidgets()) {
        applyTextRole(w);
        w->update();  // icons are painted live from the tokens
    }
}

bool systemIsDark() {
    return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark;
}

}  // namespace

void installTheme(QApplication& app) {
    QFont font = QApplication::font();
    const QString variable = QStringLiteral("Segoe UI Variable Text");
    font.setFamily(QFontDatabase::hasFamily(variable) ? variable : QStringLiteral("Segoe UI"));
    font.setPointSizeF(9.0);
    QApplication::setFont(font);

    QApplication::setStyle(new AppStyle(QStyleFactory::create(QStringLiteral("Fusion"))));
    applyScheme(systemIsDark());
    QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, &app,
                     [](Qt::ColorScheme scheme) { applyScheme(scheme == Qt::ColorScheme::Dark); });
}

void setDarkMode(bool dark) { applyScheme(dark); }

void setTextRole(QWidget* widget, TextRole role) {
    if (!widget) return;
    widget->setProperty(kTextRole, static_cast<int>(role));
    applyTextRole(widget);
}

}  // namespace aa::ui
