/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOCANVASRING_H
#define KISSTUDIOCANVASRING_H

#include <QWidget>

#include <memory>

#include "KisPopupWidgetInterface.h"

class KisViewManager;
class KisFavoriteResourceManager;

/**
 * What the hand reaches for over the canvas, opened by a right click at the pen: the brushes around a
 * ring, the recent colors inside it, the paint color in the middle (dragged outward or inward, the brush
 * size), and under it undo, redo and the view put straight. The Studio's place of Krita's popup palette.
 */
class KisStudioCanvasRing : public QWidget, public KisPopupWidgetInterface
{
    Q_OBJECT
    Q_INTERFACES(KisPopupWidgetInterface)
public:
    KisStudioCanvasRing(KisViewManager *view, KisFavoriteResourceManager *favorites, QWidget *parent);
    ~KisStudioCanvasRing() override;

    void popup(const QPoint &position) override;
    bool onScreen() override;
    void dismiss() override;

    /// While the right button that opened it is held: lights what the pointer at \p global is over
    void hoverAt(const QPoint &global);
    /// The held button let go at \p global: picks what it is over, or past the brushes the one it points to
    void releaseAt(const QPoint &global);

Q_SIGNALS:
    void finished() override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    void choose(int kind, int index);
    /// Makes the layer painted where it opened current; again, the one below it
    void pickLayerHere();

    struct Private;
    const std::unique_ptr<Private> d;
};

#endif
