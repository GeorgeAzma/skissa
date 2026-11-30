/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef KISSTUDIOTINTS_H
#define KISSTUDIOTINTS_H

#include <QColor>
#include <QString>
#include <functional>

#include "kritaui_export.h"

class QMenu;
class QPainter;
class QRectF;
class QWidget;

/// Colors the artist gives items (tools, brushes, pins) to sort and find them at a glance, keyed as Find keys them
/// ("brush:Ink", "slot:paint"): one color per item wherever it shows. Changing one is a step Ctrl+Z takes back.
namespace KisStudioTints
{
KRITAUI_EXPORT QString settingId();
/// \p key's color; invalid when it has none
KRITAUI_EXPORT QColor of(const QString &key);
/// Gives \p key the color \p color, or takes it away (invalid)
KRITAUI_EXPORT void set(const QString &key, const QColor &color);
/// The few colors offered first, far apart in hue
KRITAUI_EXPORT QVector<QColor> offered();
/// A row of the offered colors and "none" for \p key, put in \p menu before its action \p position; \p more opens a full picker
KRITAUI_EXPORT void addRow(QMenu *menu, const QString &key, int position = 0, std::function<void()> more = {});
/// The same row as a widget of \p parent; \p done runs once a color is picked, before it is given
KRITAUI_EXPORT QWidget *makeRow(QWidget *parent, const QString &key, std::function<void()> done, std::function<void()> more = {});
/// A thin stripe of \p color along the bottom of \p tile, clipped to its corners
KRITAUI_EXPORT void paintStripe(QPainter *painter, const QRectF &tile, qreal radius, const QColor &color);
}

#endif
