/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStrokeSmoother.h"

#include <QElapsedTimer>
#include <QQueue>
#include <QVector2D>
#include <QtMath>

#include <kis_paint_information.h>

#include "KisStudioSmoothing.h"
#include "kis_config.h"
#include "kis_speed_smoother.h"
#include "kis_stabilized_events_sampler.h"

struct KisStrokeSmoother::Private
{
    KisSmoothingOptionsSP options;
    qreal zoom {1.0};
    qreal maxSpeed {30.0};
    KisSpeedSmoother speed;
    QElapsedTimer clock;
    KisPaintInformation previous;
    QVector<KisPaintInformation> history;
    QVector<qreal> distanceHistory;
    QQueue<KisPaintInformation> deque;
    KisStabilizedEventsSampler sampler;
    qreal speedSum {0.0};
    int speedCount {0};

    KisSmoothingOptions::SmoothingType type() const
    {
        return options ? options->smoothingType() : KisSmoothingOptions::NO_SMOOTHING;
    }

    KisPaintInformation info(const QPointF &pos, qreal pressure, const QPointF &viewPos, ulong time)
    {
        const qreal drawingSpeed = qMin(1.0, speed.getNextSpeed(viewPos, time) / maxSpeed);
        speedSum += drawingSpeed;
        speedCount++;
        return KisPaintInformation(pos, pressure, 0, 0, 0, 0, 1.0, clock.elapsed(), drawingSpeed);
    }

    // as KisToolFreehandHelper::Private::effectiveSmoothnessDistance
    qreal smoothnessDistance(qreal drawingSpeed) const
    {
        const qreal coefficient = (type() == KisSmoothingOptions::STABILIZER) ^ options->useScalableDistance()
            ? 1.0 / zoom : 1.0;
        return coefficient * ((1.0 - drawingSpeed) * options->smoothnessDistanceMax()
                              + drawingSpeed * options->smoothnessDistanceMin());
    }

    // the brush's weighted smoothing (KisToolFreehandHelper::paint)
    QPointF weighted(KisPaintInformation info)
    {
        const QPointF prevPos = history.isEmpty() ? previous.pos() : history.last().pos();
        distanceHistory.append(QVector2D(info.pos() - prevPos).length());
        history.append(info);
        if (history.size() > 3) {
            const qreal sigma = smoothnessDistance(previous.drawingSpeed()) / 3.0;
            const qreal gaussianWeight = 1 / (std::sqrt(2 * M_PI) * sigma);
            const qreal gaussianWeight2 = sigma * sigma;
            qreal distanceSum = 0.0;
            qreal scaleSum = 0.0;
            qreal baseRate = 0.0;
            qreal x = 0.0;
            qreal y = 0.0;
            for (int i = history.size() - 1; i >= 0; i--) {
                qreal rate = 0.0;
                const KisPaintInformation &nextInfo = history.at(i);
                qreal distance = distanceHistory.at(i);
                if (i < history.size() - 1) {
                    qreal pressureGrad = nextInfo.pressure() - history.at(i + 1).pressure();
                    if (pressureGrad > 0.0) {
                        pressureGrad *= 40.0 * options->tailAggressiveness() * (1.0 - nextInfo.pressure());
                        distance += pressureGrad * 3.0 * sigma;
                    }
                }
                if (gaussianWeight2 != 0.0) {
                    distanceSum += distance;
                    rate = gaussianWeight * std::exp(-distanceSum * distanceSum / (2 * gaussianWeight2));
                }
                if (history.size() - i == 1) {
                    baseRate = rate;
                } else if (baseRate / rate > 100) {
                    break;
                }
                scaleSum += rate;
                x += rate * nextInfo.pos().x();
                y += rate * nextInfo.pos().y();
            }
            if (scaleSum != 0.0) {
                x /= scaleSum;
                y /= scaleSum;
            }
            if ((x != 0.0 && y != 0.0) || (x == info.pos().x() && y == info.pos().y())) {
                info.setPos(QPointF(x, y));
                history.last() = info;
            }
        }
        previous = info;
        return info.pos();
    }

    // the brush's stabilizer (KisToolFreehandHelper::stabilizerPollAndPaint)
    QVector<QPointF> stabilized()
    {
        QVector<QPointF> points;
        KisStabilizedEventsSampler::iterator it;
        KisStabilizedEventsSampler::iterator end;
        std::tie(it, end) = sampler.range();
        for (; it != end; ++it) {
            const KisPaintInformation sampled = *it;
            if (options->useDelayDistance()) {
                const qreal reach = options->delayDistance() / zoom;
                if (!(QLineF(sampled.pos(), previous.pos()).length() > reach)) {
                    if (deque.head().pos() != previous.pos()) {
                        for (KisPaintInformation &queued : deque) queued = previous;
                    }
                    continue;
                }
            }
            QPointF mean = sampled.pos();
            for (int i = 1; i < deque.size(); i++) {
                const qreal k = qreal(i) / (i + 1);
                mean = (1 - k) * deque.at(i).pos() + k * mean;
            }
            KisPaintInformation next(sampled);
            next.setPos(mean);
            points << mean;
            previous = next;
            deque.dequeue();
            deque.enqueue(sampled);
        }
        sampler.clear();
        return points;
    }
};

