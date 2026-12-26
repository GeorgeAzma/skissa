/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioValueRow.h"

#include <QtMath>

#include "KisStudioTips.h"

#include <KisTouchMode.h>

#include <QContextMenuEvent>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QHelpEvent>
#include <QPainter>
#include <QToolTip>
#include <QWheelEvent>

#include <klocalizedstring.h>
#include <QPainterPath>

#include <cmath>

#include <KisModernStyle.h>
#include <KisValueSteps.h>
#include <kis_icon_utils.h>

#include "KisStudioInlineEdit.h"
#include <kis_cubic_curve.h>

namespace {

constexpr int glyphWidth = 18;
/// How far a drag moves past the default before it goes on, in pixels
constexpr qreal defaultRest = 5;
constexpr int glyphHeight = 12;

int eventX(QMouseEvent *event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return qRound(event->position().x());
#else
    return event->x();
#endif
}

int eventY(QMouseEvent *event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return qRound(event->position().y());
#else
    return event->y();
#endif
}

} // namespace

KisStudioValueRow::KisStudioValueRow(const QString &name, QWidget *parent)
    : QWidget(parent)
    , m_name(name)
{
    setAttribute(Qt::WA_Hover);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::SizeHorCursor);
    KisModernStyle::setWheelValue(this);
    setAccessibleName(name);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_return.setDuration(KisModernStyle::changeDuration);
    m_return.setEasingCurve(KisModernStyle::motionCurve());
    connect(&m_return, &QVariantAnimation::valueChanged, this, [this]() { update(); });
    connect(&m_return, &QVariantAnimation::finished, this, [this]() { update(); });
}

void KisStudioValueRow::setName(const QString &name)
{
    m_name = name;
    setAccessibleName(name);
    update();
}

void KisStudioValueRow::setRange(const Range &range)
{
    m_range = range;
    m_range.maximum = qMax(range.minimum + 1e-9, range.maximum);
    update();
}

void KisStudioValueRow::setValue(qreal value)
{
    // an outside update doesn't fight a drag
    if (m_dragging) return;
    m_value = value;
    update();
}

void KisStudioValueRow::setValueText(const QString &text)
{
    m_valueText = text;
    update();
}

void KisStudioValueRow::setPenCurve(const QString &curve)
{
    if (curve == m_penCurve) return;
    m_penCurve = curve;
    update();
}

void KisStudioValueRow::setSelected(bool selected)
{
    if (selected == m_selected) return;
    m_selected = selected;
    update();
}

void KisStudioValueRow::setCompact(bool compact)
{
    m_compact = compact;
    updateGeometry();
    update();
}

void KisStudioValueRow::setUpright(bool upright)
{
    m_upright = upright;
    if (upright && toolTip().isEmpty()) setToolTip(m_name);
    update();
}

QRectF KisStudioValueRow::uprightValueArea() const
{
    const QRectF box = QRectF(rect()).adjusted(KisModernStyle::hairline, KisModernStyle::hairline, -KisModernStyle::hairline, -KisModernStyle::hairline);
    return QRectF(box.left(), box.top() + box.height() * 0.4, box.width(), box.height() * 0.6);
}

void KisStudioValueRow::paintUpright(QPainter &painter, const QPainterPath &shape, const QColor &ink)
{
    if (m_draggable && !m_inactive) {
        QColor bar = ink;
        bar.setAlphaF(0.1);
        const qreal from = m_range.minimum < 0 && m_range.maximum > 0 ? -m_range.minimum / (m_range.maximum - m_range.minimum) : 0;
        const qreal to = fraction();
        const QRectF box = shape.boundingRect();
        painter.save();
        painter.setClipPath(shape);
        painter.fillRect(QRectF(box.left(), box.bottom() - box.height() * qMax(from, to), box.width(), box.height() * qAbs(to - from)), bar);
        painter.restore();
    }
    // both in full, smaller where they are long
    auto write = [&painter, this](const QRectF &area, const QString &text, qreal scale, const QColor &color) {
        QFont font = this->font();
        font.setPointSizeF(font.pointSizeF() * scale);
        const qreal wide = QFontMetricsF(font).horizontalAdvance(text);
        if (wide > area.width()) font.setPointSizeF(font.pointSizeF() * qMax<qreal>(0.72, area.width() / wide));
        painter.setFont(font);
        painter.setPen(color);
        painter.drawText(area, Qt::AlignCenter, QFontMetricsF(font).elidedText(text, Qt::ElideRight, area.width()));
    };
    const QRectF value = uprightValueArea();
    write(QRectF(value.left(), KisModernStyle::hairline, value.width(), value.top()), m_name, 0.72, KisModernStyle::secondaryInk(ink));
    if (!m_editing) write(value, text(), 1.0, m_inactive ? KisModernStyle::secondaryInk(ink) : ink);
}

