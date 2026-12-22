/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioGiveWay.h"

#include <QEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QTabletEvent>
#include <QVector>
#include <QWidget>

#include <KisModernStyle.h>

#include "KisStudioGroups.h"
#include "KisStudioMotion.h"

namespace
{

bool isOverCanvas(const QWidget *widget)
{
    static const QStringList names = {QStringLiteral("studioToolRail"), QStringLiteral("studioPanels"), QStringLiteral("studioFarPanels"),
                                      QStringLiteral("studioTopPill"), QStringLiteral("studioWindowPill"), QStringLiteral("studioWindowHandle"),
                                      QStringLiteral("studioCanvasHud"), QStringLiteral("studioUndoArrow")};
    const QString name = widget->objectName();
    return names.contains(name) || name.startsWith(QLatin1String("studioPanelGroup"))
        || widget->property(KisStudioGroups::orderProperty).isValid();
}

/// Follows the pointer of the one stroke there can be
class Follower : public QObject
{
public:
    void start(QWidget *canvasWidget)
    {
        stop();
        m_canvas = canvasWidget;
        // what lies over the canvas is beside the pages it is in, as the zoom pill is; the classic layout has no pill
        m_area = canvasWidget->parentWidget();
        while (m_area && !m_area->findChild<QWidget *>(QStringLiteral("studioCanvasHud"), Qt::FindDirectChildrenOnly)) m_area = m_area->parentWidget();
        if (m_area) canvasWidget->installEventFilter(this);
    }

    void stop()
    {
        if (m_canvas) m_canvas->removeEventFilter(this);
        m_canvas.clear();
        for (const QPointer<QWidget> &widget : qAsConst(m_clear)) KisStudioMotion::makeWhole(widget);
        m_clear.clear();
    }

    bool isFollowing(const QWidget *canvasWidget) const { return m_canvas == canvasWidget; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched != m_canvas || !m_area) return false;
        if (event->type() == QEvent::TabletMove) reach(static_cast<QTabletEvent *>(event)->pos());
        else if (event->type() == QEvent::MouseMove) reach(static_cast<QMouseEvent *>(event)->pos());
        return false;
    }

private:
    void reach(const QPoint &pos)
    {
        const QPoint at = m_canvas->mapTo(m_area, pos);
        // a little before the line runs under it
        constexpr int early = KisModernStyle::space3;
        for (QObject *child : m_area->children()) {
            auto *widget = qobject_cast<QWidget *>(child);
            if (!widget || !widget->isVisible() || !isOverCanvas(widget)) continue;
            if (!widget->geometry().adjusted(-early, -early, early, early).contains(at) || m_clear.contains(widget)) continue;
            m_clear << widget;
            KisStudioMotion::makeClear(widget);
        }
    }

    QPointer<QWidget> m_canvas;
    QPointer<QWidget> m_area;
    QVector<QPointer<QWidget>> m_clear;
};

} // namespace

void KisStudioGiveWay::stroke(QWidget *canvasWidget, bool on)
{
    static Follower follower;
    if (on && canvasWidget) follower.start(canvasWidget);
    else if (follower.isFollowing(canvasWidget)) follower.stop();
}
