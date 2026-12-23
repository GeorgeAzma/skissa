/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef SKISSA_HEAL_H
#define SKISSA_HEAL_H

#include <QPolygonF>
#include <QRect>

#include <kis_types.h>

namespace SkissaHeal
{
/// Replaces what a round pen \p width wide covers along \p stroke with what belongs there, judging by its
/// surroundings. Returns the changed area. Any thread.
QRect heal(KisPaintDeviceSP device, const QPolygonF &stroke, qreal width, KisSelectionSP selection);
}

#endif
