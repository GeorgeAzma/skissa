/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOCANVASHUD_H
#define KISSTUDIOCANVASHUD_H

#include <QWidget>

#include <memory>

class KisMainWindow;

/**
 * A pill over the canvas (its bottom-right corner, until dragged elsewhere) with the modes that are on and change what a
 * stroke does or what is seen, each a click to turn off, and the progress of long operations. With none it isn't there.
 * It also makes the view's commands (value view, squint, compare, fit). Zoom is an item (KisStudioZoomButton).
 */
class KisStudioCanvasHud : public QWidget
{
    Q_OBJECT
public:
    explicit KisStudioCanvasHud(KisMainWindow *mainWindow);
    ~KisStudioCanvasHud() override;

    /// Borrows the status bar's progress bar while active and returns it when deactivated
    void setActive(bool active);
    /// Where it was dragged to, or the nearest place free of the bars, the tool rail and the panels
    void reposition();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    void viewChanged();
    /// Shows the badge of each mode that is on and hides the rest
    void updateBadges();
    void updateZoom(qreal zoom);
    /// The pill follows a drag begun on it or on one of its own buttons; true while it does
    bool drag(QMouseEvent *event, QWidget *from);

    struct Private;
    const std::unique_ptr<Private> d;
};

#endif // KISSTUDIOCANVASHUD_H
