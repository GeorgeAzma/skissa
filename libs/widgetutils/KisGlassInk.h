/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISGLASSINK_H
#define KISGLASSINK_H

#include <QColor>

#include "kritawidgetutils_export.h"

/**
 * How strong quiet text must be to read on glass over any picture. It follows the glass's own strength rather than the
 * picture of the moment, so text never flickers while the picture under it changes.
 */
namespace KisGlassInk
{
/// How much of the theme's color the glass keeps over a dark and over a bright picture, 0 to 1 (1: no glass)
KRITAWIDGETUTILS_EXPORT void setTint(qreal overDark, qreal overBright);
/// \p ink with its alpha raised where it would not read over the worst picture behind the glass: a white one for light
/// ink, a black one for dark ink. \p window is the glass's color, the current theme's when none is given
KRITAWIDGETUTILS_EXPORT QColor readable(QColor ink, QColor window = QColor());
}

#endif
