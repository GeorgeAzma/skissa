/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef SKISSA_HEAL_H
#define SKISSA_HEAL_H

#include <QPainterPath>
#include <QPointF>
#include <QRect>
#include <QVector>

#include <kis_types.h>

namespace SkissaHeal
{
/// Where a round pen went and how wide it was there
struct Point {
    QPointF at;
    qreal width;
};

/// What a pen going from \p a to \p b covers, its width changing evenly on the way
QPainterPath covered(const Point &a, const Point &b);

/// Replaces what the pen covered along \p stroke with what belongs there, judging by its surroundings. Returns the
/// changed area. Any thread.
QRect heal(KisPaintDeviceSP device, const QVector<Point> &stroke, KisSelectionSP selection);
}

#endif
