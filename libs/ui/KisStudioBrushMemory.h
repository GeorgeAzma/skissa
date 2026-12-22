/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOBRUSHMEMORY_H
#define KISSTUDIOBRUSHMEMORY_H

#include <QString>

#include <kis_types.h>

#include "kritaui_export.h"

class KisMainWindow;

/**
 * What a brush remembers: its preset's changes (its tip, size, opacity and pen curves, kept by KisStudioBrushTweaks),
 * its smoothing (KisStudioSmoothing) and whether its strokes stay inside the lines, kept here. They stay as the artist
 * left them until the brush is reset.
 */
namespace KisStudioBrushMemory
{
/// The key of the list of brushes with a Stay inside the lines of their own: "file\t1"
KRITAUI_EXPORT QString insideLinesKey();
/// Whether strokes of \p preset stay inside the lines: its own choice, else the setting's
KRITAUI_EXPORT bool insideLines(KisPaintOpPresetSP preset);
/// The setting of the Fill tool's own Stay inside the lines: whether its loops take the line art's areas or what was drawn
KRITAUI_EXPORT QString fillInsideLinesKey();
KRITAUI_EXPORT bool fillInsideLines();
/// Keeps the window's Stay inside the lines command showing the brush in use, and giving it what is chosen; the Fill tool
/// has its own, and with any other tool that doesn't paint it is the setting's (which drawn selections follow)
void watch(KisMainWindow *mainWindow);

/// Whether \p preset has anything a reset takes back
KRITAUI_EXPORT bool isChanged(KisPaintOpPresetSP preset);
/// \p preset as it was saved, without a smoothing or a Stay inside the lines of its own
KRITAUI_EXPORT void reset(KisMainWindow *mainWindow, KisPaintOpPresetSP preset);
}

#endif // KISSTUDIOBRUSHMEMORY_H
