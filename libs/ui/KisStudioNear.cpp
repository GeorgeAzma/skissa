/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioNear.h"

#include <QAbstractButton>
#include <QApplication>
#include <QMouseEvent>
#include <QToolBar>
#include <QWheelEvent>

#include <KisModernStyle.h>

#include <limits>

#include "KisStudioBarButtons.h"
#include "KisStudioScrubber.h"
#include "KisStudioToolStrip.h"

namespace
{
/// How far off a control's top or bottom still counts as it
constexpr int reach = KisModernStyle::space2;

bool isEmptySpace(QWidget *widget)
{
    return qobject_cast<QToolBar *>(widget) || dynamic_cast<KisStudioBarButtons *>(widget) || dynamic_cast<KisStudioToolStrip *>(widget)
        || QByteArray(widget->metaObject()->className()) == "QWidget";
}
}

KisStudioNear::KisStudioNear(QWidget *bar)
    : QObject(bar)
    , m_bar(bar)
{
    bar->setAttribute(Qt::WA_Hover);
    bar->installEventFilter(this);
}

void KisStudioNear::watch(QWidget *bar)
{
    new KisStudioNear(bar);
}

QWidget *KisStudioNear::controlAt(QWidget *bar, const QPoint &pos)
{
    QWidget *under = bar->childAt(pos);
    if (!bar->rect().contains(pos) || (under && !isEmptySpace(under))) return nullptr;
    const int aside = dynamic_cast<KisStudioBarButtons *>(under) ? 0 : KisModernStyle::hairline;
    QWidget *nearest = nullptr;
    int distance = std::numeric_limits<int>::max();
    Q_FOREACH (QWidget *control, bar->findChildren<QWidget *>()) {
        if (!control->isVisible() || !control->isEnabled()) continue;
        if (!qobject_cast<QAbstractButton *>(control) && !dynamic_cast<KisStudioScrubber *>(control)) continue;
        const QRect rect(control->mapTo(bar, QPoint()), control->size());
        const int dx = qMax(0, qMax(rect.left() - pos.x(), pos.x() - rect.right()));
        const int dy = qMax(0, qMax(rect.top() - pos.y(), pos.y() - rect.bottom()));
        if (dx > aside || dy > reach || dx + dy >= distance) continue;
        distance = dx + dy;
        nearest = control;
    }
    return nearest;
}

void KisStudioNear::light(QWidget *control)
{
    if (control == m_lit) return;
    if (m_lit) {
        // the pointer went onto the control itself: it is lit on its own account
        const bool onIt = m_lit->rect().contains(m_lit->mapFromGlobal(QCursor::pos()));
        if (!onIt) {
            m_lit->setAttribute(Qt::WA_UnderMouse, false);
            QEvent leave(QEvent::Leave);
            QApplication::sendEvent(m_lit, &leave);
            if (m_lit) m_lit->update();
        }
    }
    m_lit = control;
    if (control) {
        control->setAttribute(Qt::WA_UnderMouse, true);
        const QPointF center = control->rect().center();
        QEnterEvent enter(center, control->mapTo(control->window(), center.toPoint()), control->mapToGlobal(center.toPoint()));
        QApplication::sendEvent(control, &enter);
        control->update();
    }
}

void KisStudioNear::pass(QWidget *control, QMouseEvent *event)
{
    QPoint pos = control->mapFrom(m_bar, event->pos());
    const QRect rect = control->rect();
    // as if on it, while it is still the one pointed at
    if (rect.adjusted(-KisModernStyle::hairline, -reach, KisModernStyle::hairline, reach).contains(pos)) {
        pos = QPoint(qBound(rect.left(), pos.x(), rect.right()), qBound(rect.top(), pos.y(), rect.bottom()));
    }
    QMouseEvent passed(event->type(), pos, control->mapTo(control->window(), pos), event->globalPos(), event->button(), event->buttons(),
                       event->modifiers(), event->source());
    QApplication::sendEvent(control, &passed);
}

bool KisStudioNear::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_bar) return false;
    switch (event->type()) {
    case QEvent::HoverMove:
        if (!m_held) light(controlAt(m_bar, static_cast<QHoverEvent *>(event)->pos()));
        break;
    case QEvent::HoverLeave:
    case QEvent::Leave:
    case QEvent::Hide:
        if (!m_held) light(nullptr);
        break;
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        QWidget *control = m_held ? m_held.data() : controlAt(m_bar, mouse->pos());
        if (!control) break;
        m_held = control;
        pass(control, mouse);
        event->accept();
        return true;
    }
    case QEvent::MouseMove:
    case QEvent::MouseButtonRelease: {
        if (!m_held) break;
        auto *mouse = static_cast<QMouseEvent *>(event);
        QPointer<QWidget> control = m_held;
        if (event->type() == QEvent::MouseButtonRelease && !mouse->buttons()) m_held.clear();
        pass(control, mouse);
        event->accept();
        return true;
    }
    case QEvent::Wheel: {
        auto *wheel = static_cast<QWheelEvent *>(event);
        QWidget *control = controlAt(m_bar, wheel->position().toPoint());
        if (!control) break;
        QWheelEvent passed(QPointF(control->rect().center()), wheel->globalPosition(), wheel->pixelDelta(), wheel->angleDelta(), wheel->buttons(),
                           wheel->modifiers(), wheel->phase(), wheel->inverted(), wheel->source());
        QApplication::sendEvent(control, &passed);
        event->accept();
        return true;
    }
    default:
        break;
    }
    return false;
}
