/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOZOOMBUTTON_H
#define KISSTUDIOZOOMBUTTON_H

#include <QPointer>

#include "KisStudioItemButton.h"

class KisMainWindow;
class KisView;

/**
 * The view's zoom as a number, an item for any strip: a click has the ways to look at the picture and the guides, the wheel zooms. On a
 * turned canvas the angle stands under it: a click straightens, the wheel turns.
 */
class KisStudioZoomButton : public KisStudioItemButton
{
public:
    KisStudioZoomButton(KisMainWindow *mainWindow, QWidget *parent);

    /// The name of every one of them, to find whether the zoom is on the screen
    static constexpr const char *name = "studioZoom";
    /// Adds the Zoom command, which does what a click on the number does
    static void addAction(KisMainWindow *mainWindow);

    QSize sizeHint() const override;

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    /// The card of a click: mirrored, gray, squinting, the guides, fit and 100%
    void showView();
    void follow();
    bool isTurned() const;
    /// Whether \p pos is on the angle, not the zoom
    bool onAngle(const QPoint &pos) const;

    KisMainWindow *m_mainWindow;
    QPointer<KisView> m_view;
    QList<QMetaObject::Connection> m_connections;
    QString m_zoom;
    qreal m_angle {0};
    bool m_pressedAngle {false};
};

#endif // KISSTUDIOZOOMBUTTON_H
