/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOCLEAR_H
#define KISSTUDIOCLEAR_H

#include <QAction>
#include <QBrush>
#include <QPainter>
#include <QPixmap>
#include <QWidget>

#include <kactioncollection.h>

#include "KisMainWindow.h"

/// The transparent color: brushes, fills and shapes painted with it erase. It is Krita's eraser switch, so its key and
/// everything that asks whether the brush erases go with it; picking a color ends it (KisStudioToolRail).
namespace KisStudioClear
{
inline QAction *action(KisMainWindow *window)
{
    return window ? window->actionCollection()->action(QStringLiteral("erase_action")) : nullptr;
}

inline bool isOn(KisMainWindow *window)
{
    const QAction *clear = action(window);
    return clear && clear->isChecked();
}

inline void toggle(KisMainWindow *window)
{
    if (QAction *clear = action(window)) clear->trigger();
}

/// The checkerboard that stands for it, on \p widget
inline QBrush brush(const QWidget *widget)
{
    const qreal ratio = widget->devicePixelRatioF();
    const int cell = qRound(4 * ratio);
    QPixmap tile(2 * cell, 2 * cell);
    tile.fill(QColor(250, 250, 250));
    QPainter painter(&tile);
    painter.fillRect(0, 0, cell, cell, QColor(190, 190, 190));
    painter.fillRect(cell, cell, cell, cell, QColor(190, 190, 190));
    painter.end();
    QBrush board(tile);
    board.setTransform(QTransform::fromScale(1 / ratio, 1 / ratio));
    return board;
}
}

#endif
