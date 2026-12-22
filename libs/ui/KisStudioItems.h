/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOITEMS_H
#define KISSTUDIOITEMS_H

#include "KisStudioFind.h"
#include "kritaui_export.h"

class KisMainWindow;
class QPainter;
class QPainterPath;

/// What every place holding items (rail, brush list, rings) does alike with an item's key, as Find writes keys
namespace KisStudioItems
{
/// Looks up \p key: anything Find knows, or a color ("color:#rrggbb"); false when it isn't there (yet)
bool find(KisMainWindow *window, const QString &key, KisStudioFind::Item *item);
void run(KisMainWindow *window, const QString &key);
/// Whether the item is what is in use now: the tool in hand, a switch that is on
bool isOn(KisMainWindow *window, const KisStudioFind::Item &item);

enum State {
    Resting = 0,
    Hovered = 1,
    Pressed = 2,
    On = 4,
};
/// Draws the item in \p shape: its own color, the ground of its \p state, its picture (a drop for a color)
void paint(QPainter &painter, const KisStudioFind::Item &item, const QPainterPath &shape, const QColor &ink, int state);
/// A drop of the paint \p color, in the middle of \p shape
void paintDrop(QPainter &painter, const QPainterPath &shape, const QColor &color, const QColor &ink);

/// The colors pinned to the tool rail become \p colors (a dozen of them at most, taken evenly), where the first pinned one was
KRITAUI_EXPORT void pinColors(const QVector<QColor> &colors);
}

#endif // KISSTUDIOITEMS_H
