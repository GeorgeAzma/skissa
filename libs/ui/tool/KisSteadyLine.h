/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTEADYLINE_H
#define KISSTEADYLINE_H

#include <QPointF>
#include <QVector>

#include "kritaui_export.h"

/// Where the pen was, as it reported it
struct KisPenSample {
    QPointF pos;
    qreal pressure {1.0};
    qreal time {0.0};
};

/**
 * A hand's line without its tremor. Each point goes onto the smooth curve that best fits the pen's path around it,
 * over the longest stretch such a curve stays close to: long on a sweep, short in a small loop, none at a corner.
 * So shapes keep their size and corners stay sharp, where averaging a trailing line shrinks and rounds them.
 *
 * Paint can't be moved once laid, so a point is laid when the pen is a little ahead of it, or has come to rest.
 * Distances are the hand's: on screen, at any zoom.
 */
class KRITAUI_EXPORT KisSteadyLine
{
public:
    struct Laid {
        QPointF pos;
        /// Which way the line goes there, of length 1; null where that isn't known
        QPointF direction;
    };

    /// \p steadiness from 0 to 1; positions are \p zoom times as far apart on screen
    KisSteadyLine(qreal steadiness, qreal zoom);

    /// Starts at \p pos, which is laid already
    void begin(const QPointF &pos, qreal time);
    /// The pen moved to \p pos at \p time (ms); false when that is no movement, and nothing was added
    bool add(const QPointF &pos, qreal time);
    /// The points the pen is far enough ahead of, one for each added, in the same order
    QVector<Laid> takeReady();
    /// All that is left
    QVector<Laid> takeAll();
    /// Points added and not laid yet
    int waiting() const { return m_path.size() - m_laid; }
    /// Whether the pen has rested long enough at \p time for all that waits to be laid
    bool rested(qreal time) const;
    /// How long the pen rests before that, ms
    qreal patience() const { return m_patience; }

    /// A whole finished \p path steadied, each point with the pen's path on both sides
    static QVector<QPointF> steadied(const QVector<QPointF> &path, qreal steadiness, qreal zoom);

private:
    struct Point {
        QPointF pos;
        qreal time;
        /// How far along the path
        qreal along;
        /// The length of path it stands for
        qreal span;
    };

    qreal fit(int index, int from, int to, QPointF &pos, QPointF &slope) const;
    Laid lay(int index, int last) const;

    QVector<Point> m_path;
    int m_laid {0};
    qreal m_zoom;
    /// How far the curve may stray from the pen, px
    qreal m_stray;
    /// How far ahead the pen gets before a point is laid, px, and how long that may take, ms
    qreal m_ahead;
    qreal m_patience;
};

/**
 * The pen's pressure without its waver, by the same rule: each reading goes onto the straight run of pressure that
 * best fits those around it in time, over the longest stretch it stays close to. A swell keeps its height and place
 * and a quick press stays quick, where a trailing average is late with both.
 *
 * Readings near zero, as a pen gives at the touch and the lift, take the pressure drawn with beside them.
 */
class KRITAUI_EXPORT KisSteadyPressure
{
public:
    /// \p strength from 0 (as the pen says) to 1
    explicit KisSteadyPressure(qreal strength);

    bool evens() const { return m_strength > 0; }
    void add(qreal pressure, qreal time);
    /// The pressure at \p time, from the readings there are by now, before it and after
    qreal at(qreal time) const;

private:
    struct Reading {
        qreal pressure;
        qreal time;
    };

    QVector<Reading> m_readings;
    qreal m_first {1.0};
    qreal m_strength;
    /// How far the run may stray from the readings
    qreal m_stray;
    /// The longest stretch fitted to each side, ms
    qreal m_reach;
};

#endif
