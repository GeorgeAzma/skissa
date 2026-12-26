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
 * A line steadied as the brush tool steadies its strokes (KisSteadyLine, with the brush's own amount), for lines that
 * aren't painted: a lasso's, a push's. Positions are image pixels; the view's zoom makes distances the hand's.
 */
class KRITAUI_EXPORT KisStrokeSmoother
{
public:
    /// The brush tool's smoothing in \p canvas's view; null when it has none
    static KisSmoothingOptionsSP brushOptions(KoCanvasBase *canvas);

    KisStrokeSmoother(KisSmoothingOptionsSP options, qreal zoom);
    ~KisStrokeSmoother();

    /// The pen touches down at \p pos
    void begin(const QPointF &pos);
    /// The line's new points as the pen reaches \p pos
    QVector<QPointF> add(const QPointF &pos);
    /// The new points once the pen rests: to ask every pollInterval() ms while it is down
    QVector<QPointF> poll();
    int pollInterval() const;
    /// The points that finish the line as the pen lifts
    QVector<QPointF> end();
    /// The pen's whole \p path steadied as much as the line, with nothing trailing
    QVector<QPointF> settle(const QVector<QPointF> &path) const;

private:
    struct Private;
    QScopedPointer<Private> m_d;
};

#endif
