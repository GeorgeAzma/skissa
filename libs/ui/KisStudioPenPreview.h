/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOPENPREVIEW_H
#define KISSTUDIOPENPREVIEW_H

#include <QPainterPath>
#include <QPointF>
#include <QVector>
#include <QWidget>

#include "kritaui_export.h"

/// What the pen settings do, shown on strokes: a pad to scribble on and the pressure curve's stroke
namespace KisStudioPenPreview
{
/// A stroke as one shape, as wide as the pen pressed at each point, round at its ends
KRITAUI_EXPORT QPainterPath ribbon(const QVector<QPointF> &points, const QVector<qreal> &widths);

/// A pad that draws what the pen does, through the pressure curve and the tilt offset in Settings
KRITAUI_EXPORT QWidget *pad(QWidget *parent);

/// A stroke pressed from nothing to full, as wide as the pressure curve makes it
KRITAUI_EXPORT QWidget *pressureStroke(QWidget *parent);

/// Saved pressure curves to switch between, each drawn as its stroke
KRITAUI_EXPORT QWidget *pressurePresets(QWidget *parent);
}

#endif
