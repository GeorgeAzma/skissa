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
#include <QStringList>

#include "KisColorMath.h"
#include <filter/kis_filter_category_ids.h>
#include <filter/kis_filter_configuration.h>
#include <kis_lod_transform.h>
#include <kis_paint_device.h>
#include <klocalizedstring.h>

#include "SkissaPixels.h"
#include "SkissaShape.h"

namespace
{
constexpr int rampSize = 1024;

struct Settings {
    /// Where the ramp starts and ends, in pixels from the paint's edge (below zero: inside)
    float from {0};
    float to {4};
    bool repeat {false};
    /// The ramp in linear light, straight alpha
    std::vector<float> ramp;

    static Settings of(const KisPropertiesConfiguration &config, qreal scale)
    {
        Settings s;
        QVector<QPair<qreal, QColor>> stops = SkissaDistanceFilter::stopsOf(config);
        if (config.hasProperty("ramp") || !config.hasProperty("width")) {
            s.from = float(config.getDouble("from", 0) * scale);
            s.to = float(config.getDouble("to", 4) * scale);
            s.repeat = config.getBool("repeat", false);
        } else {
            // a band from before the ramp: its start, its width and its two colors
            const float offset = float(config.getDouble("offset", 0));
            s.from = offset * float(scale);
            s.to = (offset + float(std::max(0.0, config.getDouble("width", 4)))) * float(scale);
            s.repeat = config.getDouble("rings", 1) > 1.5;
            const QColor near(config.getString("near", QStringLiteral("#ff000000")));
            const QColor far(config.getString("far", QStringLiteral("#ff000000")));
            if (near.isValid() && far.isValid()) stops = {qMakePair(0.0, near), qMakePair(1.0, far)};
        }
        s.ramp.resize(rampSize * 4);
        for (int i = 0; i < rampSize; i++) {
            const QColor c = blended(stops, qreal(i) / (rampSize - 1));
            float *to = s.ramp.data() + i * 4;
            to[0] = float(KisColorMath::toLinear(c.redF()));
            to[1] = float(KisColorMath::toLinear(c.greenF()));
            to[2] = float(KisColorMath::toLinear(c.blueF()));
            to[3] = float(c.alphaF());
        }
        return s;
    }

    /// The stops blended in sRGB, as the panel's bar shows them
    static QColor blended(const QVector<QPair<qreal, QColor>> &stops, qreal at)
    {
        if (stops.isEmpty()) return QColor(Qt::transparent);
        if (at <= stops.first().first) return stops.first().second;
        for (int i = 1; i < stops.size(); i++) {
            if (at <= stops[i].first) {
                const QColor &a = stops[i - 1].second, &b = stops[i].second;
                const qreal t = (at - stops[i - 1].first) / std::max(1e-6, stops[i].first - stops[i - 1].first);
                return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t, a.greenF() + (b.greenF() - a.greenF()) * t,
                                        a.blueF() + (b.blueF() - a.blueF()) * t, a.alphaF() + (b.alphaF() - a.alphaF()) * t);
            }
        }
        return stops.last().second;
    }

    /// How far past the edge it reaches, either way: repeated, as far as rings are worth reading
    int reach(qreal scale) const
    {
        const float span = std::max(std::abs(from), std::abs(to));
        return int(std::ceil(repeat ? std::max(span, float(256 * scale)) : span)) + 2;
    }

    const float *at(float t) const
    {
        return ramp.data() + std::clamp(int(t * (rampSize - 1) + 0.5f), 0, rampSize - 1) * 4;
    }
};
} // namespace

QVector<QPair<qreal, QColor>> SkissaDistanceFilter::stopsOf(const KisPropertiesConfiguration &config)
{
    QVector<QPair<qreal, QColor>> stops;
    Q_FOREACH (const QString &stop, config.getString("ramp").split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QStringList parts = stop.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (parts.size() != 2) continue;
        bool ok = false;
        const qreal at = parts[0].toDouble(&ok);
        const QColor color(parts[1]);
        if (ok && color.isValid()) stops << qMakePair(std::clamp(at, 0.0, 1.0), color);
    }
    if (stops.isEmpty()) stops = {qMakePair(0.0, QColor(Qt::black)), qMakePair(1.0, QColor(Qt::black))};
    std::stable_sort(stops.begin(), stops.end(), [](const QPair<qreal, QColor> &a, const QPair<qreal, QColor> &b) { return a.first < b.first; });
    return stops;
}

