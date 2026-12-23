/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOUNDOPLACE_H
#define KISSTUDIOUNDOPLACE_H

class KisView;

/**
 * What was just changed or picked but lies out of sight is pointed at: an arrow at the edge of the canvas, a press on
 * it going there.
 */
namespace KisStudioUndoPlace
{

/// Call just before \p view's document takes a step back or forth
void watch(KisView *view);

/// Points at \p rect of \p view's image if it is out of sight; if not, an arrow still up goes
void point(KisView *view, const QRect &rect);

}

#endif
