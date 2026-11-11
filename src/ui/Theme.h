#pragma once
// Application theme: color tokens for light and dark mode, the matching QPalette, and the
// switch that follows the Windows light/dark setting while the app runs.
//
// Design (docs/PLAN.md §3.18): neutrals are the blue-grey slate of the app icon's pixel block,
// the single accent is the icon's blue. The accent marks only what is active: the current tool,
// keyboard focus, the primary action (Analyze, OK) and checked boxes.

#include <QColor>

class QApplication;
class QWidget;

namespace aa::ui {

struct Tokens {
    bool dark = false;
    QColor canvas;        // area around the image in the editor
    QColor window;        // window and toolbar background
    QColor surface;       // text fields, lists
    QColor raised;        // buttons
    QColor hover;         // hovered button / menu item
    QColor pressed;       // pressed button
    QColor border;        // separators, field borders
    QColor borderStrong;  // check box outlines, swatch borders
    QColor text;          // main text and icons
    QColor muted;         // secondary text, disabled icons
    QColor accent;        // focus rings, active tool icon, links
    QColor accentSoft;    // tinted background of the active tool
    QColor accentFill;    // primary button background (white text on it)
    QColor accentFillHover;
    QColor onAccent;      // text and icons on accentFill
    QColor danger;        // error text, invalid entries
    QColor dangerSoft;    // background of an invalid table cell
    QColor match;         // background of a highlighted match (rule tester)
    QColor onMatch;       // text on `match`
};

// Current tokens (light until installTheme() runs, e.g. in tests).
const Tokens& tokens();
Tokens makeTokens(bool dark);

// Sets the application style (AppStyle over Fusion), font and palette, and re-applies the
// palette when Windows switches between light and dark mode. Call once, after QApplication.
void installTheme(QApplication& app);
// Forces light or dark mode now (dev preview tool; the next Windows switch applies again).
void setDarkMode(bool dark);

// Text color roles for labels, kept in sync when the theme switches.
enum class TextRole { Normal, Muted, Danger };
void setTextRole(QWidget* widget, TextRole role);

}  // namespace aa::ui
