/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioItemButton.h"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QValidator>
#include <QWheelEvent>
#include <QtMath>

#include <KisModernStyle.h>
#include <KisTouchMode.h>
#include <klocalizedstring.h>

#include "KisStudioItemCard.h"
#include "KisStudioTints.h"
#include "KisStudioTools.h"

namespace
{

/// Pens wobble, so only a clear move counts as a drag
bool isDrag(QMouseEvent *event, const QPoint &pressPos)
{
    return (event->buttons() & Qt::LeftButton) && (event->pos() - pressPos).manhattanLength() > KisModernStyle::dragDistance(event);
}

/// Accepts only names that fit in the strip
class FitValidator : public QValidator
{
public:
    FitValidator(const KisStudioGap *gap, QObject *parent) : QValidator(parent), m_gap(gap) {}
    State validate(QString &input, int &) const override
    {
        return m_gap->fits(input) ? Acceptable : Invalid;
    }

private:
    const KisStudioGap *m_gap;
};

} // namespace

KisStudioItemButton::KisStudioItemButton(QWidget *parent)
    : QToolButton(parent)
{
    setAutoRaise(true);
    setFocusPolicy(Qt::NoFocus);
    setToolButtonStyle(Qt::ToolButtonIconOnly);
    // its card is its strip's, with Remove, not Find's
    setProperty("ownContextMenu", true);
}

void KisStudioItemButton::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        m_dragged = false;
        m_pressPos = event->pos();
    }
    QToolButton::mousePressEvent(event);
}

void KisStudioItemButton::contextMenuEvent(QContextMenuEvent *event)
{
    event->accept();
    const bool touch = QDateTime::currentMSecsSinceEpoch() - qApp->property("longPressAt").toLongLong() < 1000;
    if (onCard) onCard(touch);
}

void KisStudioItemButton::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_dragged && isDrag(event, m_pressPos)) {
        m_dragged = true;
        setDown(false);
        if (onDrag) onDrag();
        return;
    }
    QToolButton::mouseMoveEvent(event);
}

void KisStudioItemButton::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_dragged) {
        m_dragged = false;
        setDown(false);
        event->accept();
        return;
    }
    QToolButton::mouseReleaseEvent(event);
}

void KisStudioItemButton::wheelEvent(QWheelEvent *event)
{
    if (onWheel) {
        if (const int steps = KisModernStyle::wheelSteps(event, this)) onWheel(-steps);
        event->accept();
        return;
    }
    QToolButton::wheelEvent(event);
}

void KisStudioItemButton::paintEvent(QPaintEvent *event)
{
    if (tint.isValid()) {
        // under the icon and the lit state: a tile of the color, light enough that the icon reads on it
        QPainter under(this);
        under.setRenderHint(QPainter::Antialiasing, true);
        QColor fill = tint;
        fill.setAlphaF(isChecked() ? 0.75 : 0.5);
        under.fillPath(KisModernStyle::squircle(QRectF(rect()).adjusted(2, 2, -2, -2), KisModernStyle::tileRadius), fill);
    }
    QToolButton::paintEvent(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    if (tint.isValid() && picture) {
        // a picture covers the tile: its color as a band along its bottom too
        const QRectF covered(QPointF(rect().center()) - QPointF(iconSize().width(), iconSize().height()) / 2 + QPointF(0.5, 0.5), QSizeF(iconSize()));
        KisStudioTints::paintStripe(&painter, covered, KisModernStyle::cornerRadius + 1, tint);
    }
    if (tweaked && tweaked()) {
        painter.setPen(QPen(palette().color(QPalette::Base), 1.5));
        painter.setBrush(palette().color(QPalette::Highlight));
        painter.drawEllipse(QPointF(width() - 7, 7), 3.5, 3.5);
    }
    if (hasVariants) {
        QColor mark = palette().color(QPalette::ButtonText);
        mark.setAlphaF(isChecked() ? 0.8 : 0.4);
        painter.setPen(Qt::NoPen);
        painter.setBrush(mark);
        const QPointF corner(width() - 5, 5);
        painter.drawPolygon(QPolygonF() << corner << corner - QPointF(5, 0) << corner + QPointF(0, 5));
    }
    if (!showsKey) return;
    QAction *keyed = shortcutAction && !shortcutAction->shortcut().isEmpty() ? shortcutAction.data() : (placeAction ? placeAction() : nullptr);
    if (keyed && !keyed->shortcut().isEmpty()) {
        // a plain letter at rest, a key while pointed at: a column of caps outweighs the icons they belong to.
        // On a color or a picture only the cap reads
        const bool quiet = !underMouse() && !tint.isValid() && !picture && !isChecked() && !KisTouchMode::isActive();
        KisStudioShortcuts::paintBadge(painter, rect(), KisStudioShortcuts::cornerBadgeText(keyed->shortcut()), palette(), quiet);
    }
}

KisStudioGap::KisStudioGap(const QString &name, bool flat, int side, QWidget *parent)
    : QWidget(parent)
    , m_name(name)
    , m_flat(flat)
    , m_side(side)
{
    setRestingSize();
    setAttribute(Qt::WA_Hover);
    setCursor(Qt::PointingHandCursor);
    setProperty("ownContextMenu", true);
    setToolTip(name.isEmpty() ? i18nc("@info:tooltip a gap between groups of tools", "Gap\nDouble-click: name\nDrag off: remove")
                              : name);
}

QFont KisStudioGap::nameFont() const
{
    QFont font = this->font();
    font.setPointSizeF(font.pointSizeF() * 0.66);
    font.setWeight(QFont::DemiBold);
    font.setCapitalization(QFont::AllUppercase);
    font.setLetterSpacing(QFont::PercentageSpacing, 104);
    return font;
}

bool KisStudioGap::fits(const QString &name) const
{
    return QFontMetricsF(nameFont()).horizontalAdvance(name.toUpper()) <= width() - 4;
}

void KisStudioGap::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QColor ink = palette().color(QPalette::WindowText);
    if (m_editor) {
        QColor field = ink;
        field.setAlphaF(0.1);
        painter.setPen(Qt::NoPen);
        painter.setBrush(field);
        painter.drawPath(KisModernStyle::squircle(QRectF(rect()).adjusted(1, 1, -1, -1), 5));
        return;
    }
    if (m_name.isEmpty()) {
        ink.setAlphaF(underMouse() ? 0.4 : 0.14);
        painter.setPen(QPen(ink, 1));
        // across the strip, whichever way it lies
        if (m_flat) painter.drawLine(QPointF(width() / 2.0, 10), QPointF(width() / 2.0, height() - 10));
        else painter.drawLine(QPointF(10, height() / 2.0), QPointF(width() - 10, height() / 2.0));
        return;
    }
    ink.setAlphaF(underMouse() ? 0.85 : 0.5);
    // a stored name too long to fit: tighten the font, then show as many letters as fit
    QFont font = nameFont();
    QString shown = m_name;
    if (!fits(shown)) {
        font.setLetterSpacing(QFont::PercentageSpacing, 96);
        font.setPointSizeF(font.pointSizeF() * 0.9);
        while (shown.size() > 1 && QFontMetricsF(font).horizontalAdvance(shown.toUpper()) > width() - 4) {
            shown.chop(1);
        }
    }
    painter.setFont(font);
    painter.setPen(ink);
    painter.drawText(rect(), Qt::AlignCenter, shown.trimmed());
}

