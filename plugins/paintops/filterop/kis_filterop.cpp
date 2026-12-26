/*
 *  SPDX-FileCopyrightText: 2002 Patrick Julien <freak@codepimps.org>
 *  SPDX-FileCopyrightText: 2004-2008 Boudewijn Rempt <boud@valdyas.org>
 *  SPDX-FileCopyrightText: 2004 Clarence Dang <dang@kde.org>
 *  SPDX-FileCopyrightText: 2004 Adrian Page <adrian@pagenet.plus.com>
 *  SPDX-FileCopyrightText: 2004 Cyrille Berger <cberger@cberger.net>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "kis_filterop.h"

#include <kis_debug.h>

#include <KoColorSpaceRegistry.h>
#include <KoColorTransformation.h>
#include <KoColor.h>
#include <KoCompositeOpRegistry.h>
#include <KoResourceLoadResult.h>

#include <kis_processing_information.h>
#include <filter/kis_filter_registry.h>
#include <filter/kis_filter.h>
#include <filter/kis_filter_configuration.h>
#include <kis_brush.h>
#include <kis_global.h>
#include <kis_painter.h>
#include <kis_paint_device.h>
#include <kis_properties_configuration.h>
#include <kis_selection.h>
#include <kis_filterop_settings.h>
#include <kis_iterator_ng.h>
#include <kis_fixed_paint_device.h>
#include <kis_transaction.h>
#include <kis_lod_transform.h>
#include <kis_spacing_information.h>
#include <KisFilterOptionData.h>
#include <KisRenderedDab.h>
#include <KoColorSpaceMaths.h>
#include <kis_algebra_2d.h>


KisFilterOp::KisFilterOp(const KisPaintOpSettingsSP settings, KisPainter *painter, KisNodeSP node, KisImageSP image)
    : KisBrushBasedPaintOp(settings, painter)
    , m_sizeOption(settings.data())
    , m_rotationOption(settings.data())
    , m_filterConfiguration(0)
    , m_amountOption(settings.data(), node)
{
    Q_UNUSED(image);
    Q_ASSERT(settings);
    Q_ASSERT(painter);

    m_tmpDevice = source()->createCompositionSourceDevice();

    KisFilterOptionData data;
    data.read(settings.data());

    m_filter = KisFilterRegistry::instance()->get(data.filterId);
    if (m_filter) {
        m_filterConfiguration = m_filter->factoryConfiguration(settings->resourcesInterface());
        m_filterConfiguration->fromXML(data.filterConfig);
    }
    m_smudgeMode = data.smudgeMode;

    // Skissa's own; Krita paints such a brush without its pressure
    m_byAmount = !m_smudgeMode && settings->getBool("Filter/byAmount");
    if (m_byAmount) {
        m_amount = new KisPaintDevice(KoColorSpaceRegistry::instance()->alpha8());
        m_filtered = source()->createCompositionSourceDevice();
        m_result = source()->createCompositionSourceDevice();
    }

    m_rotationOption.applyFanCornersInfo(this);
}

KisFilterOp::~KisFilterOp()
{
}

KisSpacingInformation KisFilterOp::paintAt(const KisPaintInformation& info)
{
    if (!painter()) {
        return KisSpacingInformation(1.0);
    }

    if (!m_filter) {
        return KisSpacingInformation(1.0);
    }

    if (!source()) {
        return KisSpacingInformation(1.0);
    }

    KisBrushSP brush = m_brush;
    if (!brush) return KisSpacingInformation(1.0);

    if (! brush->canPaintFor(info))
        return KisSpacingInformation(1.0);

    qreal scale = m_sizeOption.apply(info);
    scale *= KisLodTransform::lodToScale(painter()->device());
    if (checkSizeTooSmall(scale)) return KisSpacingInformation();
    qreal rotation = m_rotationOption.apply(info);
    KisDabShape shape(scale, 1.0, rotation);

    static const KoColorSpace *cs = KoColorSpaceRegistry::instance()->alpha8();
    static KoColor color(Qt::black, cs);

    QRect dstRect;
    KisFixedPaintDeviceSP dab = m_dabCache->fetchDab(cs, color, info.pos(),
                                                     shape,
                                                     info, 1.0,
                                                     &dstRect);

    if (dstRect.isEmpty()) return KisSpacingInformation(1.0);

    QRect dabRect = dab->bounds();

    // sanity check
    Q_ASSERT(dstRect.size() == dabRect.size());


    if (m_byAmount) {
        paintAmount(dab, dstRect, m_amountOption.apply(info));
        return effectiveSpacing(scale, rotation, info);
    }

    // Filter the paint device
    QRect neededRect = m_filter->neededRect(dstRect, m_filterConfiguration, painter()->device()->defaultBounds()->currentLevelOfDetail());

    KisPainter p(m_tmpDevice);
    if (!m_smudgeMode) {
        p.setCompositeOpId(COMPOSITE_COPY);
    }
    p.bitBltOldData(neededRect.topLeft(), source(), neededRect);

    KisTransaction transaction(m_tmpDevice);
    m_filter->process(m_tmpDevice, dstRect, m_filterConfiguration, 0);
    transaction.end();

    painter()->bitBltWithFixedSelection(dstRect.x(), dstRect.y(),
                                        m_tmpDevice, dab,
                                        0, 0,
                                        dstRect.x(), dstRect.y(),
                                        dabRect.width(), dabRect.height());

    painter()->renderMirrorMaskSafe(dstRect, m_tmpDevice, 0, 0, dab,
                                    !m_dabCache->needSeparateOriginal());

    return effectiveSpacing(scale, rotation, info);
}

void KisFilterOp::ensureFiltered(const QRect &rect)
{
    constexpr int tile = 64;
    const int level = painter()->device()->defaultBounds()->currentLevelOfDetail();
    for (int row = KisAlgebra2D::divideFloor(rect.top(), tile); row <= KisAlgebra2D::divideFloor(rect.bottom(), tile); row++) {
        // the tiles beside each other in one go: each piece reads a margin round it
        QRect piece;
        const int last = KisAlgebra2D::divideFloor(rect.right(), tile);
        for (int column = KisAlgebra2D::divideFloor(rect.left(), tile); column <= last + 1; column++) {
            const QPair<int, int> key(column, row);
            if (column <= last && !m_done.contains(key)) {
                m_done.insert(key);
                piece |= QRect(column * tile, row * tile, tile, tile);
                continue;
            }
            if (piece.isEmpty()) continue;
            const QRect needed = m_filter->neededRect(piece, m_filterConfiguration, level);
            KisPainter before(m_tmpDevice);
            before.setCompositeOpId(COMPOSITE_COPY);
            before.bitBltOldData(needed.topLeft(), source(), needed);
            before.end();
            {
                KisTransaction transaction(m_tmpDevice);
                m_filter->process(m_tmpDevice, piece, m_filterConfiguration, 0);
                transaction.end();
            }
            KisPainter::copyAreaOptimized(piece.topLeft(), m_tmpDevice, m_filtered, piece);
            piece = QRect();
        }
    }
}

void KisFilterOp::paintAmount(KisFixedPaintDeviceSP dab, const QRect &rect, qreal amount)
{
    const int most = qRound(255 * qBound<qreal>(0.0, amount, 1.0));
    if (most == 0) return;

    KisRenderedDab touch(new KisFixedPaintDevice(*dab));
    touch.offset = rect.topLeft();
    auto paint = [&]() {
        const QRect area = touch.realBounds();
        ensureFiltered(area);

        KisFixedPaintDeviceSP mask = touch.device;
        QByteArray before(area.width() * area.height(), 0);
        quint8 *sofar = reinterpret_cast<quint8 *>(before.data());
        m_amount->readBytes(sofar, area);
        quint8 *here = mask->data();
        // the mask itself is needed again for the next mirrored one
        for (int i = 0; i < before.size(); i++) sofar[i] = qMax<quint8>(sofar[i], KoColorSpaceMaths<quint8>::multiply(here[i], most));
        m_amount->writeBytes(sofar, area);

        KisFixedPaintDeviceSP share = new KisFixedPaintDevice(mask->colorSpace());
        share->setRect(QRect(QPoint(), area.size()));
        share->lazyGrowBufferWithoutInitialization();
        memcpy(share->data(), sofar, before.size());

        KisPainter mix(m_result);
        mix.setCompositeOpId(COMPOSITE_COPY);
        mix.bitBltOldData(area.topLeft(), source(), area);
        mix.bitBltWithFixedSelection(area.x(), area.y(), m_filtered, share, 0, 0, area.x(), area.y(), area.width(), area.height());
        mix.end();

        painter()->setOpacityToUnit();
        painter()->setCompositeOpId(COMPOSITE_COPY);
        painter()->bitBlt(area.topLeft(), m_result, area);
    };

    paint();
    const bool across = painter()->hasHorizontalMirroring();
    const bool down = painter()->hasVerticalMirroring();
    if (across) {
        painter()->mirrorDab(Qt::Horizontal, &touch);
        paint();
    }
    if (down) {
        painter()->mirrorDab(Qt::Vertical, &touch);
        paint();
    }
    if (across && down) {
        painter()->mirrorDab(Qt::Horizontal, &touch);
        paint();
    }
}

KisSpacingInformation KisFilterOp::updateSpacingImpl(const KisPaintInformation &info) const
{
    const qreal scale = m_sizeOption.apply(info) * KisLodTransform::lodToScale(painter()->device());
    const qreal rotation = m_rotationOption.apply(info);
    return effectiveSpacing(scale, rotation, info);
}

QList<KoResourceLoadResult> KisFilterOp::prepareLinkedResources(const KisPaintOpSettingsSP settings, KisResourcesInterfaceSP resourcesInterface)
{
    QList<KoResourceLoadResult> resources = KisBrushBasedPaintOp::prepareLinkedResources(settings, resourcesInterface);

    KisFilterOptionData data;
    data.read(settings.data());

    KisFilterSP filter = KisFilterRegistry::instance()->get(data.filterId);
    if (filter) {
        KisFilterConfigurationSP config = filter->factoryConfiguration(settings->resourcesInterface());
        config->fromXML(data.filterConfig);
        resources << config->linkedResources(resourcesInterface);
    }

    return resources;
}

QList<KoResourceLoadResult> KisFilterOp::prepareEmbeddedResources(const KisPaintOpSettingsSP settings, KisResourcesInterfaceSP resourcesInterface)
{
    QList<KoResourceLoadResult> resources = KisBrushBasedPaintOp::prepareEmbeddedResources(settings, resourcesInterface);

    KisFilterOptionData data;
    data.read(settings.data());

    KisFilterSP filter = KisFilterRegistry::instance()->get(data.filterId);
    if (filter) {
        KisFilterConfigurationSP config = filter->factoryConfiguration(settings->resourcesInterface());
        config->fromXML(data.filterConfig);
        resources << config->embeddedResources(resourcesInterface);
    }

    return resources;
}
