/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef SKISSADISTANCEFILTER_H
#define SKISSADISTANCEFILTER_H

#include <QColor>
#include <QPair>
#include <QVector>

#include <filter/kis_filter.h>

/**
 * Distance: the paint's distance field mapped through one ramp of colors and alphas, laid from From to To pixels off
 * the edge (below zero: inside) and repeated or not. Outlines, glows, shadows and contour rings are shapes of that
 * ramp. Outside the paint it lies under it, inside over it.
 */
class SkissaDistanceFilter : public KisFilter
{
public:
    SkissaDistanceFilter();

    static KoID distanceId();

    /// The ramp's stops, kept as "position #aarrggbb" separated by ";"
    static QVector<QPair<qreal, QColor>> stopsOf(const KisPropertiesConfiguration &config);
    static QString rampOf(const QVector<QPair<qreal, QColor>> &stops);

    void processImpl(KisPaintDeviceSP device, const QRect &applyRect, const KisFilterConfigurationSP config, KoUpdater *progressUpdater) const override;
    QRect neededRect(const QRect &rect, const KisFilterConfigurationSP config, int lod) const override;
    QRect changedRect(const QRect &rect, const KisFilterConfigurationSP config, int lod) const override;

    KisFilterConfigurationSP defaultConfiguration(KisResourcesInterfaceSP resourcesInterface) const override;
};

#endif
