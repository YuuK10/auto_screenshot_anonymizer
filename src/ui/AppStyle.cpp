#include "AppStyle.h"

#include "Icons.h"
#include "Theme.h"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOption>
#include <QToolBar>
#include <QToolButton>
#include <QWidget>

#include <algorithm>

namespace aa::ui {

namespace {

constexpr qreal kRadius = 5.0;
constexpr int kSpinButtonWidth = 20;
constexpr int kComboArrowWidth = 24;
constexpr int kFieldHeight = 28;
constexpr int kMenuChevron = 12;  // width reserved for the chevron of an InstantPopup tool button

QRectF half(const QRect& r) { return QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5); }

void roundRect(QPainter* p, const QRectF& r, const QColor& fill, const QColor& border = QColor(),
               qreal radius = kRadius, qreal borderWidth = 1.0) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(border.isValid() ? QPen(border, borderWidth) : QPen(Qt::NoPen));
    p->setBrush(fill.isValid() ? QBrush(fill) : QBrush(Qt::NoBrush));
    p->drawRoundedRect(r, radius, radius);
    p->restore();
}

void chevron(QPainter* p, const QRectF& r, Qt::ArrowType dir, const QColor& color, qreal width) {
    const qreal h = width / 2;
    const qreal d = h / 2;
    const QPointF c = r.center();
    QPolygonF pts;
    switch (dir) {
    case Qt::UpArrow: pts << QPointF(c.x() - h, c.y() + d) << QPointF(c.x(), c.y() - d) << QPointF(c.x() + h, c.y() + d); break;
    case Qt::DownArrow: pts << QPointF(c.x() - h, c.y() - d) << QPointF(c.x(), c.y() + d) << QPointF(c.x() + h, c.y() - d); break;
    case Qt::LeftArrow: pts << QPointF(c.x() + d, c.y() - h) << QPointF(c.x() - d, c.y()) << QPointF(c.x() + d, c.y() + h); break;
    default: pts << QPointF(c.x() - d, c.y() - h) << QPointF(c.x() + d, c.y()) << QPointF(c.x() - d, c.y() + h); break;
    }
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->setBrush(Qt::NoBrush);
    p->drawPolyline(pts);
    p->restore();
}

// Viewfinder corners (the app icon's motif) around the active tool.
void viewfinder(QPainter* p, const QRectF& r, const QColor& color) {
    const qreal len = std::min(r.width(), r.height()) * 0.22;
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const qreal a = r.left(), b = r.right(), t = r.top(), u = r.bottom();
    p->drawPolyline(QPolygonF({QPointF(a, t + len), QPointF(a, t), QPointF(a + len, t)}));
    p->drawPolyline(QPolygonF({QPointF(b - len, t), QPointF(b, t), QPointF(b, t + len)}));
    p->drawPolyline(QPolygonF({QPointF(b, u - len), QPointF(b, u), QPointF(b - len, u)}));
    p->drawPolyline(QPolygonF({QPointF(a + len, u), QPointF(a, u), QPointF(a, u - len)}));
    p->restore();
}

QColor fieldBorder(const QStyleOption* opt) {
    const Tokens& t = tokens();
    if (!(opt->state & QStyle::State_Enabled)) return t.border;
    if (opt->state & QStyle::State_HasFocus) return t.accent;
    if (opt->state & QStyle::State_MouseOver) return t.borderStrong;
    return t.border;
}

// Text field frame: surface fill, 1 px border, accent border + soft inner ring when focused.
void fieldFrame(QPainter* p, const QStyleOption* opt) {
    const Tokens& t = tokens();
    const bool enabled = opt->state & QStyle::State_Enabled;
    const QRectF r = half(opt->rect);
    roundRect(p, r, enabled ? t.surface : t.window, fieldBorder(opt));
    if (enabled && (opt->state & QStyle::State_HasFocus)) {
        QColor ring = t.accent;
        ring.setAlpha(70);
        roundRect(p, r.adjusted(1, 1, -1, -1), QColor(), ring, kRadius - 1);
    }
}

QColor arrowColor(const QStyleOption* opt, bool enabled = true) {
    const Tokens& t = tokens();
    if (!(opt->state & QStyle::State_Enabled) || !enabled) {
        QColor c = t.muted;
        c.setAlpha(120);
        return c;
    }
    return opt->palette.color(QPalette::ButtonText);
}

