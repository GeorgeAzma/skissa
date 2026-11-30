/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOSTEPNAME_H
#define KISSTUDIOSTEPNAME_H

#include "kritaui_export.h"

#include <QString>

/**
 * A step of the undo history named as an artist would say what they did: "Stroke", not "Freehand Brush Stroke";
 * "Rename layer", not "Node Rename". Names it doesn't know are shown in sentence case.
 */
namespace KisStudioStepName
{
/// \p text as Krita names the step; \p merged steps made into one (0 for a single one)
KRITAUI_EXPORT QString of(const QString &text, int merged = 0);
}

#endif