QString SkissaDistanceFilter::rampOf(const QVector<QPair<qreal, QColor>> &stops)
{
    QStringList parts;
    for (const auto &stop : stops) parts << QString::number(stop.first, 'g', 4) + QLatin1Char(' ') + stop.second.name(QColor::HexArgb);
    return parts.join(QLatin1Char(';'));
}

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
    const int reach = Settings::of(*config, t.scale(1.0)).reach(t.scale(1.0));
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
    const Settings s = Settings::of(*config, t.scale(1.0));
    const float span = s.to - s.from;
    if (std::abs(span) < 0.01f) return;
    const int reach = s.reach(t.scale(1.0));
    const QRect source = applyRect.adjusted(-reach, -reach, reach, reach);
    const std::vector<float> in = SkissaPixels::readLinear(device, source);
    const int w = source.width(), h = source.height();
    const std::vector<float> distance = SkissaShape::signedDistance(in.data(), w, h, 1.0f);
    const float low = std::min(s.from, s.to), high = std::max(s.from, s.to);
    const float last = float(reach - 2);
    std::vector<float> out(size_t(applyRect.width()) * applyRect.height() * 4);
    const QPoint inside = applyRect.topLeft() - source.topLeft();
    for (int y = 0; y < applyRect.height(); y++) {
        for (int x = 0; x < applyRect.width(); x++) {
            const size_t i = size_t(y + inside.y()) * w + x + inside.x();
            const float *own = in.data() + i * 4;
            float *to = out.data() + (size_t(y) * applyRect.width() + x) * 4;
            const float alpha = std::clamp(own[3], 0.0f, 1.0f);
            const float d = distance[i];
            // where along the ramp, and how much of this pixel it covers: half a pixel soft at each end
            float color[4] = {0, 0, 0, 0};
            if (s.repeat) {
                if (std::abs(d) <= last) {
                    const float along = (d - s.from) / span;
                    const float f = along - std::floor(along);
                    // across the seam where one repeat ends and the next starts, a pixel blended
                    const float seam = (f < 0.5f ? f : f - 1) * std::abs(span);
                    const float *here = s.at(f);
                    if (std::abs(seam) < 0.5f) {
                        const float *end = s.at(span > 0 ? 1.0f : 0.0f), *start = s.at(span > 0 ? 0.0f : 1.0f);
                        const float k = seam + 0.5f;
                        for (int c = 0; c < 4; c++) color[c] = end[c] + (start[c] - end[c]) * k;
                    } else {
                        for (int c = 0; c < 4; c++) color[c] = here[c];
                    }
                }
            } else {
                const float cover = std::clamp(d - low + 0.5f, 0.0f, 1.0f) * std::clamp(high - d + 0.5f, 0.0f, 1.0f);
                if (cover > 0) {
                    const float *here = s.at(std::clamp((d - s.from) / span, 0.0f, 1.0f));
                    for (int c = 0; c < 3; c++) color[c] = here[c];
                    color[3] = here[3] * cover;
                }
            }
            const float a = color[3];
            if (d <= 0) {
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

KisFilterConfigurationSP SkissaDistanceFilter::defaultConfiguration(KisResourcesInterfaceSP resourcesInterface) const
{
    KisFilterConfigurationSP config = factoryConfiguration(resourcesInterface);
    config->setProperty("from", 0.0);
    config->setProperty("to", 4.0);
    config->setProperty("repeat", false);
    config->setProperty("ramp", rampOf({qMakePair(0.0, QColor(Qt::black)), qMakePair(1.0, QColor(Qt::black))}));
    return config;
}
