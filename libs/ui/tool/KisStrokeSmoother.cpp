/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStrokeSmoother.h"

#include <QElapsedTimer>

#include "KisSteadyLine.h"
#include "KisStudioSmoothing.h"

struct KisStrokeSmoother::Private
{
    Private(qreal steadiness, qreal zoom)
        : steadiness(steadiness)
        , zoom(zoom)
        , line(steadiness, zoom)
    {
    }

    /// Below 0: the line is the pen's own
    qreal steadiness;
    qreal zoom;
    KisSteadyLine line;
    QElapsedTimer clock;

    static QVector<QPointF> positions(const QVector<KisSteadyLine::Laid> &laid)
    {
        QVector<QPointF> points;
        points.reserve(laid.size());
        for (const KisSteadyLine::Laid &point : laid) points << point.pos;
        return points;
    }
};

KisSmoothingOptionsSP KisStrokeSmoother::brushOptions(KoCanvasBase *canvas)
{
    return KisStudioSmoothing::brushOptions(canvas);
}

KisStrokeSmoother::KisStrokeSmoother(KisSmoothingOptionsSP options, qreal zoom)
    : m_d(new Private(options && options->smoothingType() == KisSmoothingOptions::STEADY ? options->steadiness() : -1, zoom))
{
}

KisStrokeSmoother::~KisStrokeSmoother()
{
}

void KisStrokeSmoother::begin(const QPointF &pos)
{
    m_d->clock.start();
    m_d->line.begin(pos, 0);
}

QVector<QPointF> KisStrokeSmoother::add(const QPointF &pos)
{
    if (m_d->steadiness < 0) return {pos};
    m_d->line.add(pos, m_d->clock.elapsed());
    return Private::positions(m_d->line.takeReady());
}

QVector<QPointF> KisStrokeSmoother::poll()
{
    return m_d->line.rested(m_d->clock.elapsed()) ? end() : QVector<QPointF>();
}

int KisStrokeSmoother::pollInterval() const
{
    return 15;
}

QVector<QPointF> KisStrokeSmoother::end()
{
    return Private::positions(m_d->line.takeAll());
}

QVector<QPointF> KisStrokeSmoother::settle(const QVector<QPointF> &path) const
{
    return m_d->steadiness < 0 ? path : KisSteadyLine::steadied(path, m_d->steadiness, m_d->zoom);
}