void KisStudioValueRow::setPinnable(bool pinnable, bool pinned)
{
    m_pinnable = pinnable;
    m_pinned = pinned;
    update();
}

QRectF KisStudioValueRow::pinRect() const
{
    return QRectF(width() - KisModernStyle::space2 - 16, (height() - 16) / 2.0, 16, 16);
}

void KisStudioValueRow::setRemovable(bool removable)
{
    m_removable = removable;
    update();
}

bool KisStudioValueRow::revealed() const
{
    // fingers can't hover: what shows on hover always shows
    return underMouse() || KisTouchMode::isActive();
}

bool KisStudioValueRow::showsPin() const
{
    return m_pinnable && ((m_pinned && !m_pinOnHoverOnly) || revealed());
}

void KisStudioValueRow::setAutomatic(bool shown, bool on)
{
    if (shown == m_automatic && on == m_automaticOn) return;
    m_automatic = shown;
    m_automaticOn = on;
    update();
}

QRectF KisStudioValueRow::automaticRect() const
{
    // before the value, as wide as its word
    const QRectF content = textArea();
    const qreal width = fontMetrics().horizontalAdvance(i18nc("chosen for itself, as a switch on a setting's row", "Auto")) + 2 * KisModernStyle::space2;
    const qreal height = qMin<qreal>(20, content.height() - 2 * KisModernStyle::space1);
    const qreal right = content.right() - fontMetrics().horizontalAdvance(text()) - KisModernStyle::space2;
    return QRectF(right - width, content.center().y() - height / 2.0, width, height);
}

QRectF KisStudioValueRow::removeRect() const
{
    const qreal right = m_pinnable ? pinRect().left() - KisModernStyle::space1 : width() - KisModernStyle::space2;
    return QRectF(right - 16, (height() - 16) / 2.0, 16, 16);
}

QRectF KisStudioValueRow::dialRect() const
{
    const QRectF content = textArea();
    const qreal side = qMin<qreal>(height() - 2 * KisModernStyle::space1, 22);
    const qreal number = fontMetrics().horizontalAdvance(text());
    return QRectF(content.right() - number - KisModernStyle::space2 - side, (height() - side) / 2.0, side, side);
}

qreal KisStudioValueRow::angleAt(const QPointF &pos) const
{
    const QPointF from = pos - dialRect().center();
    qreal degrees = qRadiansToDegrees(std::atan2(from.y(), from.x())) - m_range.dialTurn;
    // a direction either way (a range half a turn wide) or all around
    const qreal turn = m_range.maximum - m_range.minimum <= 180.5 ? 180 : 360;
    while (degrees < m_range.minimum) degrees += turn;
    while (degrees > m_range.maximum) degrees -= turn;
    return qRound(degrees);
}

QRectF KisStudioValueRow::textArea() const
{
    QRectF content = QRectF(rect()).adjusted(KisModernStyle::space3, 0, -KisModernStyle::space3, 0);
    if (showsPin()) content.setRight(pinRect().left() - KisModernStyle::space2);
    if (m_removable && revealed()) content.setRight(removeRect().left() - KisModernStyle::space2);
    if (!m_penCurve.isEmpty()) content.setRight(content.right() - glyphWidth - KisModernStyle::space2);
    return content;
}

void KisStudioValueRow::setInactive(bool inactive)
{
    if (inactive == m_inactive) return;
    m_inactive = inactive;
    update();
}

void KisStudioValueRow::setDraggable(bool draggable)
{
    m_draggable = draggable;
    setCursor(draggable ? Qt::SizeHorCursor : Qt::PointingHandCursor);
    update();
}

QSize KisStudioValueRow::sizeHint() const
{
    const int text = fontMetrics().horizontalAdvance(m_name) + fontMetrics().horizontalAdvance(QStringLiteral("1000 px"));
    return QSize(text + 3 * KisModernStyle::space3 + glyphWidth, m_compact ? 28 : 34);
}

