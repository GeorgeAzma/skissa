/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOGUIDES_H
#define KISSTUDIOGUIDES_H

#include <Qt>

class KisMainWindow;
class KisTool;
class KoCanvasBase;
class QPointF;
class QWidget;

/**
 * What helps the hand draw: symmetry, guides (Krita's painting assistants) and the grid, in one panel of pictures.
 * No tool of its own: the brush stays in hand, and the guides' handles answer only while the panel is open or
 * Transform is in use, so no stroke catches one.
 */
namespace KisStudioGuides
{
/// Opens the panel beside \p anchor (or its button, wherever that is)
void open(KisMainWindow *window, QWidget *anchor = nullptr, Qt::Edge edge = Qt::BottomEdge);
/// The guides' handles answer or not, as the panel and the tool in use ask
void sync(KisMainWindow *window);
/// What takes a press at \p documentPoint instead of the tool in use; null: nothing
KisTool *toolAt(KoCanvasBase *canvas, const QPointF &documentPoint, bool linesToo = false);
/// Whether symmetry is on or guides show
bool isOn(KisMainWindow *window);
}

#endif // KISSTUDIOGUIDES_H
