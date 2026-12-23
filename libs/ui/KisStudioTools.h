/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOTOOLS_H
#define KISSTUDIOTOOLS_H

#include <QString>

#include "kritaui_export.h"

class KisMainWindow;
class KisViewManager;
class KoToolManager;
class QWidget;

/// The tools of a window: Krita keeps a tool manager per window (its view manager's)
namespace KisStudioTools
{
/// The tool manager of \p window, or of the window in use; null when there is none
KRITAUI_EXPORT KoToolManager *manager(KisMainWindow *window = nullptr);
/// The id of the tool in use there; empty when there is no window
KRITAUI_EXPORT QString activeToolId(KisMainWindow *window = nullptr);
/// Switches that window to the tool \p id
KRITAUI_EXPORT void switchTo(const QString &id, KisMainWindow *window = nullptr);
/// Switches to the tool \p id in the middle of a stroke, which goes on in that tool
KRITAUI_EXPORT void handOver(const QString &id);
/// Opens Transform's box on the layers just pasted or dropped in
KRITAUI_EXPORT void takeInHand(KisViewManager *manager);
/// Whether a stroke is being handed over: the input keeps it running
KRITAUI_EXPORT bool isHandingOver();
/// A brush was picked to paint with: from a tool that doesn't paint (a selection, Move), to the brush tool
KRITAUI_EXPORT void brushPicked(KisMainWindow *window = nullptr);
/**
 * Gives the keys back to the canvas of the window \p from is in (or of the window in use): after a field is done
 * with, or a panel holding the focus goes, so that the painter's keys (B, E, Space, Tab) reach the canvas again
 */
KRITAUI_EXPORT void focusCanvas(QWidget *from = nullptr);
}

#endif // KISSTUDIOTOOLS_H
