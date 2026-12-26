/*
 *  SPDX-FileCopyrightText: 2002 Patrick Julien <freak@codepimps.org>
 *  SPDX-FileCopyrightText: 2004-2008 Boudewijn Rempt <boud@valdyas.org>
 *  SPDX-FileCopyrightText: 2004 Clarence Dang <dang@kde.org>
 *  SPDX-FileCopyrightText: 2004 Adrian Page <adrian@pagenet.plus.com>
 *  SPDX-FileCopyrightText: 2004 Cyrille Berger <cberger@cberger.net>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef KIS_FILTEROP_H_
#define KIS_FILTEROP_H_

#include "kis_brush_based_paintop.h"
#include <KisStandardOptions.h>
#include <KisRotationOption.h>
#include <KisOpacityOption.h>

#include <QPair>
#include <QSet>

class KisFilterConfiguration;
class KisFilterOpSettings;
class KisPaintInformation;
class KisPainter;

class KisFilterOp : public KisBrushBasedPaintOp
{

public:

    KisFilterOp(const KisPaintOpSettingsSP settings, KisPainter * painter, KisNodeSP node, KisImageSP image);
    ~KisFilterOp() override;

    static QList<KoResourceLoadResult> prepareLinkedResources(const KisPaintOpSettingsSP settings, KisResourcesInterfaceSP resourcesInterface);
    static QList<KoResourceLoadResult> prepareEmbeddedResources(const KisPaintOpSettingsSP settings, KisResourcesInterfaceSP resourcesInterface);

protected:

    KisSpacingInformation paintAt(const KisPaintInformation& info) override;

    KisSpacingInformation updateSpacingImpl(const KisPaintInformation &info) const override;

private:

    /// The picture as it was before the stroke, filtered as much as the brush has pressed there at most: going over a
    /// place again doesn't filter it further
    void paintAmount(KisFixedPaintDeviceSP dab, const QRect &rect, qreal amount);
    /// Filters \p rect of the picture into m_filtered, once a stroke
    void ensureFiltered(const QRect &rect);

    KisPaintDeviceSP m_tmpDevice;
    KisSizeOption m_sizeOption;
    KisRotationOption m_rotationOption;
    KisFilterSP m_filter;
    KisFilterConfigurationSP m_filterConfiguration;
    bool m_smudgeMode;

    bool m_byAmount {false};
    KisOpacityOption m_amountOption;
    /// How far each pixel has gone from the picture to the filtered one, alpha8
    KisPaintDeviceSP m_amount;
    KisPaintDeviceSP m_filtered;
    KisPaintDeviceSP m_result;
    /// The tiles of m_filtered that are done
    QSet<QPair<int, int>> m_done;
};

#endif // KIS_FILTEROP_H_
