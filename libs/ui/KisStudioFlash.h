/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOFLASH_H
#define KISSTUDIOFLASH_H

#include "kritaui_export.h"

#include <kis_types.h>

class QWidget;
class KisCanvas2;

/**
 * A change shown where it happened instead of in a message over the picture: the control that holds what changed
 * lights for a moment (the brush chip when the brush is switched by a key, the size when a key changes it). A
 * caller falls back to its message when the control isn't on screen (the bars tucked away, canvas-only mode).
 */
namespace KisStudioFlash
{
/// The widget named \p name in \p from's window, if it is on screen
KRITAUI_EXPORT QWidget *shown(QWidget *from, const char *name);
/// Lights \p target for a moment; false when it isn't on screen
KRITAUI_EXPORT bool flash(QWidget *target);
/// Lights the widget named \p name in \p from's window; false when there is none on screen
KRITAUI_EXPORT bool flash(QWidget *from, const char *name);
/// Shows \p text, a value a key changed, for a moment beside the outline of a brush \p size image pixels wide (the
/// current brush's when 0). It follows the pen and is gone once it touches down. False when the pen isn't over the canvas
KRITAUI_EXPORT bool atPen(KisCanvas2 *canvas, const QString &text, qreal size = 0);
/// Lights the row, in the layer list of \p from's window, of what keeps \p node (the current layer) from being painted
/// on: itself, or the locked or hidden group it is in
KRITAUI_EXPORT void flashBlocked(QWidget *from, KisNodeSP node);
/// \p node itself, or the outermost group around it that is locked or hidden
KRITAUI_EXPORT KisNodeSP blockedBy(KisNodeSP node);
}

#endif
