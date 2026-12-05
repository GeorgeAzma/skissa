/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "SkissaDistanceFilter.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <QColor>

#include "KisColorMath.h"
#include <filter/kis_filter_category_ids.h>
#include <filter/kis_filter_configuration.h>
#include <kis_lod_transform.h>
#include <kis_paint_device.h>
#include <klocalizedstring.h>

#include "SkissaDetailWidget.h"
#include "SkissaPixels.h"
#include "SkissaShape.h"

namespace
{
struct Settings {
    float offset {0};
    float width {4};
    float falloff {0};
    int rings {1};
    QColor near {Qt::black};
    QColor far {Qt::black};

    static Settings from(const KisPropertiesConfiguration &config, qreal scale)
    {
        Settings s;
        s.offset = float(config.getDouble("offset", 0) * scale);
        s.width = float(std::max(0.0, config.getDouble("width", 4)) * scale);
        s.falloff = float(std::clamp(config.getDouble("falloff", 0), 0.0, 1.0));
        s.rings = std::clamp(int(std::lround(config.getDouble("rings", 1))), 1, 32);
        const QColor near(config.getString("near", QStringLiteral("#ff000000")));
        const QColor far(config.getString("far", QStringLiteral("#ff000000")));
        if (near.isValid()) s.near = near;
        if (far.isValid()) s.far = far;
        return s;
    }

    /// How far past the edge it reaches, either way
    int reach() const
    {
        return int(std::ceil(std::abs(offset) + width * (2 * rings - 1))) + 2;
    }
};

void linearOf(const QColor &color, float *to)
{
    to[0] = float(KisColorMath::toLinear(color.redF()));
    to[1] = float(KisColorMath::toLinear(color.greenF()));
    to[2] = float(KisColorMath::toLinear(color.blueF()));
    to[3] = float(color.alphaF());
}
} // namespace

SkissaDistanceFilter::SkissaDistanceFilter()
    : KisFilter(distanceId(), FiltersCategoryArtisticId, i18nc("@action effect", "&Distance..."))
{
    setSupportsPainting(true);
    setSupportsAdjustmentLayers(true);
    setSupportsThreading(true);
    setSupportsLevelOfDetail(true);
    setColorSpaceIndependence(FULLY_INDEPENDENT);
}

KoID SkissaDistanceFilter::distanceId()
{
    return KoID(QStringLiteral("skissa_distance"), i18nc("effect", "Distance"));
}

QRect SkissaDistanceFilter::neededRect(const QRect &rect, const KisFilterConfigurationSP config, int lod) const
{
    KisLodTransformScalar t(lod);
    const int reach = Settings::from(*config, t.scale(1.0)).reach();
    return rect.adjusted(-reach, -reach, reach, reach);
}

QRect SkissaDistanceFilter::changedRect(const QRect &rect, const KisFilterConfigurationSP config, int lod) const
{
    return neededRect(rect, config, lod);
}

void SkissaDistanceFilter::processImpl(KisPaintDeviceSP device, const QRect &applyRect, const KisFilterConfigurationSP config, KoUpdater *) const
{
    KIS_SAFE_ASSERT_RECOVER_RETURN(config);
    if (applyRect.isEmpty()) return;
    KisLodTransformScalar t(device);
    const Settings s = Settings::from(*config, t.scale(1.0));
    if (s.width <= 0) return;
    const int reach = s.reach();
    const QRect source = applyRect.adjusted(-reach, -reach, reach, reach);
    const std::vector<float> in = SkissaPixels::readLinear(device, source);
    const int w = source.width(), h = source.height();
    const std::vector<float> distance = SkissaShape::signedDistance(in.data(), w, h, 1.0f);
    float near[4], far[4];
    linearOf(s.near, near);
    linearOf(s.far, far);
    const float period = 2 * s.width;
    const float solidPart = 1 - s.falloff;
    std::vector<float> out(size_t(applyRect.width()) * applyRect.height() * 4);
    const QPoint inside = applyRect.topLeft() - source.topLeft();
    for (int y = 0; y < applyRect.height(); y++) {
        for (int x = 0; x < applyRect.width(); x++) {
            const size_t i = size_t(y + inside.y()) * w + x + inside.x();
            const float *own = in.data() + i * 4;
            float *to = out.data() + (size_t(y) * applyRect.width() + x) * 4;
            const float alpha = std::clamp(own[3], 0.0f, 1.0f);
            // where in the band, from its start at the offset edge: rings repeat it with gaps as wide
            const float along = distance[i] - s.offset;
            float band = 0, t = 0;
            if (along > -0.5f && along < period * (s.rings - 1) + s.width + 0.5f) {
                const int ring = std::clamp(int(std::floor(along / period)), 0, s.rings - 1);
                const float within = along - ring * period;
                t = std::clamp(within / s.width, 0.0f, 1.0f);
                // a soft pixel at each side, then solid, then fading over the falloff
                const float edges = std::clamp(within + 0.5f, 0.0f, 1.0f) * std::clamp(s.width - within + 0.5f, 0.0f, 1.0f);
                const float fade = s.falloff > 0 && t > solidPart ? 1 - (t - solidPart) / s.falloff : 1.0f;
                band = edges * fade * fade;
            }
            float color[4];
            for (int c = 0; c < 4; c++) color[c] = near[c] + (far[c] - near[c]) * t;
            const float a = band * color[3];
            if (distance[i] <= 0) {
                // inside: over the paint, only where it is
                for (int c = 0; c < 3; c++) to[c] = own[c] * (1 - a) + color[c] * a;
                to[3] = alpha;
            } else {
                // outside: under the paint
                const float under = a * (1 - alpha);
                to[3] = alpha + under;
                for (int c = 0; c < 3; c++) to[c] = to[3] > 0 ? (own[c] * alpha + color[c] * under) / to[3] : 0.0f;
            }
        }
    }
    SkissaPixels::writeLinear(device, applyRect, out.data());
}

KisConfigWidget *SkissaDistanceFilter::createConfigurationWidget(QWidget *parent, const KisPaintDeviceSP, bool) const
{
    const QString px = i18nc("pixels, after a number", " px");
    return new SkissaSliders(parent, id(),
                             {SkissaSlider{"width", i18nc("effect setting", "Width"), 256, 1, px, 1, QString(), 0.5},
                              SkissaSlider{"offset", i18nc("distance effect setting", "Offset"), 128, 1, px, 1,
                                           i18nc("@info:tooltip", "Below zero it lies inside the paint"), -128},
                              SkissaSlider{"falloff", i18nc("distance effect setting", "Falloff"), 100, 0, QStringLiteral("%"), 100},
                              SkissaSlider{"rings", i18nc("distance effect setting", "Rings"), 32, 0, QString(), 1, QString(), 1}},
                             {SkissaSliderColor{"near", i18nc("distance effect setting: the color at the edge", "Near"), Qt::black},
                              SkissaSliderColor{"far", i18nc("distance effect setting: the color furthest out", "Far"), Qt::black}});
}

KisFilterConfigurationSP SkissaDistanceFilter::defaultConfiguration(KisResourcesInterfaceSP resourcesInterface) const
{
    KisFilterConfigurationSP config = factoryConfiguration(resourcesInterface);
    config->setProperty("width", 4.0);
    config->setProperty("offset", 0.0);
    config->setProperty("falloff", 0.0);
    config->setProperty("rings", 1.0);
    config->setProperty("near", QStringLiteral("#ff000000"));
    config->setProperty("far", QStringLiteral("#ff000000"));
    return config;
}
