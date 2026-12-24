/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOREOPEN_H
#define KISSTUDIOREOPEN_H

#include <filter/kis_filter_configuration.h>
#include <kis_types.h>

#include "kritaui_export.h"
#include "tool/strokes/kis_filter_stroke_strategy.h"

class KisMainWindow;

/**
 * An effect just applied to a layer can be opened again, from the pixels before it, until the layer changes in any
 * other way. Nothing of it is saved: the layer holds the effect's pixels, as always.
 */
namespace KisStudioReopen
{
struct Applied {
    KisNodeWSP node;
    KisFilterConfigurationSP config;
    /// The layer without the effect, its tiles shared with the undo history
    KisPaintDeviceSP before;
    KisSelectionSP selection;
    int selectionSequence {0};
    QPoint offset;
    int frame {0};
    KisFilterStrokeStrategy::OutcomeSP outcome;
};

void remember(const Applied &applied);
/// The effect on \p node that can be opened again, its config null when there is none
Applied on(KisNodeSP node);
/// Its name; empty when there is none
KRITAUI_EXPORT QString nameOn(KisNodeSP node);
KRITAUI_EXPORT void open(KisMainWindow *window, KisNodeSP node);
}

#endif // KISSTUDIOREOPEN_H
