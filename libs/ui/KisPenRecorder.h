/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISPENRECORDER_H
#define KISPENRECORDER_H

#include <QPointF>
#include <QString>

#include "kritaui_export.h"

class KoPointerEvent;

/**
 * Writes the pen's own readings of each stroke (before any curve or smoothing) to a text file on this computer, to tune
 * the smoothing on real strokes. Off unless switched on in Settings. While drawing, a reading only goes into memory;
 * the finished stroke is written by another thread. Two files of at most 32 MB are kept: the newer and the one before.
 */
namespace KisPenRecorder
{
KRITAUI_EXPORT QString settingId();
/// The file written to; there may be an older one beside it, with ".old" added
KRITAUI_EXPORT QString filePath();
/// Whether anything is recorded
KRITAUI_EXPORT bool hasRecording();
KRITAUI_EXPORT void removeRecording();

/// \p pos in image pixels, shown at \p zoom
void begin(const KoPointerEvent *event, const QPointF &pos, qreal zoom);
void add(const KoPointerEvent *event, const QPointF &pos);
void end();
}

#endif // KISPENRECORDER_H
