/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOPENPANEL_H
#define KISSTUDIOPENPANEL_H

#include <QObject>

#include "kritaui_export.h"

class KisMainWindow;

/**
 * What a pen needs without the keyboard, under the pen: a right press on the canvas with a painting tool opens a
 * small panel of tiles at the pointer (brushes, tools, colors, gradients, commands), arranged by hand: a tile
 * dragged moves, dragged off goes, + adds anything Find knows, and colors, gradients and buttons dropped on it join.
 * Dragged by its edge it stays where it is put (pinned) until a right click on its edge lets it go.
 * Kept as Find keys in `StudioPenPanelItems` (colors as "color:#aarrggbb", gradients as "gradient:" and their XML).
 */
class KRITAUI_EXPORT KisStudioPenPanel : public QObject
{
    Q_OBJECT
public:
    explicit KisStudioPenPanel(KisMainWindow *mainWindow);
    ~KisStudioPenPanel() override;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Private;
    Private *const d;
};

#endif // KISSTUDIOPENPANEL_H
