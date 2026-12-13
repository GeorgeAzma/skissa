/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "KisStudioTimelineHolder.h"

#include <QDockWidget>
#include <QEvent>
#include <QMainWindow>
#include <QMouseEvent>
#include <QPainter>

#include "KisModernStyle.h"
#include "KisStudioGlass.h"

namespace
{
const char *const fitHeightProperty = "studioFitHeight";
const char *const reachProperty = "studioTimelineReach";

QMargins frame()
{
    return QMargins(KisModernStyle::space2, KisModernStyle::space1, KisModernStyle::space2, KisModernStyle::space1);
}

/// The top edge drags the height
bool onEdge(const QPoint &pos)
{
    return pos.y() < frame().top() + KisModernStyle::hairline;
}
}

KisStudioTimelineHolder::KisStudioTimelineHolder(QWidget *canvasArea)
    : QWidget(canvasArea)
    , m_area(canvasArea)
{
    setMouseTracking(true);
    hide();
    canvasArea->installEventFilter(this);
}

KisStudioTimelineHolder::~KisStudioTimelineHolder()
{
    // never take the dock down with it
    if (m_dock && m_dock->parentWidget() == this) m_dock->setParent(window());
    if (m_area) m_area->setProperty(reachProperty, QVariant());
}

void KisStudioTimelineHolder::hold(QDockWidget *dock)
{
    if (!dock || m_dock == dock) return;
    const bool shown = !dock->isHidden();
    m_dock = dock;
    dock->setParent(this);
    KisStudioGlass::setSeeThrough(dock, true);
    dock->installEventFilter(this);
    dock->setVisible(shown);
    setVisible(shown);
    place();
}

void KisStudioTimelineHolder::release(QMainWindow *window)
{
    QDockWidget *dock = m_dock;
    m_dock = nullptr;
    hide();
    setReach(0);
    if (!dock || !window) return;
    dock->removeEventFilter(this);
    const bool shown = !dock->isHidden();
    KisStudioGlass::setSeeThrough(dock, false);
    window->addDockWidget(Qt::BottomDockWidgetArea, dock, Qt::Vertical);
    dock->setVisible(shown);
}

void KisStudioTimelineHolder::place()
{
    if (!m_area || !m_dock) return;
    const QMargins margins = frame();
    const int least = m_dock->minimumSizeHint().height();
    int wanted = m_dragged > 0 ? m_dragged : m_dock->property(fitHeightProperty).toInt();
    if (wanted <= 0) wanted = m_dock->sizeHint().height();
    // never more than half the canvas
    const int dockHeight = qBound(least, wanted, qMax(least, m_area->height() / 2));
    const int height = dockHeight + margins.top() + margins.bottom();
    const int gap = KisModernStyle::space2;
    setGeometry(gap, m_area->height() - gap - height, qMax(0, m_area->width() - 2 * gap), height);
    m_dock->setGeometry(margins.left(), margins.top(), qMax(0, width() - margins.left() - margins.right()), dockHeight);
    setReach(isHidden() ? 0 : height + gap);
}

void KisStudioTimelineHolder::setReach(int reach)
{
    if (reach == m_reach) return;
    m_reach = reach;
    if (m_area) m_area->setProperty(reachProperty, reach);
    if (reachChanged) reachChanged();
}

bool KisStudioTimelineHolder::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_area && event->type() == QEvent::Resize) {
        place();
    } else if (m_dock && watched == m_dock) {
        switch (event->type()) {
        case QEvent::ShowToParent:
            show();
            raise();
            place();
            break;
        case QEvent::HideToParent:
            hide();
            setReach(0);
            break;
        case QEvent::DynamicPropertyChange:
            if (static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == fitHeightProperty) {
                m_dragged = 0;
                place();
            }
            break;
        default:
            break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void KisStudioTimelineHolder::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QPainterPath shape = KisStudioGlass::paint(painter, this, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), KisModernStyle::panelRadius);
    QColor border = palette().color(QPalette::WindowText);
    border.setAlphaF(0.12);
    KisStudioGlass::paintBorder(painter, this, shape, border);
}

void KisStudioTimelineHolder::mousePressEvent(QMouseEvent *event)
{
    // presses on the strip stay on it, never reaching the canvas under it
    event->accept();
    if (!m_dock || !onEdge(event->pos())) return;
    if (event->button() == Qt::RightButton) {
        m_dragged = 0;
        place();
    } else if (event->button() == Qt::LeftButton) {
        m_pressHeight = m_dock->height();
        m_pressY = event->globalPos().y();
    }
}

void KisStudioTimelineHolder::mouseMoveEvent(QMouseEvent *event)
{
    event->accept();
    if (m_pressHeight >= 0 && m_dock) {
        m_dragged = qMax(1, m_pressHeight + m_pressY - event->globalPos().y());
        place();
        return;
    }
    if (onEdge(event->pos())) setCursor(Qt::SizeVerCursor);
    else unsetCursor();
}

void KisStudioTimelineHolder::mouseReleaseEvent(QMouseEvent *event)
{
    event->accept();
    m_pressHeight = -1;
}