QSize KisStudioValueRow::minimumSizeHint() const
{
    return QSize(120, m_compact ? 28 : 34);
}

qreal KisStudioValueRow::fraction() const
{
    if (m_dragging) return fractionOf(qIsNaN(m_dragged) ? m_value : m_dragged);
    const qreal left = m_return.state() == QAbstractAnimation::Running ? m_return.currentValue().toReal() : 0.0;
    return fractionOf(m_value) + left;
}

qreal KisStudioValueRow::fractionOf(qreal value) const
{
    return qBound(0.0, placeOf(value), 1.0);
}

qreal KisStudioValueRow::leastStep() const
{
    return std::pow(10.0, -m_range.decimals);
}

bool KisStudioValueRow::offAtZero() const
{
    return m_range.size && m_range.minimum == 0 && m_range.maximum > 0;
}

bool KisStudioValueRow::hasDefaultMark() const
{
    if (qIsNaN(m_default) || !m_draggable || m_inactive || m_range.angle) return false;
    // at an end it is found by dragging all the way
    const qreal place = placeOf(m_default);
    return place > 0.01 && place < 0.99;
}

qreal KisStudioValueRow::placeOf(qreal value) const
{
    const qreal low = m_range.minimum;
    const qreal high = m_range.maximum;
    if (m_range.size && low > 0) return std::log(qMax(value, low) / low) / std::log(high / low);
    if (offAtZero()) {
        // 0 at the left end, then by ratios from the least step
        const qreal least = leastStep();
        return std::log(qMax(value, 0.0) / least + 1) / std::log(high / least + 1);
    }
    return (value - low) / (high - low);
}

qreal KisStudioValueRow::valueOfPlace(qreal place) const
{
    const qreal low = m_range.minimum;
    const qreal high = m_range.maximum;
    if (m_range.size && low > 0) return low * std::pow(high / low, place);
    if (offAtZero()) {
        const qreal least = leastStep();
        return least * (std::pow(high / least + 1, place) - 1);
    }
    return low + place * (high - low);
}

qreal KisStudioValueRow::valueAt(qreal x) const
{
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    return valueOfPlace(qBound(0.0, (x - box.left()) / box.width(), 1.0));
}

int KisStudioValueRow::decimalsOf(qreal value) const
{
    // a size of 10 or more is whole
    return m_range.size && std::abs(value) >= 10.0 ? 0 : m_range.decimals;
}

QString KisStudioValueRow::numberText() const
{
    // decimals as the range has them, without trailing zeros: 2, not 2.00
    const int decimals = decimalsOf(m_value);
    QString number = QLocale().toString(m_value, 'f', decimals);
    const QChar point = QLocale().decimalPoint();
    if (decimals > 0 && number.contains(point)) {
        while (number.endsWith(QLatin1Char('0'))) number.chop(1);
        if (number.endsWith(point)) number.chop(1);
    }
    return number;
}

QString KisStudioValueRow::text() const
{
    if (!m_valueText.isEmpty()) return m_valueText;
    return numberText() + m_range.suffix;
}

void KisStudioValueRow::change(qreal value)
{
    // stored as it is shown
    const qreal step = std::pow(10.0, -decimalsOf(value));
    value = qBound(m_range.minimum, m_range.snapped ? m_range.snapped(value) : std::round(value / step) * step, m_range.maximum);
    if (qFuzzyCompare(value + 1.0, m_value + 1.0)) return;
    m_value = value;
    m_valueText.clear();
    update();
    Q_EMIT valueChanged(m_value);
}

