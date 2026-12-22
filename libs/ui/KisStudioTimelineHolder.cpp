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

#include <functional>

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

/// The strip's top edge, held from a little above it to just inside: drags the height, a right click gives the rows' back
class TimelineEdge : public QWidget
{
public:
    /// How far above the strip it reaches
    static constexpr int above = KisModernStyle::space2;

    explicit TimelineEdge(QWidget *area)
        : QWidget(area)
    {
        setCursor(Qt::SizeVerCursor);
        hide();
    }

    std::function<int()> height;
    std::function<void(int height)> dragged;

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        event->accept();
        if (event->button() == Qt::RightButton) dragged(0);
        else if (event->button() == Qt::LeftButton) {
            m_from = height();
            m_pressY = event->globalPos().y();
            update();
        }
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        event->accept();
        if (m_from >= 0) dragged(qMax(1, m_from + m_pressY - event->globalPos().y()));
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        event->accept();
        if (event->button() != Qt::LeftButton) return;
        m_from = -1;
        update();
    }
    void enterEvent(QEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }
    void paintEvent(QPaintEvent *) override
    {
        if (m_from < 0 && !underMouse()) return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor ink = palette().color(QPalette::WindowText);
        ink.setAlphaF(0.6);
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        painter.drawRoundedRect(QRectF(width() / 2.0 - KisModernStyle::space4, above, 2 * KisModernStyle::space4, 3), 1.5, 1.5);
    }

private:
    int m_from {-1};
    int m_pressY {0};
};
}

KisStudioTimelineHolder::KisStudioTimelineHolder(QWidget *canvasArea)
    : QWidget(canvasArea)
    , m_area(canvasArea)
{
    hide();
    canvasArea->installEventFilter(this);
    auto *edge = new TimelineEdge(canvasArea);
    m_edge = edge;
    edge->height = [this]() { return m_dock ? m_dock->height() : 0; };
    edge->dragged = [this](int height) {
        m_dragged = height;
        place();
    };
}

KisStudioTimelineHolder::~KisStudioTimelineHolder()
{
    delete m_edge;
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
    if (m_edge) m_edge->hide();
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
    m_edge->setGeometry(x(), y() - TimelineEdge::above, width(), TimelineEdge::above + margins.top() + KisModernStyle::hairline);
    m_edge->setVisible(!isHidden());
    if (!isHidden()) m_edge->raise();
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
            if (m_edge) m_edge->hide();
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
}
