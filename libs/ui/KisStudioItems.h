/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOITEMS_H
#define KISSTUDIOITEMS_H

#include <functional>

#include "KisStudioFind.h"
#include "kritaui_export.h"

class KisMainWindow;
class QDrag;
class QDropEvent;
class QMimeData;
class QPainter;
class QPainterPath;

/// What every place holding items (rail, brush list, rings) does alike with an item's key, as Find writes keys
namespace KisStudioItems
{
/// A gap between groups of items, its name after the prefix ("space:Inks")
inline QString gapPrefix() { return QStringLiteral("space:"); }
inline QString colorPrefix() { return QStringLiteral("color:"); }
/// The view's zoom and turn, shown as numbers (KisStudioZoomButton)
inline QString zoomKey() { return QStringLiteral("action:studio_zoom"); }
/// The current colors, which saved arrangements may still hold as an item: left out as they are read, the color panel shows them
inline QString colorsKey() { return QStringLiteral("bar:colors"); }
/// The symmetry switch, whose card is the menu of its modes
inline QString symmetryKey() { return QStringLiteral("bar:symmetry"); }
/// What is picked rather than a place to be in: a color, a pattern, a gradient
bool isPicked(const QString &key);
/// Whether \p key has a picture of its own (a brush's stroke, a pattern, a gradient)
bool hasPicture(const QString &key);

/// Whether the color at \p index stands among enough others in a row to be a palette, shown as small drops
bool inPalette(const QStringList &items, int index);

/// A pinned color's icon: a round drop of paint, with a faint edge so white and black show
QIcon dropIcon(const QColor &color);
/// A picture as a rounded tile of \p side
QIcon tileIcon(const QIcon &picture, int side);

/// The key of what \p mime carries: an item, a pattern, or a color; empty for none
QString keyOf(const QMimeData *mime);
/// Whether \p mime carries a color as paint, not as an item: over a button it colors the button
bool isPaint(const QMimeData *mime);

/// The item a strip (the rail, a bar) has let its artist pick up: where from and where it landed
struct Carried {
    const QWidget *from {nullptr};
    int index {-1};
    const QWidget *landed {nullptr};
    /// Dropped with Alt or Ctrl held: the strip it came from keeps it too
    bool copied {false};
};
Carried &carried();
/// The items of \p strip once \p event has dropped \p key before the item at \p to; notes where it landed
QStringList dropped(const QWidget *strip, const QStringList &items, const QString &key, int to, QDropEvent *event);
/// \p items with those of another strip, \p more, before the item at \p to; each is there once, gaps aside
QStringList joined(const QStringList &items, const QStringList &more, int to);
/// Whether \p strip lets go of the item carried from it, its drag having ended with \p done
bool leaves(const QWidget *strip, Qt::DropAction done);
/// Runs \p drag of an item from a strip; returns what the drop did
Qt::DropAction carry(QDrag *drag);
/// Runs drags in place of the system's when set: development tests have no real pointer to drag with
KRITAUI_EXPORT std::function<Qt::DropAction(QDrag *)> &carryInstead();
/// The control \p source itself on a tile of its own, to carry under the pointer
QPixmap lifted(QWidget *source);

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
/// The colors pinned to the tool rail, in their order
KRITAUI_EXPORT QVector<QColor> pinnedColors();
}

#endif // KISSTUDIOITEMS_H
