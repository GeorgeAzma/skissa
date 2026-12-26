/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisSteadyLine.h"

#include <cmath>

namespace {
/// The longest stretch fitted to each side, px
constexpr qreal longestReach = 130.0;
/// How fast that may change along the line
constexpr qreal growth = 3.0;
/// A pen at rest still trembles: less movement than this is none, px
constexpr qreal leastStep = 0.5;

qreal length(const QPointF &v)
{
    return std::hypot(v.x(), v.y());
}

/// By ratios, as differences are felt
qreal between(qreal least, qreal most, qreal amount)
{
    return least * std::pow(most / least, amount);
}
}

KisSteadyLine::KisSteadyLine(qreal steadiness, qreal zoom)
    : m_zoom(qMax<qreal>(zoom, 1e-4))
{
    const qreal amount = qBound<qreal>(0.0, steadiness, 1.0);
    m_stray = between(0.8, 10.0, amount);
    m_ahead = between(5.0, 40.0, amount);
    m_patience = between(30.0, 100.0, amount);
}

void KisSteadyLine::begin(const QPointF &pos, qreal time)
{
    m_path = {{pos * m_zoom, time, 0.0, leastStep}};
    m_laid = 1;
}

bool KisSteadyLine::add(const QPointF &pos, qreal time)
{
    Point &last = m_path.last();
    const QPointF at = pos * m_zoom;
    const qreal step = length(at - last.pos);
    if (!(step >= leastStep)) return false;
    last.span += step / 2;
    m_path.append({at, time, last.along + step, step / 2});
    return true;
}

bool KisSteadyLine::rested(qreal time) const
{
    return waiting() > 0 && time - m_path.last().time >= m_patience;
}

QVector<KisSteadyLine::Laid> KisSteadyLine::takeReady()
{
    QVector<Laid> laid;
    const int last = m_path.size() - 1;
    while (m_laid < last && (m_path[last].along - m_path[m_laid].along >= m_ahead || m_path[last].time - m_path[m_laid].time >= m_patience)) {
        laid << lay(m_laid, last);
        m_laid++;
    }
    return laid;
}

QVector<KisSteadyLine::Laid> KisSteadyLine::takeAll()
{
    QVector<Laid> laid;
    for (; m_laid < m_path.size(); m_laid++) laid << lay(m_laid, m_path.size() - 1);
    return laid;
}

QVector<QPointF> KisSteadyLine::steadied(const QVector<QPointF> &path, qreal steadiness, qreal zoom)
{
    if (path.size() < 3) return path;
    KisSteadyLine line(steadiness, zoom);
    line.begin(path.first(), 0.0);
    for (const QPointF &pos : path) line.add(pos, 0.0);
    QVector<QPointF> points {path.first()};
    Q_FOREACH (const Laid &laid, line.takeAll()) points << laid.pos;
    return points;
}

KisSteadyLine::Laid KisSteadyLine::lay(int index, int last) const
{
    const qreal along = m_path[index].along;
    int from = index;
    int to = index;
    while (from > 0 && along - m_path[from - 1].along <= longestReach) from--;
    while (to < last && m_path[to + 1].along - along <= longestReach) to++;

    // from the longest stretch to the shortest, each counting as far as it fits, until one fits well: choosing a
    // single one would show as a step where the choice changes
    QPointF pos;
    QPointF way;
    qreal left = 1.0;
    for (qreal reach = longestReach; to - from >= 3;) {
        QPointF fitted;
        QPointF slope;
        const qreal share = left * fit(index, from, to, fitted, slope);
        pos += share * fitted;
        way += share * slope;
        left -= share;
        if (left < 1e-3) break;
        const int before = to - from;
        while (to - from == before) {
            reach *= 0.85;
            while (along - m_path[from].along > reach) from++;
            while (m_path[to].along - along > reach) to--;
        }
    }
    // what is too tight for a curve is the pen's own
    const QPointF own = m_path[qMin(index + 1, last)].pos - m_path[qMax(index - 1, 0)].pos;
    if (length(own) > 0) way += left * own / length(own);
    pos += left * m_path[index].pos;

    return {pos / m_zoom, length(way) > 0 ? way / length(way) : QPointF()};
}

/// The least-squares parabola along the path from \p from to \p to, points near \p index counting most: where it puts
/// \p index, and which way it goes there. Returns how well it fits, 0 (the path strays from it) to 1
qreal KisSteadyLine::fit(int index, int from, int to, QPointF &pos, QPointF &slope) const
{
    const Point &center = m_path[index];
    const qreal reach = 1.05 * qMax<qreal>(1.0, qMax(center.along - m_path[from].along, m_path[to].along - center.along));
    qreal s[5] = {0, 0, 0, 0, 0};
    QPointF v[3];
    for (int i = from; i <= to; i++) {
        const Point &point = m_path[i];
        const qreal t = (point.along - center.along) / reach;
        const qreal fade = 1 - t * t;
        const qreal weight = fade * fade * point.span;
        const QPointF offset = point.pos - center.pos;
        const qreal t2 = t * t;
        s[0] += weight;
        s[1] += weight * t;
        s[2] += weight * t2;
        s[3] += weight * t2 * t;
        s[4] += weight * t2 * t2;
        v[0] += weight * offset;
        v[1] += weight * t * offset;
        v[2] += weight * t2 * offset;
    }
    // a touch toward a short straight line, which keeps few points from bending it wildly
    s[2] += 1e-4 * s[0];
    s[4] += 1e-4 * s[0];

    const qreal c0 = s[2] * s[4] - s[3] * s[3];
    const qreal c1 = s[2] * s[3] - s[1] * s[4];
    const qreal c2 = s[1] * s[3] - s[2] * s[2];
    const qreal determinant = s[0] * c0 + s[1] * c1 + s[2] * c2;
    if (!(std::abs(determinant) > 1e-12)) return 0;
    const qreal d1 = s[0] * s[4] - s[2] * s[2];
    const qreal d2 = s[1] * s[2] - s[0] * s[3];
    const qreal e2 = s[0] * s[2] - s[1] * s[1];
    const QPointF a = (v[0] * c0 + v[1] * c1 + v[2] * c2) / determinant;
    const QPointF b = (v[0] * c1 + v[1] * d1 + v[2] * d2) / determinant;
    const QPointF c = (v[0] * c2 + v[1] * d2 + v[2] * e2) / determinant;

    const qreal allowed = m_stray * m_stray;
    qreal sum = 0;
    qreal most = 0;
    for (int i = from; i <= to; i++) {
        const qreal t = (m_path[i].along - center.along) / reach;
        const QPointF off = a + b * t + c * t * t - (m_path[i].pos - center.pos);
        const qreal square = QPointF::dotProduct(off, off);
        if (square > 7 * allowed) return 0;
        most = qMax(most, square);
        sum += square;
    }
    pos = center.pos + a;
    const qreal size = length(b);
    slope = size > 0 ? b / size : QPointF();
    const qreal strays = std::sqrt(qMax(sum / (to - from + 1), most / 7) / allowed);
    return qBound<qreal>(0.0, (1.0 - strays) / 0.4, 1.0);
}