void KisStudioValueRow::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QColor ink = palette().color(QPalette::WindowText);
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const QPainterPath shape = KisModernStyle::squircle(box, KisModernStyle::tileRadius);

    QColor ground = ink;
    ground.setAlphaF(m_dragging ? 0.10 : underMouse() ? 0.075 : m_inactive ? 0.025 : 0.05);
    if (m_selected) {
        ground = palette().color(QPalette::Highlight);
        ground.setAlphaF(0.16);
    }
    painter.fillPath(shape, ground);

    if (m_draggable && !m_inactive && !m_range.angle && !m_upright) {
        QColor bar = ink;
        bar.setAlphaF(0.08);
        painter.save();
        painter.setClipPath(shape);
        // a value either side of zero (−1 to 1) fills from zero, so its neutral 0 shows as no fill, not half
        qreal from = 0;
        if (m_range.minimum < 0 && m_range.maximum > 0) {
            from = -m_range.minimum / (m_range.maximum - m_range.minimum);
        }
        const qreal to = fraction();
        painter.fillRect(QRectF(box.left() + box.width() * qMin(from, to), box.top(), box.width() * qAbs(to - from), box.height()), bar);
        painter.restore();
    }
    if (hasDefaultMark() && !m_editing && (m_dragging || revealed()) && qAbs(placeOf(m_value) - placeOf(m_default)) > 0.005) {
        // where a right click puts it back
        QColor mark = ink;
        mark.setAlphaF(0.45);
        painter.setPen(QPen(mark, KisModernStyle::hairline, Qt::SolidLine, Qt::RoundCap));
        const qreal place = placeOf(m_default);
        if (m_upright) {
            const qreal y = box.bottom() - box.height() * place;
            painter.drawLine(QPointF(box.right() - 5, y), QPointF(box.right() - 2, y));
        } else {
            const qreal x = box.left() + box.width() * place;
            painter.drawLine(QPointF(x, box.bottom() - 5), QPointF(x, box.bottom() - 2));
        }
    }
    if (m_selected) {
        painter.setPen(QPen(palette().color(QPalette::Highlight), 1.5));
        painter.drawPath(shape);
    }

    if (m_upright) {
        paintUpright(painter, shape, ink);
        return;
    }
    if (showsPin()) {
        const QIcon pin = KisIconUtils::loadIcon(QStringLiteral("studio_pin"));
        pin.paint(&painter, pinRect().toRect(), Qt::AlignCenter, QIcon::Normal, m_pinned ? QIcon::On : QIcon::Off);
    }
    if (m_removable && revealed()) {
        // a cross: off the list
        const QRectF cross = removeRect().adjusted(4, 4, -4, -4);
        painter.setPen(QPen(KisModernStyle::secondaryInk(ink), 1.5, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(cross.topLeft(), cross.bottomRight());
        painter.drawLine(cross.topRight(), cross.bottomLeft());
    }
    const QRectF content = textArea();
    if (!m_penCurve.isEmpty()) {
        const QRectF glyph(content.right() + KisModernStyle::space2, content.center().y() - glyphHeight / 2.0, glyphWidth, glyphHeight);
        const KisCubicCurve curve(m_penCurve);
        QPainterPath path;
        for (int i = 0; i <= 12; i++) {
            const qreal x = i / 12.0;
            const QPointF point(glyph.left() + x * glyph.width(), glyph.bottom() - qBound(0.0, curve.value(x), 1.0) * glyph.height());
            if (i) path.lineTo(point);
            else path.moveTo(point);
        }
        painter.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(path);
    }

    painter.setPen(m_inactive ? KisModernStyle::secondaryInk(ink) : ink);
    painter.drawText(content, Qt::AlignVCenter | Qt::AlignLeft, m_name);
    if (m_automatic) {
        // lit while on, as the editors' switches are
        const QRectF pill = automaticRect();
        QColor fill = ink;
        fill.setAlphaF(m_automaticOn ? 0.16 : 0.0);
        QColor edge = ink;
        edge.setAlphaF(m_automaticOn ? 0.0 : 0.16);
        painter.setBrush(fill);
        painter.setPen(QPen(edge, 1));
        painter.drawPath(KisModernStyle::squircle(pill.adjusted(0.5, 0.5, -0.5, -0.5), KisModernStyle::cornerRadius));
        painter.setPen(m_automaticOn ? ink : KisModernStyle::secondaryInk(ink));
        painter.drawText(pill, Qt::AlignCenter, i18nc("chosen for itself, as a switch on a setting's row", "Auto"));
        painter.setBrush(Qt::NoBrush);
    }
    if (m_range.angle) {
        // a dial pointing where the angle does
        const QRectF dial = dialRect().adjusted(1, 1, -1, -1);
        QColor rim = ink;
        rim.setAlphaF(m_dialing ? 0.55 : 0.3);
        painter.setPen(QPen(rim, 1.2));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(dial);
        const qreal radians = qDegreesToRadians(m_value + m_range.dialTurn);
        const QPointF tip = dial.center() + QPointF(std::cos(radians), std::sin(radians)) * (dial.width() / 2 - 1.5);
        painter.setPen(QPen(ink, 1.8, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(dial.center(), tip);
    }
    // while it is typed, the editor stands where the value is
    if (m_editing) return;
    painter.setPen(KisModernStyle::secondaryInk(ink));
    painter.drawText(content, Qt::AlignVCenter | Qt::AlignRight, text());
}

void KisStudioValueRow::mousePressEvent(QMouseEvent *event)
{
    m_draggedThisPress = false;
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    if (!m_upright && showsPin() && pinRect().adjusted(-4, -6, 4, 6).contains(event->pos())) {
        Q_EMIT pinClicked();
        event->accept();
        return;
    }
    if (m_removable && revealed() && removeRect().adjusted(-3, -6, 3, 6).contains(event->pos())) {
        Q_EMIT removeClicked();
        event->accept();
        return;
    }
    if (m_automatic && automaticRect().adjusted(-3, -4, 3, 4).contains(event->pos())) {
        m_automaticOn = !m_automaticOn;
        update();
        Q_EMIT automaticToggled(m_automaticOn);
        event->accept();
        return;
    }
    if (m_range.angle && m_draggable && !m_upright && dialRect().adjusted(-4, -4, 4, 4).contains(event->pos())) {
        // turned around the dial
        m_dialing = true;
        change(angleAt(event->pos()));
        update();
        event->accept();
        return;
    }
    m_pressed = true;
    m_dragging = false;
    // a square is dragged up for more, and pulled out sideways
    m_pressY = m_upright ? eventX(event) : eventY(event);
    m_fine = event->modifiers() & Qt::ShiftModifier;
    m_pressX = m_upright ? -eventY(event) : eventX(event);
    m_pressValue = m_value;
    event->accept();
}

void KisStudioValueRow::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dialing) {
        if (event->buttons() & Qt::LeftButton) change(angleAt(event->pos()));
        else m_dialing = false;
        update();
        event->accept();
        return;
    }
    if (!m_pressed || !m_draggable) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    const int x = m_upright ? -eventY(event) : eventX(event);
    if (!m_dragging) {
        // pulled out up or down: carried elsewhere, not scrubbed
        const int dy = (m_upright ? eventX(event) : eventY(event)) - m_pressY;
        if (m_pinnable && qAbs(dy) > 2 * KisModernStyle::dragDistance(event) && qAbs(dy) > 2 * qAbs(x - m_pressX)) {
            m_pressed = false;
            Q_EMIT pulledOut();
            return;
        }
        // a click with a little jitter isn't a drag
        if (qAbs(x - m_pressX) <= KisModernStyle::scrubDistance(event)) return;
        m_dragging = true;
        m_draggedThisPress = true;
    }
    const bool fine = event->modifiers() & Qt::ShiftModifier;
    if (fine != m_fine) {
        // on from where it is, at the other speed
        m_fine = fine;
        m_pressX = x;
        m_pressValue = qIsNaN(m_dragged) ? m_value : m_dragged;
    }
    // the bar's edge follows the pointer, at the scale the bar is drawn in
    const qreal length = m_upright ? 160.0 : qMax<qreal>(40, width());
    qreal travel = x - m_pressX;
    if (!fine && hasDefaultMark()) {
        // it rests a moment on its default and goes on from there, so no value beside it is out of reach
        const qreal toDefault = (placeOf(m_default) - placeOf(m_pressValue)) * length;
        const qreal past = toDefault > 0 ? travel - toDefault : toDefault - travel;
        if (qAbs(toDefault) > 1 && past > 0) travel = toDefault + (toDefault > 0 ? 1 : -1) * qMax<qreal>(0, past - defaultRest);
    }
    const qreal moved = travel / length * (fine ? KisValueSteps::fine : 1.0);
    const qreal next = valueOfPlace(placeOf(m_pressValue) + moved);
    // the bar follows the pointer at every move, though the value only changes at its steps
    const qreal shown = qBound(m_range.minimum, next, m_range.maximum);
    if (shown != m_dragged) {
        m_dragged = shown;
        update();
    }
    change(next);
    event->accept();
}

void KisStudioValueRow::wheelEvent(QWheelEvent *event)
{
    if (!m_draggable || m_editing || m_dragging) {
        QWidget::wheelEvent(event);
        return;
    }
    event->accept();
    const int steps = KisModernStyle::wheelSteps(event, this);
    if (!steps) return;
    const bool fine = event->modifiers() & Qt::ShiftModifier;
    // sizes by ratios, from the least step where 0 is off; the rest across the range
    const qreal least = m_range.minimum > 0 ? m_range.minimum : leastStep();
    qreal next = KisValueSteps::turnedBy(m_value, steps * (fine ? KisValueSteps::fine : 1.0), m_range.maximum - m_range.minimum,
                                         m_range.size && m_range.minimum >= 0, least);
    // a notch always moves it, however small the step is against the number's precision
    const qreal unit = std::pow(10.0, -decimalsOf(m_value));
    if (qAbs(next - m_value) < unit) next = m_value + (steps > 0 ? unit : -unit);
    change(next);
}

void KisStudioValueRow::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_dialing) {
        m_dialing = false;
        update();
        event->accept();
        return;
    }
    if (!m_pressed || event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    m_pressed = false;
    const bool dragged = m_dragging;
    m_dragging = false;
    m_dragged = qQNaN();
    update();
    if (!dragged && rect().contains(event->pos())) {
        const QRectF content = textArea();
        const qreal number = fontMetrics().horizontalAdvance(text()) + KisModernStyle::space2;
        if (m_clickSets && m_draggable && !m_editing && !m_upright && event->pos().x() < content.right() - number) change(valueAt(event->pos().x()));
        Q_EMIT clicked();
    }
    event->accept();
}

