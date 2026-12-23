/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOAIMEDLAYER_H
#define KISSTUDIOAIMEDLAYER_H

#include <functional>

#include <QPoint>

#include <kis_types.h>

#include "kritaui_export.h"

class KisCanvas2;

/**
 * The layer an action aimed at something seen is about (a move, a color or an effect dropped): the current one if it has
 * paint there, else the one that shows most there, which then becomes the current one. Nothing suitable there: the
 * current one. Brush strokes always go to the current layer and don't ask.
 */
namespace KisStudioAimedLayer
{
/**
 * The layer aimed at with \p point (image coordinates). Only paint at least \p least opaque (0 to 255) counts, and only
 * layers \p takes accepts.
 */
KRITAUI_EXPORT KisNodeSP at(KisCanvas2 *canvas, KisNodeSP current, const QPoint &point, quint8 least = 1,
                            const std::function<bool(KisNodeSP)> &takes = {});
/// The paint layer aimed at with \p selection: judged by what is painted in all of it
KRITAUI_EXPORT KisPaintLayerSP in(KisImageSP image, KisNodeSP current, KisSelectionSP selection);
/// Makes \p layer the current one, lit in the layers panel
KRITAUI_EXPORT void makeCurrent(KisCanvas2 *canvas, KisNodeSP layer);
}

#endif // KISSTUDIOAIMEDLAYER_H
