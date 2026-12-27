/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef KISQTSMALLSCALE_H
#define KISQTSMALLSCALE_H

namespace KisQtSmallScale
{

/**
 * Lets Qt 5 paint at a scale below 1: QPainter never scales by less than 1, whatever the device's pixel ratio
 * (QPainterPrivate::effectiveDevicePixelRatio()), while layouts and clips do follow it, so everything was drawn too
 * large and cut off. The limit is a single instruction wherever the compiler put that function, and a skipped step in
 * QPainter::begin(); they are taken out of the Qt5Gui this process has loaded, not the file. False, with nothing changed, where it isn't found as expected.
 * Call it before anything paints.
 */
bool allow();

} // namespace KisQtSmallScale

#endif // KISQTSMALLSCALE_H