void KisStudioValueRow::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (!m_draggable || event->button() != Qt::LeftButton) {
        QWidget::mouseDoubleClickEvent(event);
        return;
    }
    Q_EMIT typingStarted();
    // the number is typed where it is written, the unit left out
    const QRectF content = textArea();
    const QString shown = numberText();
    const int width = fontMetrics().horizontalAdvance(text());
    const QRect at = m_upright ? uprightValueArea().toRect()
                               : QRect(QPointF(content.right() - width, content.top()).toPoint(), QSize(width, int(content.height())));
    m_editing = true;
    QLineEdit *editor = KisStudioInlineEdit::open(this, at, shown, m_upright ? Qt::AlignCenter : Qt::AlignRight, font(), [this](const QString &typed) {
        QString number = typed;
        if (!m_range.suffix.trimmed().isEmpty()) number.remove(m_range.suffix.trimmed());
        bool ok = false;
        const qreal value = QLocale().toDouble(number.trimmed(), &ok);
        if (ok) change(value);
    });
    connect(editor, &QObject::destroyed, this, [this]() {
        m_editing = false;
        update();
    });
    update();
    event->accept();
}

void KisStudioValueRow::contextMenuEvent(QContextMenuEvent *event)
{
    // a finger held still at the end of a drag isn't asking for a reset
    if (m_draggedThisPress) {
        event->accept();
        return;
    }
    if (!qIsNaN(m_default)) {
        // the fill goes back there rather than jumping, so it is seen what it was
        const qreal from = fraction();
        change(m_default);
        m_return.stop();
        m_return.setStartValue(from - fractionOf(m_value));
        m_return.setEndValue(0.0);
        m_return.start();
        event->accept();
        return;
    }
    QWidget::contextMenuEvent(event);
}

