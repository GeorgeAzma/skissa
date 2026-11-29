/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOUNDERLINES_H
#define KISSTUDIOUNDERLINES_H

#include <QPoint>
#include <QString>

#include "kis_types.h"
#include "kritaui_export.h"

class KisMainWindow;
class QWidget;

/**
 * A brush that paints behind line art: on a layer of lines its strokes go to the Colors layer under them, the
 * one fills use (`KisColorDrop::fillTarget`), added when there is none. Kept in the brush (`settingName()`).
 */
namespace KisStudioUnderLines
{
KRITAUI_EXPORT QString settingName();
/// Works out, off the window's thread, where a stroke from \p point would go (while the pen hovers)
KRITAUI_EXPORT void prepare(KisImageSP image, KisPaintOpPresetSP preset, KisNodeSP current, const QPoint &point);
/// The layer a stroke of \p preset from \p point paints instead of \p current, or null to paint \p current
KRITAUI_EXPORT KisNodeSP target(KisImageSP image, KisPaintOpPresetSP preset, KisNodeSP current, const QPoint &point);
/// The brush editor's switch
QWidget *chooser(KisMainWindow *mainWindow, QWidget *parent);
}

#endif // KISSTUDIOUNDERLINES_H
