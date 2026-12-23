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

/**
 * A brush that stays inside the lines (`KisStudioBrushMemory::insideLines`) paints under them: on a layer of line art its
 * strokes go to the Colors layer below, the one fills use (`KisColorDrop::fillTarget`), added when there is none.
 */
namespace KisStudioUnderLines
{
/// Works out, off the window's thread, where a stroke from \p point would go (while the pen hovers)
KRITAUI_EXPORT void prepare(KisImageSP image, KisPaintOpPresetSP preset, KisNodeSP current, const QPoint &point);
/// The layer a stroke of \p preset from \p point paints instead of \p current, or null to paint \p current
KRITAUI_EXPORT KisNodeSP target(KisImageSP image, KisPaintOpPresetSP preset, KisNodeSP current, const QPoint &point);
}

#endif // KISSTUDIOUNDERLINES_H
