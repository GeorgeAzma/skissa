/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOUNDOPLACE_H
#define KISSTUDIOUNDOPLACE_H

class KisView;

/**
 * An undo or redo that changes only what is out of sight points at it: an arrow at the edge of the canvas, a press on
 * it going there.
 */
namespace KisStudioUndoPlace
{

/// Call just before \p view's document takes a step back or forth
void watch(KisView *view);

}

#endif