void checkBox(QPainter* p, const QStyleOption* opt) {
    const Tokens& t = tokens();
    const int side = std::min({16, opt->rect.width(), opt->rect.height()});
    QRectF r(0, 0, side - 1, side - 1);
    r.moveCenter(QRectF(opt->rect).center());
    const bool enabled = opt->state & QStyle::State_Enabled;
    const bool on = opt->state & QStyle::State_On;
    const bool partial = opt->state & QStyle::State_NoChange;
    if (on || partial) {
        roundRect(p, r, enabled ? t.accentFill : t.borderStrong, QColor(), 3.5);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(QPen(t.onAccent, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const qreal s = r.width();
        if (partial) {
            p->drawLine(QPointF(r.left() + s * 0.28, r.center().y()), QPointF(r.right() - s * 0.28, r.center().y()));
        } else {
            p->drawPolyline(QPolygonF({QPointF(r.left() + s * 0.24, r.top() + s * 0.52),
                                       QPointF(r.left() + s * 0.43, r.top() + s * 0.70),
                                       QPointF(r.left() + s * 0.77, r.top() + s * 0.32)}));
        }
        p->restore();
    } else {
        const bool hover = enabled && (opt->state & QStyle::State_MouseOver);
        roundRect(p, r, enabled ? t.surface : t.window, hover ? t.accent : t.borderStrong, 3.5);
    }
}

}  // namespace

AppStyle::AppStyle(QStyle* base) : QProxyStyle(base) {}

void AppStyle::polish(QWidget* w) {
    QProxyStyle::polish(w);
    if (qobject_cast<QToolButton*>(w) || qobject_cast<QAbstractSpinBox*>(w) || qobject_cast<QComboBox*>(w) ||
        qobject_cast<QLineEdit*>(w))
        w->setAttribute(Qt::WA_Hover);
}

void AppStyle::drawPrimitive(PrimitiveElement pe, const QStyleOption* opt, QPainter* p, const QWidget* w) const {
    const Tokens& t = tokens();
    switch (pe) {
    case PE_IndicatorArrowUp:
    case PE_IndicatorArrowDown:
    case PE_IndicatorArrowLeft:
    case PE_IndicatorArrowRight:
    case PE_IndicatorSpinUp:
    case PE_IndicatorSpinDown: {
        const Qt::ArrowType dir = pe == PE_IndicatorArrowUp || pe == PE_IndicatorSpinUp     ? Qt::UpArrow
                                  : pe == PE_IndicatorArrowDown || pe == PE_IndicatorSpinDown ? Qt::DownArrow
                                  : pe == PE_IndicatorArrowLeft                               ? Qt::LeftArrow
                                                                                              : Qt::RightArrow;
        const qreal side = std::min(opt->rect.width(), opt->rect.height());
        chevron(p, opt->rect, dir, arrowColor(opt), std::clamp(side * 0.55, 6.0, 10.0));
        return;
    }
    case PE_PanelButtonCommand: {
        const auto* b = qstyleoption_cast<const QStyleOptionButton*>(opt);
        const bool isDefault = b && (b->features & QStyleOptionButton::DefaultButton);
        const bool enabled = opt->state & State_Enabled;
        const bool down = opt->state & (State_Sunken | State_On);
        const bool hover = enabled && (opt->state & State_MouseOver);
        const QRectF r = half(opt->rect);
        if (isDefault && enabled) {
            roundRect(p, r, down ? t.accentFill.darker(112) : hover ? t.accentFillHover : t.accentFill);
        } else {
            roundRect(p, r, !enabled ? t.window : down ? t.pressed : hover ? t.hover : t.raised,
                      hover ? t.borderStrong : t.border);
        }
        return;
    }
    case PE_FrameDefaultButton:
    case PE_FrameStatusBarItem:
    case PE_IndicatorToolBarHandle:
        return;
    case PE_FrameFocusRect:
        // Fields and buttons show focus with their own border; keep the dotted rect for views.
        if (qobject_cast<const QAbstractButton*>(w) || qobject_cast<const QComboBox*>(w)) return;
        break;
    case PE_PanelLineEdit:
        if (const auto* f = qstyleoption_cast<const QStyleOptionFrame*>(opt)) {
            if (f->lineWidth <= 0) {  // inside a spin box or combo box: the parent draws the frame
                p->fillRect(opt->rect, opt->palette.brush(QPalette::Base));
                return;
            }
            fieldFrame(p, opt);
            return;
        }
        break;
    case PE_FrameLineEdit:
        roundRect(p, half(opt->rect), QColor(), fieldBorder(opt));
        return;
    case PE_IndicatorCheckBox:
    case PE_IndicatorItemViewItemCheck:
        checkBox(p, opt);
        return;
    case PE_IndicatorRadioButton: {
        const int side = std::min({16, opt->rect.width(), opt->rect.height()});
        QRectF r(0, 0, side - 1, side - 1);
        r.moveCenter(QRectF(opt->rect).center());
        const bool on = opt->state & State_On;
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(QPen(on ? t.accentFill : t.borderStrong, on ? 4.5 : 1.0));
        p->setBrush(t.surface);
        p->drawEllipse(on ? r.adjusted(2, 2, -2, -2) : r);
        p->restore();
        return;
    }
    case PE_IndicatorToolBarSeparator: {
        p->save();
        p->setPen(QPen(t.border, 1));
        const QRect r = opt->rect;
        if (opt->state & State_Horizontal) {
            const int x = r.center().x();
            p->drawLine(x, r.top() + 6, x, r.bottom() - 6);
        } else {
            const int y = r.center().y();
            p->drawLine(r.left() + 6, y, r.right() - 6, y);
        }
        p->restore();
        return;
    }
    case PE_PanelTipLabel:
        roundRect(p, half(opt->rect), t.raised, t.border, 4);
        return;
    default:
        break;
    }
    QProxyStyle::drawPrimitive(pe, opt, p, w);
}

void AppStyle::drawControl(ControlElement ce, const QStyleOption* opt, QPainter* p, const QWidget* w) const {
    const Tokens& t = tokens();
    switch (ce) {
    case CE_ToolBar: {
        p->fillRect(opt->rect, t.window);
        p->save();
        p->setPen(QPen(t.border, 1));
        const QRect r = opt->rect;
        const auto* tb = qstyleoption_cast<const QStyleOptionToolBar*>(opt);
        const Qt::ToolBarArea area = tb ? tb->toolBarArea : Qt::TopToolBarArea;
        if (area == Qt::LeftToolBarArea) p->drawLine(r.topRight(), r.bottomRight());
        else if (area == Qt::RightToolBarArea) p->drawLine(r.topLeft(), r.bottomLeft());
        else if (area == Qt::BottomToolBarArea) p->drawLine(r.topLeft(), r.topRight());
        else p->drawLine(r.bottomLeft(), r.bottomRight());
        p->restore();
        return;
    }
    case CE_PushButtonLabel:
        if (const auto* b = qstyleoption_cast<const QStyleOptionButton*>(opt)) {
            if ((b->features & QStyleOptionButton::DefaultButton) && (b->state & State_Enabled)) {
                QStyleOptionButton o(*b);
                o.palette.setColor(QPalette::ButtonText, t.onAccent);
                QProxyStyle::drawControl(ce, &o, p, w);
                return;
            }
        }
        break;
    case CE_MenuItem:
        if (const auto* mi = qstyleoption_cast<const QStyleOptionMenuItem*>(opt)) {
            // Soft hover row instead of a solid accent bar.
            QStyleOptionMenuItem o(*mi);
            o.palette.setColor(QPalette::Highlight, t.hover);
            o.palette.setColor(QPalette::HighlightedText, t.text);
            QProxyStyle::drawControl(ce, &o, p, w);
            return;
        }
        break;
    default:
        break;
    }
    QProxyStyle::drawControl(ce, opt, p, w);
}

void AppStyle::drawComplexControl(ComplexControl cc, const QStyleOptionComplex* opt, QPainter* p,
                                  const QWidget* w) const {
    const Tokens& t = tokens();
    switch (cc) {
    case CC_ToolButton:
        if (const auto* tb = qstyleoption_cast<const QStyleOptionToolButton*>(opt)) {
            const bool primary = w && w->property("aaPrimary").toBool();
            const bool rail = w && w->property("aaRail").toBool();
            const bool enabled = tb->state & State_Enabled;
            const bool hover = enabled && (tb->state & State_MouseOver);
            const bool down = tb->state & State_Sunken;
            const bool on = tb->state & State_On;
            const bool popup = tb->features & QStyleOptionToolButton::MenuButtonPopup;
            const bool instantMenu = !popup && (tb->features & QStyleOptionToolButton::HasMenu) &&
                                     tb->arrowType == Qt::NoArrow;
            const bool autoRaise = tb->state & State_AutoRaise;
            const QRect button = proxy()->subControlRect(cc, tb, SC_ToolButton, w);
            const QRect menu = proxy()->subControlRect(cc, tb, SC_ToolButtonMenu, w);
            const QRectF frame = QRectF(tb->rect).adjusted(1, 1, -1, -1);

            bool panel = true;
            if (primary) {
                QColor faded = t.accentFill;
                faded.setAlpha(110);
                const QColor fill = !enabled ? faded
                                    : down   ? t.accentFill.darker(112)
                                    : hover  ? t.accentFillHover
                                             : t.accentFill;
                roundRect(p, frame, fill);
            } else if (down) {
                roundRect(p, frame, t.pressed);
            } else if (on) {
                roundRect(p, frame, hover ? t.accentSoft.lighter(110) : t.accentSoft);
                if (rail) viewfinder(p, frame.adjusted(2.5, 2.5, -2.5, -2.5), t.accent);
            } else if (hover) {
                roundRect(p, frame, t.hover);
            } else if (!autoRaise) {
                roundRect(p, frame, t.raised, t.border);
            } else {
                panel = false;
            }
            if (popup && panel) {
                QColor line = primary ? t.onAccent : t.border;
                if (primary) line.setAlpha(110);
                p->save();
                p->setPen(QPen(line, 1));
                p->drawLine(menu.left(), menu.top() + 6, menu.left(), menu.bottom() - 6);
                p->restore();
            }

            QStyleOptionToolButton label(*tb);
            label.rect = instantMenu ? button.adjusted(0, 0, -kMenuChevron, 0) : button;
            if (tb->toolButtonStyle != Qt::ToolButtonIconOnly && !tb->text.isEmpty())
                label.rect.adjust(6, 0, -2, 0);
            if (primary) {
                QColor dim = t.onAccent;
                dim.setAlpha(190);
                label.palette.setColor(QPalette::Active, QPalette::ButtonText, t.onAccent);
                label.palette.setColor(QPalette::Inactive, QPalette::ButtonText, t.onAccent);
                label.palette.setColor(QPalette::Disabled, QPalette::ButtonText, dim);
            }
            else if (on) label.palette.setColor(QPalette::ButtonText, t.accent);
            proxy()->drawControl(CE_ToolButtonLabel, &label, p, w);

            const QColor arrow = primary ? t.onAccent : arrowColor(tb);
            if (popup) chevron(p, menu, Qt::DownArrow, arrow, 8);
            else if (instantMenu)
                chevron(p, QRectF(tb->rect.right() - kMenuChevron - 2, tb->rect.top(), kMenuChevron, tb->rect.height()),
                        Qt::DownArrow, arrow, 7);
            return;
        }
        break;
    case CC_SpinBox:
        if (const auto* sb = qstyleoption_cast<const QStyleOptionSpinBox*>(opt)) {
            if (sb->frame) fieldFrame(p, sb);
            else p->fillRect(sb->rect, sb->palette.brush(QPalette::Base));
            if (sb->buttonSymbols == QAbstractSpinBox::NoButtons) return;
            const QRect up = proxy()->subControlRect(cc, sb, SC_SpinBoxUp, w);
            const QRect down = proxy()->subControlRect(cc, sb, SC_SpinBoxDown, w);
            p->save();
            p->setPen(QPen(t.border, 1));
            p->drawLine(up.left(), up.top() + 4, up.left(), down.bottom() - 4);
            p->restore();
            const bool enabled = sb->state & State_Enabled;
            auto part = [&](const QRect& r, SubControl sc, bool stepEnabled, Qt::ArrowType dir) {
                const bool active = sb->activeSubControls & sc;
                const QRectF area = QRectF(r).adjusted(2, sc == SC_SpinBoxUp ? 2 : 0.5, -2, sc == SC_SpinBoxUp ? -0.5 : -2);
                if (enabled && stepEnabled && active && (sb->state & State_Sunken)) roundRect(p, area, t.pressed, QColor(), 3);
                else if (enabled && stepEnabled && active && (sb->state & State_MouseOver)) roundRect(p, area, t.hover, QColor(), 3);
                chevron(p, r, dir, arrowColor(sb, stepEnabled), 8);
            };
            part(up, SC_SpinBoxUp, sb->stepEnabled & QAbstractSpinBox::StepUpEnabled, Qt::UpArrow);
            part(down, SC_SpinBoxDown, sb->stepEnabled & QAbstractSpinBox::StepDownEnabled, Qt::DownArrow);
            return;
        }
        break;
    case CC_ComboBox:
        if (const auto* cb = qstyleoption_cast<const QStyleOptionComboBox*>(opt)) {
            const bool enabled = cb->state & State_Enabled;
            const bool hover = enabled && (cb->state & State_MouseOver);
            const bool open = cb->state & State_On;
            if (cb->editable) {
                fieldFrame(p, cb);
            } else if (cb->frame) {
                const QColor fill = !enabled ? t.window : open ? t.pressed : hover ? t.hover : t.raised;
                const bool focus = enabled && (cb->state & State_HasFocus);
                roundRect(p, half(cb->rect), fill, focus ? t.accent : hover ? t.borderStrong : t.border);
            }
            const QRect arrow = proxy()->subControlRect(cc, cb, SC_ComboBoxArrow, w);
            chevron(p, arrow, Qt::DownArrow, arrowColor(cb), 8);
            return;
        }
        break;
    default:
        break;
    }
    QProxyStyle::drawComplexControl(cc, opt, p, w);
}

QRect AppStyle::subControlRect(ComplexControl cc, const QStyleOptionComplex* opt, SubControl sc,
                               const QWidget* w) const {
    switch (cc) {
    case CC_SpinBox:
        if (const auto* sb = qstyleoption_cast<const QStyleOptionSpinBox*>(opt)) {
            const QRect r = sb->rect;
            const int fw = sb->frame ? 1 : 0;
            const bool buttons = sb->buttonSymbols != QAbstractSpinBox::NoButtons;
            const int inner = r.height() - 2 * fw;
            const int x = r.right() - fw - kSpinButtonWidth + 1;
            switch (sc) {
            case SC_SpinBoxFrame: return r;
            case SC_SpinBoxUp:
                return buttons ? QRect(x, r.top() + fw, kSpinButtonWidth, inner / 2) : QRect();
            case SC_SpinBoxDown:
                return buttons ? QRect(x, r.top() + fw + inner / 2, kSpinButtonWidth, inner - inner / 2) : QRect();
            case SC_SpinBoxEditField: {
                const int right = buttons ? x - 2 : r.right() - fw - 4;
                return QRect(QPoint(r.left() + fw + 5, r.top() + fw), QPoint(right, r.bottom() - fw));
            }
            default: break;
            }
        }
        break;
    case CC_ComboBox:
        if (const auto* cb = qstyleoption_cast<const QStyleOptionComboBox*>(opt)) {
            const QRect r = cb->rect;
            switch (sc) {
            case SC_ComboBoxFrame: return r;
            case SC_ComboBoxArrow: return QRect(r.right() - kComboArrowWidth + 1, r.top() + 1, kComboArrowWidth - 1, r.height() - 2);
            case SC_ComboBoxEditField: {
                const int left = cb->editable ? 5 : 9;
                return QRect(QPoint(r.left() + left, r.top() + 2), QPoint(r.right() - kComboArrowWidth, r.bottom() - 2));
            }
            default: break;
            }
        }
        break;
    case CC_ToolButton:
        if (const auto* tb = qstyleoption_cast<const QStyleOptionToolButton*>(opt)) {
            if (tb->features & QStyleOptionToolButton::MenuButtonPopup) {
                const int mbi = proxy()->pixelMetric(PM_MenuButtonIndicator, tb, w);
                const QRect r = tb->rect;
                if (sc == SC_ToolButtonMenu) return QRect(r.right() - mbi + 1, r.top(), mbi, r.height());
                if (sc == SC_ToolButton) return QRect(r.left(), r.top(), r.width() - mbi, r.height());
            }
        }
        break;
    default:
        break;
    }
    return QProxyStyle::subControlRect(cc, opt, sc, w);
}

QSize AppStyle::sizeFromContents(ContentsType ct, const QStyleOption* opt, const QSize& size, const QWidget* w) const {
    switch (ct) {
    case CT_ToolButton:
        if (const auto* tb = qstyleoption_cast<const QStyleOptionToolButton*>(opt)) {
            const bool iconOnly = tb->toolButtonStyle == Qt::ToolButtonIconOnly || tb->text.isEmpty();
            int width = size.width() + (iconOnly ? 12 : 20);
            if (!(tb->features & QStyleOptionToolButton::MenuButtonPopup) &&
                (tb->features & QStyleOptionToolButton::HasMenu) && tb->arrowType == Qt::NoArrow)
                width += kMenuChevron;
            // Vertical tool bar (tool rail): shorter buttons so all ten tools fit in a small window.
            const auto* bar = w ? qobject_cast<const QToolBar*>(w->parentWidget()) : nullptr;
            const bool rail = bar && bar->orientation() == Qt::Vertical;
            return QSize(std::max(width, 32), rail ? std::max(size.height() + 8, 28) : std::max(size.height() + 12, 32));
        }
        break;
    case CT_SpinBox:
        if (const auto* sb = qstyleoption_cast<const QStyleOptionSpinBox*>(opt)) {
            const bool buttons = sb->buttonSymbols != QAbstractSpinBox::NoButtons;
            return QSize(size.width() + 9 + (buttons ? kSpinButtonWidth : 4), std::max(size.height(), kFieldHeight));
        }
        break;
    case CT_ComboBox: {
        const QSize s = QProxyStyle::sizeFromContents(ct, opt, size, w);
        return QSize(s.width() + 8, std::max(s.height(), kFieldHeight));
    }
    case CT_LineEdit: {
        const QSize s = QProxyStyle::sizeFromContents(ct, opt, size, w);
        return QSize(s.width(), std::max(s.height(), kFieldHeight));
    }
    case CT_PushButton: {
        const QSize s = QProxyStyle::sizeFromContents(ct, opt, size, w);
        return QSize(std::max(s.width() + 8, 80), std::max(s.height(), 30));
    }
    default:
        break;
    }
    return QProxyStyle::sizeFromContents(ct, opt, size, w);
}

int AppStyle::pixelMetric(PixelMetric pm, const QStyleOption* opt, const QWidget* w) const {
    switch (pm) {
    case PM_ToolBarIconSize: return 20;
    case PM_ToolBarItemSpacing: {
        const auto* bar = qobject_cast<const QToolBar*>(w);
        return bar && bar->orientation() == Qt::Vertical ? 1 : 2;
    }
    case PM_ToolBarItemMargin: return 3;
    case PM_ToolBarFrameWidth: return 2;
    case PM_ToolBarSeparatorExtent: {
        const auto* bar = qobject_cast<const QToolBar*>(w);
        return bar && bar->orientation() == Qt::Vertical ? 7 : 11;
    }
    case PM_ToolBarExtensionExtent: return 30;
    case PM_MenuButtonIndicator: return 20;
    case PM_ButtonShiftHorizontal:
    case PM_ButtonShiftVertical: return 0;
    case PM_IndicatorWidth:
    case PM_IndicatorHeight:
    case PM_ExclusiveIndicatorWidth:
    case PM_ExclusiveIndicatorHeight: return 16;
    case PM_SmallIconSize:
    case PM_ButtonIconSize: return 16;
    case PM_ComboBoxFrameWidth:
    case PM_SpinBoxFrameWidth: return 1;
    default: break;
    }
    return QProxyStyle::pixelMetric(pm, opt, w);
}

int AppStyle::styleHint(StyleHint sh, const QStyleOption* opt, const QWidget* w, QStyleHintReturn* ret) const {
    switch (sh) {
    case SH_EtchDisabledText: return 0;
    case SH_DialogButtonBox_ButtonsHaveIcons: return 0;
    case SH_ToolTip_WakeUpDelay: return 500;
    default: break;
    }
    return QProxyStyle::styleHint(sh, opt, w, ret);
}

QIcon AppStyle::standardIcon(StandardPixmap sp, const QStyleOption* opt, const QWidget* w) const {
    switch (sp) {
    case SP_ToolBarHorizontalExtensionButton:
    case SP_ToolBarVerticalExtensionButton: return icon(Icon::More);
    default: break;
    }
    return QProxyStyle::standardIcon(sp, opt, w);
}

}  // namespace aa::ui