void KisStudioGap::mousePressEvent(QMouseEvent *event)
{
    m_pressPos = event->pos();
    m_dragged = false;
}

void KisStudioGap::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_dragged && isDrag(event, m_pressPos)) {
        m_dragged = true;
        if (onDrag) onDrag();
    }
}

void KisStudioGap::mouseReleaseEvent(QMouseEvent *)
{
    m_dragged = false;
}

void KisStudioGap::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || m_editor) return;
    m_dragged = false;
    startEditing();
}

void KisStudioGap::setRestingSize()
{
    if (!m_flat) {
        setFixedSize(m_side, m_name.isEmpty() ? 14 : 20);
        return;
    }
    const int named = qCeil(QFontMetricsF(nameFont()).horizontalAdvance(m_name.toUpper())) + 10;
    setFixedSize(m_name.isEmpty() ? 14 : qMax(m_side, named), m_side);
}

void KisStudioGap::startEditing()
{
    if (m_flat) setFixedSize(qMax(width(), 64), m_side);
    else setFixedHeight(20);
    m_editor = new QLineEdit(this);
    m_editor->setFrame(false);
    m_editor->setFont(nameFont());
    m_editor->setAlignment(Qt::AlignCenter);
    m_editor->setAttribute(Qt::WA_TranslucentBackground);
    m_editor->setAutoFillBackground(false);
    QPalette palette = m_editor->palette();
    palette.setColor(QPalette::Base, Qt::transparent);
    m_editor->setPalette(palette);
    m_editor->setTextMargins(0, 0, 0, 0);
    m_editor->setContentsMargins(0, 0, 0, 0);
    m_editor->setGeometry(rect());
    m_editor->setMaxLength(16);
    m_editor->setValidator(new FitValidator(this, m_editor));
    m_editor->setText(fits(m_name) ? m_name : QString());
    m_editor->installEventFilter(this);
    QObject::connect(m_editor, &QLineEdit::editingFinished, this, [this]() { finishEditing(true); });
    m_editor->show();
    m_editor->selectAll();
    m_editor->setFocus(Qt::MouseFocusReason);
    update();
}

void KisStudioGap::finishEditing(bool keep)
{
    if (!m_editor) return;
    QLineEdit *editor = m_editor;
    m_editor = nullptr;
    const QString name = editor->text().trimmed();
    editor->removeEventFilter(this);
    // the keys go back to the painter, not to whatever Qt picks next
    if (editor->hasFocus()) KisStudioTools::focusCanvas(this);
    editor->hide();
    editor->deleteLater();
    if (!keep || name == m_name) {
        setRestingSize();
        update();
        return;
    }
    // this rebuilds the strip, deleting this item too
    if (onRename) onRename(name);
}

bool KisStudioGap::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_editor && event->type() == QEvent::KeyPress
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        finishEditing(false);
        return true;
    }
    return QWidget::eventFilter(watched, event);
}
