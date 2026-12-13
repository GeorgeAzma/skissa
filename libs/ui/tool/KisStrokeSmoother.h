/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTROKESMOOTHER_H
#define KISSTROKESMOOTHER_H

#include <QPointF>
#include <QScopedPointer>
#include <QVector>

#include "kritaui_export.h"
#include "kis_smoothing_options.h"

class KoCanvasBase;

/**
 * A line steadied exactly as the brush tool steadies its strokes (KisToolFreehandHelper's weighted smoothing
 * and stabilizer, with the brush's own settings), for lines that aren't painted: a lasso's.
 * Positions are image pixels; the view's zoom scales the distances as it does for the brush.
 */
class KRITAUI_EXPORT KisStrokeSmoother
{
public:
    /// The brush tool's smoothing in \p canvas's view; null when it has none
    static KisSmoothingOptionsSP brushOptions(KoCanvasBase *canvas);

    KisStrokeSmoother(KisSmoothingOptionsSP options, qreal zoom);
    ~KisStrokeSmoother();

    /// The pen touches down at \p pos (image pixels; \p viewPos on screen, for its speed)
    void begin(const QPointF &pos, qreal pressure, const QPointF &viewPos, ulong time);
    /// The line's new points as the pen reaches \p pos
    QVector<QPointF> add(const QPointF &pos, qreal pressure, const QPointF &viewPos, ulong time);
    /// The stabilizer moves on its own clock: its new points since the last call
    QVector<QPointF> poll();
    /// The points that finish the line as the pen lifts
    QVector<QPointF> end();
    /// The pen's whole \p path steadied as much as the line, but centered on the pen rather than trailing it,
    /// so a loop keeps its size and closes where it was drawn
    QVector<QPointF> settle(const QVector<QPointF> &path) const;
    /// Whether poll() must be called every pollInterval() ms while the pen is down
    bool stabilizes() const;
    int pollInterval() const;

private:
    struct Private;
    QScopedPointer<Private> m_d;
};

#endif
