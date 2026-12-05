/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef SKISSADISTANCEFILTER_H
#define SKISSADISTANCEFILTER_H

#include <filter/kis_filter.h>

/**
 * Distance: the paint's distance field mapped to color. A band Width wide starting Offset from the edge (negative:
 * inside), fading over Falloff of it and repeated as Rings, colored from its near color to its far color: outlines
 * inside, outside or centered, glows, halos and contour rings. Outside the paint it lies under it, inside over it.
 */
class SkissaDistanceFilter : public KisFilter
{
public:
    SkissaDistanceFilter();

    static KoID distanceId();

    void processImpl(KisPaintDeviceSP device, const QRect &applyRect, const KisFilterConfigurationSP config, KoUpdater *progressUpdater) const override;
    QRect neededRect(const QRect &rect, const KisFilterConfigurationSP config, int lod) const override;
    QRect changedRect(const QRect &rect, const KisFilterConfigurationSP config, int lod) const override;

    KisConfigWidget *createConfigurationWidget(QWidget *parent, const KisPaintDeviceSP dev, bool useForMasks) const override;
    KisFilterConfigurationSP defaultConfiguration(KisResourcesInterfaceSP resourcesInterface) const override;
};

#endif
