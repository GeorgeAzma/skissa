/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef KISSTUDIOTIMELINEHOLDER_H
#define KISSTUDIOTIMELINEHOLDER_H

#include <QPointer>
#include <QWidget>

#include <functional>

class QDockWidget;
class QMainWindow;

/**
 * The timeline as a glass strip along the bottom of the canvas area, the canvas going on under it. It shows and hides
 * with its dock, is as tall as the timeline asks (the dock's "studioFitHeight") and its top edge drags its height
 * (right click: back to the rows' height). While shown it sets the canvas area's "studioTimelineReach", how far it
 * covers the bottom, so the panels and the view keep above it.
 */
class KisStudioTimelineHolder : public QWidget
{
public:
    KisStudioTimelineHolder(QWidget *canvasArea);
    ~KisStudioTimelineHolder() override;

    /// Called when how far it covers the canvas area changes
    std::function<void()> reachChanged;

    /// Takes \p dock, taken out of the window's dock areas
    void hold(QDockWidget *dock);
    bool holds(QDockWidget *dock) const { return dock && m_dock == dock; }
    /// Gives the dock back to \p window's bottom dock area
    void release(QMainWindow *window);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void place();
    void setReach(int reach);

    QPointer<QWidget> m_area;
    QPointer<QDockWidget> m_dock;
    int m_dragged {0};       ///< a height dragged by hand, lasting until the timeline asks for another
    int m_pressHeight {-1};
    int m_pressY {0};
    int m_reach {0};
};

#endif
