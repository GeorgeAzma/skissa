/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOGROUND_H
#define KISSTUDIOGROUND_H

#include <QColor>

#include "kritaui_export.h"

class QPainter;
class QPalette;
class QRectF;
class QWidget;

/**
 * The interface's one depth: what is worked in (a panel's content, a group of settings) lies on a ground
 * a little deeper than the panel around it. It has no outline and never lies on another ground.
 */
namespace KisStudioGround
{
/// The ground's fill over a panel in \p palette's colors, see-through so glass shows through it
KRITAUI_EXPORT QColor fill(const QPalette &palette);
KRITAUI_EXPORT void paint(QPainter &painter, const QRectF &rect, const QPalette &palette);
/// The grounds of the docked panels \p container holds
void paintDocks(QPainter &painter, const QWidget *container);
}

#endif // KISSTUDIOGROUND_H
