/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOTILES_H
#define KISSTUDIOTILES_H

#include <QPainter>
#include <QPalette>

#include <KisModernStyle.h>

#include "KisStudioGlass.h"

/// What stands over the canvas by itself (a tool, a button of the top bar) lies on a tile, with this much room around it
/// for the tile's shadow
constexpr int tileMargin = KisModernStyle::space1;

inline void paintTile(QPainter &painter, const QRect &rect, const QPalette &palette)
{
    const qreal radius = qMin<qreal>(KisModernStyle::tileRadius, rect.height() / 3.0);
    KisStudioGlass::paintShadow(painter, rect, radius, tileMargin, 40, 1);
    QColor ground = palette.color(QPalette::Window);
    ground.setAlphaF(0.86);
    painter.fillPath(KisModernStyle::squircle(rect, radius), ground);
}

/// Set on a widget of a bar whose own widgets each lie on a tile
constexpr const char *tiledProperty = "studioTiled";
/// Between two of them: the room each tile has around its widget, and the gap between the tiles
constexpr int tiledSpacing = 3 * KisModernStyle::space1;
/// The least side of a bar's button, which makes its tile as wide as it is tall, the size of the tools'
constexpr int tiledSide = 32;

#endif