bool KisStudioValueRow::event(QEvent *event)
{
    if (event->type() == QEvent::Enter || event->type() == QEvent::Leave) {
        update();
    }
    if (event->type() == QEvent::ToolTip) {
        // the pin and the cross say what they do; the rest of the row has its own tooltip
        auto *help = static_cast<QHelpEvent *>(event);
        QString tip;
        if (!m_upright && showsPin() && pinRect().adjusted(-4, -6, 4, 6).contains(help->pos())) {
            tip = m_pinned ? i18nc("@info:tooltip", "Unpin from the top bar") : i18nc("@info:tooltip", "Pin to the top bar");
        } else if (m_removable && removeRect().adjusted(-3, -6, 3, 6).contains(help->pos())) {
            tip = i18nc("@info:tooltip", "Take off the brush");
        }
        // what the row is, then its gestures
        if (tip.isEmpty() && m_draggable) tip = KisStudioTips::tip(toolTip(), KisStudioTips::valueGestures(!qIsNaN(m_default)));
        if (!tip.isEmpty()) {
            QToolTip::showText(help->globalPos(), KisStudioTips::html(tip), this);
            return true;
        }
    }
    // the release never comes when the window loses focus mid-drag
    if (m_pressed && (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Hide
                      || event->type() == QEvent::UngrabMouse)) {
        m_pressed = false;
        m_dragging = false;
        update();
    }
    return QWidget::event(event);
}