KisSmoothingOptionsSP KisStrokeSmoother::brushOptions(KoCanvasBase *canvas)
{
    return KisStudioSmoothing::brushOptions(canvas);
}

KisStrokeSmoother::KisStrokeSmoother(KisSmoothingOptionsSP options, qreal zoom)
    : m_d(new Private)
{
    m_d->options = options;
    m_d->zoom = qMax(zoom, 0.0001);
    m_d->maxSpeed = qMax(1, KisConfig(true).readEntry("maxAllowedSpeedValue", 30));
}

KisStrokeSmoother::~KisStrokeSmoother()
{
}

void KisStrokeSmoother::begin(const QPointF &pos, qreal pressure, const QPointF &viewPos, ulong time)
{
    m_d->speed.clear();
    m_d->clock.start();
    m_d->speedSum = 0.0;
    m_d->speedCount = 0;
    m_d->history.clear();
    m_d->distanceHistory.clear();
    m_d->previous = m_d->info(pos, pressure, viewPos, time);
    if (stabilizes()) {
        const int sampleSize = qMax(3, qRound(m_d->smoothnessDistance(m_d->previous.drawingSpeed())));
        m_d->deque.clear();
        for (int i = 0; i < sampleSize; i++) m_d->deque.enqueue(m_d->previous);
        m_d->sampler.clear();
        m_d->sampler.addEvent(m_d->previous);
    }
}

QVector<QPointF> KisStrokeSmoother::add(const QPointF &pos, qreal pressure, const QPointF &viewPos, ulong time)
{
    const KisPaintInformation info = m_d->info(pos, pressure, viewPos, time);
    switch (m_d->type()) {
    case KisSmoothingOptions::WEIGHTED_SMOOTHING:
        if (m_d->options->smoothnessDistanceMin() > 0.0 || m_d->options->smoothnessDistanceMax() > 0.0) {
            return {m_d->weighted(info)};
        }
        break;
    case KisSmoothingOptions::STABILIZER:
        m_d->sampler.addEvent(info);
        return {};
    default:
        break;
    }
    m_d->previous = info;
    return {info.pos()};
}

QVector<QPointF> KisStrokeSmoother::poll()
{
    return stabilizes() ? m_d->stabilized() : QVector<QPointF>();
}

QVector<QPointF> KisStrokeSmoother::end()
{
    if (!stabilizes() || !m_d->options->finishStabilizedCurve()) return {};
    QVector<QPointF> points = m_d->stabilized();
    m_d->sampler.addFinishingEvent(m_d->deque.size());
    points += m_d->stabilized();
    return points;
}

QVector<QPointF> KisStrokeSmoother::settle(const QVector<QPointF> &path) const
{
    const int n = path.size();
    if (n < 3 || m_d->type() == KisSmoothingOptions::NO_SMOOTHING || !m_d->options) return path;

    QVector<qreal> along(n, 0.0);
    for (int i = 1; i < n; i++) along[i] = along[i - 1] + QLineF(path[i - 1], path[i]).length();
    const qreal length = along.last();
    if (length <= 0.0) return path;

    qreal sigma = 0.0;
    if (m_d->type() == KisSmoothingOptions::WEIGHTED_SMOOTHING) {
        sigma = m_d->smoothnessDistance(m_d->speedCount ? m_d->speedSum / m_d->speedCount : 0.0) / 3.0;
    } else {
        // the stabilizer averages its last samples in time: as far along the path as the pen went meanwhile
        const qreal window = m_d->smoothnessDistance(0.0) * pollInterval();
        sigma = window * length / qMax<qreal>(1, m_d->clock.elapsed()) / std::sqrt(12.0);
    }
    if (sigma < 0.5) return path;

    // a path ending where it began is a loop: it is steadied across the join too
    const qreal gap = QLineF(path.last(), path.first()).length();
    const bool loop = gap < 3 * sigma;
    const qreal period = length + gap;
    const qreal reach = 3 * sigma;

    QVector<QPointF> settled(n);
    for (int i = 0; i < n; i++) {
        QPointF sum;
        qreal weights = 0.0;
        for (int j = 0; j < n; j++) {
            qreal d = std::abs(along[j] - along[i]);
            if (loop) d = qMin(d, period - d);
            if (d > reach) continue;
            // each point stands for the stretch of path around it
            const qreal span = 0.5 * ((j + 1 < n ? along[j + 1] : along[j]) - (j > 0 ? along[j - 1] : along[j])) + 1e-3;
            const qreal w = span * std::exp(-d * d / (2 * sigma * sigma));
            sum += w * path[j];
            weights += w;
        }
        settled[i] = weights > 0.0 ? sum / weights : path[i];
    }
    return settled;
}

bool KisStrokeSmoother::stabilizes() const
{
    return m_d->type() == KisSmoothingOptions::STABILIZER;
}

int KisStrokeSmoother::pollInterval() const
{
    return qMax(1, KisConfig(true).stabilizerSampleSize());
}
