/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "SkissaLight.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

#include <QtMath>

#include <kis_properties_configuration.h>

#include "KisColorMath.h"
#include "KoCompositeOpInLinear.h"
#include "SkissaDetail.h"
#include "SkissaPixels.h"
#include "KisFilterStop.h"

namespace SkissaLight
{

namespace
{

/// The finest glow, in the image's pixels: its sizes start here
constexpr qreal finestGlow = 1.5;
/// The glow's falloff: each octave weighs its size to this power (glare falls off about as r^-2.6)
constexpr qreal glowFalloff = -0.6;
/// How much the longest and shortest waves' spikes reach beyond the middle ones'
constexpr float redReach = 1.2f, blueReach = 0.8f;
/// A spike is followed until its longest fade has fallen to e^-4
constexpr float spikeEnd = 4;
/**
 * A spike's light along it falls off as 1/r², as an aperture edge's diffraction does. Exponential fades of every
 * length f, each as bright as 1/f², add up to exactly 1/r² (the integral of f^-3 e^(-r/f) over f is 1/r²): three of
 * them a ratio of 3 apart stand for that sum, the shortest making the core and the longest where the spike ends.
 */
constexpr float spikeFades[3] = {0.1f, 0.3f, 1.0f};
/**
 * Halation: light through the film reflected by its base back into the layers it passed. What reaches the base of
 * each color (and so fogs the layer of that color): red nearly all, green the little the green layer let through,
 * blue almost none past the yellow filter. Estimates; the halo is red-orange around white light, as on film.
 */
constexpr float halationTint[3] = {1.0f, 0.24f, 0.06f};
/**
 * The halo is light scattered evenly in the emulsion and reflected by the base: from a depth t, what lands r away
 * falls as (1 + (r / 2t)²)^-2. That is a mix of Gaussians, each of size σ weighted e^(-a²/2σ²) / σ² by the log of σ
 * (a = 2t); it is made of them from a third of a up to twice a, where the tail beyond holds an eighth of the light,
 * and Size is six times a.
 */
constexpr qreal halationLeast = 1.0 / 3, halationMost = 2;
/// Spikes are made on a grid this many cells along a spike at most, then enlarged
constexpr int spikeCells = 64;

struct Plane3 {
    int w {0}, h {0};
    std::vector<float> c[3];
    void resize(int width, int height)
    {
        w = width;
        h = height;
        for (auto &plane : c) plane.assign(size_t(w) * h, 0.0f);
    }
};

inline float readAt(const std::vector<float> &plane, int w, int h, float x, float y)
{
    x = std::clamp(x, 0.0f, float(w - 1));
    y = std::clamp(y, 0.0f, float(h - 1));
    const int ix = std::min(int(x), std::max(0, w - 2)), iy = std::min(int(y), std::max(0, h - 2));
    const int jx = std::min(ix + 1, w - 1), jy = std::min(iy + 1, h - 1);
    const float tx = x - ix, ty = y - iy;
    const float top = plane[size_t(iy) * w + ix] + (plane[size_t(iy) * w + jx] - plane[size_t(iy) * w + ix]) * tx;
    const float bottom = plane[size_t(jy) * w + ix] + (plane[size_t(jy) * w + jx] - plane[size_t(jy) * w + ix]) * tx;
    return top + (bottom - top) * ty;
}

/**
 * Spikes from every bright part of \p shine along \p directions (degrees, both ways), each \p length long (pixels
 * of \p shine, which covers \p rect), their light in \p tint, added to \p light over \p area (both in \p rect's
 * pixels). Made on a grid of cells fixed to the image's pixels, coarse enough that a spike spans few of them.
 */
void addSpikes(const Plane3 &shine, const QRect &rect, const QRect &area, const std::vector<float> &directions, float length, const float tint[3],
               Plane3 &light)
{
    if (length < 1 || directions.empty()) return;
    const int cell = std::max(1, int(std::ceil(length / spikeCells)));
    auto down = [cell](int v) { return v >= 0 ? v / cell : -((-v + cell - 1) / cell); };
    // the cells over the source, each the average of its pixels
    const QRect cells(QPoint(down(rect.left()), down(rect.top())), QPoint(down(rect.right()), down(rect.bottom())));
    Plane3 coarse;
    coarse.resize(cells.width(), cells.height());
    std::vector<float> counts(size_t(cells.width()) * cells.height(), 0.0f);
    for (int y = 0; y < shine.h; y++) {
        KisFilterStop::check();
        const int cy = down(rect.top() + y) - cells.top();
        for (int x = 0; x < shine.w; x++) {
            const size_t to = size_t(cy) * cells.width() + (down(rect.left() + x) - cells.left());
            for (int c = 0; c < 3; c++) coarse.c[c][to] += shine.c[c][size_t(y) * shine.w + x];
            counts[to] += 1;
        }
    }
    for (size_t i = 0; i < counts.size(); i++) {
        if (counts[i] > 0) {
            for (int c = 0; c < 3; c++) coarse.c[c][i] /= counts[i];
        }
    }
    /*
     * Each wavelength's spike its own length, fading exponentially along it, and holding as much light as shone:
     * the fade is a recursive filter, run both ways along the rows of the grid turned to the spike's direction, so
     * a spike of any length costs a few passes over the grid
     */
    const float cellLength = length / cell;
    const float reach[3] = {cellLength * redReach, cellLength, cellLength * blueReach};
    float energy = 0;
    for (float fade : spikeFades) energy += 1 / fade;
    float decay[3][3], share[3][3];
    for (int c = 0; c < 3; c++) {
        for (int f = 0; f < 3; f++) {
            decay[c][f] = std::exp(-1 / std::max(0.5f, reach[c] * spikeFades[f]));
            // a fade of a^t from t = 1 on, both ways, adds to 2a / (1 - a)
            share[c][f] = tint[c] * (1 / spikeFades[f] / energy) * (1 - decay[c][f]) / (2 * decay[c][f]) / directions.size();
        }
    }
    const int cw = cells.width(), ch = cells.height();
    // turned about the image's first cell, its rows a whole number of cells from it, so every patch reads the cells
    // at the same places
    const double pivotX = -cells.left(), pivotY = -cells.top();
    auto inGrid = [](const std::vector<float> &plane, int w, int h, float x, float y) {
        return x < -0.5f || y < -0.5f || x > w - 0.5f || y > h - 0.5f ? 0.0f : readAt(plane, w, h, x, y);
    };
    Plane3 spikes;
    spikes.resize(cw, ch);
    Plane3 turned;
    std::vector<float> faded;
    for (float degrees : directions) {
        const double dx = std::cos(qDegreesToRadians(double(degrees))), dy = std::sin(qDegreesToRadians(double(degrees)));
        // the grid turned so the spike runs along its rows, over all of the cells
        double lowU = HUGE_VAL, highU = -HUGE_VAL, lowV = HUGE_VAL, highV = -HUGE_VAL;
        for (double x : {-0.5, cw - 0.5}) {
            for (double y : {-0.5, ch - 0.5}) {
                const double px = x - pivotX, py = y - pivotY;
                const double u = px * dx + py * dy, v = -px * dy + py * dx;
                lowU = std::min(lowU, u);
                highU = std::max(highU, u);
                lowV = std::min(lowV, v);
                highV = std::max(highV, v);
            }
        }
        const int firstU = int(std::floor(lowU)) - 1, firstV = int(std::floor(lowV)) - 1;
        const int tw = int(std::ceil(highU)) + 2 - firstU, th = int(std::ceil(highV)) + 2 - firstV;
        turned.resize(tw, th);
        for (int v = 0; v < th; v++) {
            for (int u = 0; u < tw; u++) {
                const double a = firstU + u, b = firstV + v;
                const float x = float(pivotX + a * dx - b * dy), y = float(pivotY + a * dy + b * dx);
                for (int c = 0; c < 3; c++) turned.c[c][size_t(v) * tw + u] = inGrid(coarse.c[c], cw, ch, x, y);
            }
        }
        faded.resize(size_t(tw) * th);
        for (int c = 0; c < 3; c++) {
            std::fill(faded.begin(), faded.end(), 0.0f);
            for (int f = 0; f < 3; f++) {
                const float a = decay[c][f], weight = share[c][f];
                for (int v = 0; v < th; v++) {
                    const float *row = turned.c[c].data() + size_t(v) * tw;
                    float *to = faded.data() + size_t(v) * tw;
                    float carried = 0;
                    for (int u = 0; u < tw; u++) {
                        to[u] += weight * carried;
                        carried = a * (carried + row[u]);
                    }
                    carried = 0;
                    for (int u = tw - 1; u >= 0; u--) {
                        to[u] += weight * carried;
                        carried = a * (carried + row[u]);
                    }
                }
            }
            // turned back onto the grid
            for (int y = 0; y < ch; y++) {
                KisFilterStop::check();
                for (int x = 0; x < cw; x++) {
                    const double px = x - pivotX, py = y - pivotY;
                    const float u = float(px * dx + py * dy - firstU), v = float(-px * dy + py * dx - firstV);
                    spikes.c[c][size_t(y) * cw + x] += inGrid(faded, tw, th, u, v);
                }
            }
        }
    }
    // enlarged back over the pixels, between the cells' middles
    for (int y = 0; y < area.height(); y++) {
        KisFilterStop::check();
        const float cy = (float(area.top() + y) + 0.5f) / cell - 0.5f - cells.top();
        for (int x = 0; x < area.width(); x++) {
            const float cx = (float(area.left() + x) + 0.5f) / cell - 0.5f - cells.left();
            const size_t to = size_t(y) * light.w + x;
            for (int c = 0; c < 3; c++) light.c[c][to] += readAt(spikes.c[c], cells.width(), cells.height(), cx, cy);
        }
    }
}

/// A level of the shine: its planes, and the cell its first one is (in cells of its size from the image's corner)
struct Level {
    QPoint origin;
    Plane3 planes;
};

/// \p finer halved: each of its cells the average of the cells of \p finer it covers
Level halved(const Level &finer)
{
    auto down = [](int v) { return v >= 0 ? v / 2 : -((-v + 1) / 2); };
    Level out;
    out.origin = QPoint(down(finer.origin.x()), down(finer.origin.y()));
    const int right = down(finer.origin.x() + finer.planes.w - 1), bottom = down(finer.origin.y() + finer.planes.h - 1);
    out.planes.resize(right - out.origin.x() + 1, bottom - out.origin.y() + 1);
    std::vector<float> counts(size_t(out.planes.w) * out.planes.h, 0.0f);
    for (int y = 0; y < finer.planes.h; y++) {
        KisFilterStop::check();
        const int oy = down(finer.origin.y() + y) - out.origin.y();
        for (int x = 0; x < finer.planes.w; x++) {
            const size_t to = size_t(oy) * out.planes.w + (down(finer.origin.x() + x) - out.origin.x());
            for (int c = 0; c < 3; c++) out.planes.c[c][to] += finer.planes.c[c][size_t(y) * finer.planes.w + x];
            counts[to] += 1;
        }
    }
    for (size_t i = 0; i < counts.size(); i++) {
        for (int c = 0; c < 3; c++) out.planes.c[c][i] /= std::max(1.0f, counts[i]);
    }
    return out;
}

/**
 * Glare of \p shining (over \p sourceRect) added to \p light over \p rect: Gaussians of every size from \p finest to
 * \p largest (pixels at this scale), each weighed by \p falloff's power of its size, sampled evenly by ratio at most an
 * octave apart and each weighed by the share of the range it stands for, so it grows smoothly with its size and is the
 * same, scaled, at every level of detail. Together they hold \p strength of the light.
 */
void addGlare(const Plane3 &shining, const QRect &sourceRect, const QRect &rect, qreal finest, qreal largest,
              const std::function<qreal(qreal)> &weightOf, float strength, Plane3 &light)
{
    const QRect inside = rect.translated(-sourceRect.topLeft());
    const int w = sourceRect.width();
    largest = std::max(largest, finest);
    const int sizes = std::max(2, int(std::ceil(std::log2(largest / finest))) + 1);
    const qreal step = std::log2(largest / finest) / (sizes - 1);
    std::vector<qreal> sigmas, shares;
    for (int k = 0; k < sizes; k++) {
        sigmas.push_back(finest * std::exp2(k * step));
        shares.push_back(k == 0 || k == sizes - 1 ? 0.5 : 1.0);
    }
    double total = 0;
    for (size_t k = 0; k < sigmas.size(); k++) total += shares[k] * weightOf(sigmas[k]);
    /*
     * A wide glow is made on a smaller copy: levels of the shine each half the size of the one before (2 by 2
     * averages over cells fixed to the image's corner, so patches agree), each octave blurred on the coarsest
     * level where it spans two cells, less the blur the halving and the enlarging add, then enlarged
     */
    std::vector<Level> levels(1);
    levels[0].origin = sourceRect.topLeft();
    levels[0].planes = shining;
    std::vector<float> blurred, scratch;
    for (size_t k = 0; k < sigmas.size(); k++) {
        const qreal sigma = sigmas[k];
        const float weight = float(shares[k] * weightOf(sigma) / total * strength);
        int level = 0;
        while (sigma / std::pow(2.0, level + 1) >= 2 && levels[level].planes.w > 8 && levels[level].planes.h > 8) {
            level++;
            if (level >= int(levels.size())) levels.push_back(halved(levels.back()));
        }
        const Level &at = levels[level];
        const double cell = std::pow(2.0, level);
        const double added = level ? (cell * cell - 1) / 12 + cell * cell / 6 : 0;
        const qreal left = std::sqrt(std::max(0.25, sigma * sigma - added)) / cell;
        const int lw = at.planes.w, lh = at.planes.h;
        blurred.resize(size_t(lw) * lh);
        scratch.resize(blurred.size());
        for (int c = 0; c < 3; c++) {
            blurred = at.planes.c[c];
            SkissaDetail::gaussian(blurred.data(), scratch.data(), lw, lh, left);
            for (int y = 0; y < rect.height(); y++) {
                KisFilterStop::check();
                float *to = light.c[c].data() + size_t(y) * rect.width();
                if (!level) {
                    const float *from = blurred.data() + size_t(inside.top() + y) * w + inside.left();
                    for (int x = 0; x < rect.width(); x++) to[x] += weight * from[x];
                    continue;
                }
                const float ly = float((rect.top() + y + 0.5) / cell - 0.5 - at.origin.y());
                for (int x = 0; x < rect.width(); x++) {
                    const float lx = float((rect.left() + x + 0.5) / cell - 0.5 - at.origin.x());
                    to[x] += weight * readAt(blurred, lw, lh, lx, ly);
                }
            }
        }
    }
}

/// How far addGlare reads around a pixel for Gaussians up to \p largest (pixels at this scale): the widest one's
/// kernel on the level it is blurred on, and that level's cells for halving and enlarging
int glareReach(qreal largest)
{
    int level = 0;
    while (largest / std::pow(2.0, level + 1) >= 2) level++;
    const double cell = std::pow(2.0, level);
    const double added = level ? (cell * cell - 1) / 12 + cell * cell / 6 : 0;
    const qreal left = std::sqrt(std::max(0.25, largest * largest - added)) / cell;
    return int(std::ceil((SkissaDetail::reachOf(left) + 2) * cell));
}

/// The widest Gaussian of Glow, and Halation's depth a (pixels at \p scale)
qreal glowLargest(const Settings &s, qreal scale)
{
    return std::max(finestGlow, qreal(s.size) / 3) * scale;
}

qreal halationDepth(const Settings &s, qreal scale)
{
    return std::max(finestGlow, qreal(s.halationSize) / 6) * scale;
}

void linearOf(const QColor &color, float *to)
{
    to[0] = float(KisColorMath::toLinear(color.redF()));
    to[1] = float(KisColorMath::toLinear(color.greenF()));
    to[2] = float(KisColorMath::toLinear(color.blueF()));
}

} // namespace

Settings Settings::from(const KisPropertiesConfiguration &config)
{
    Settings s;
    s.threshold = float(std::clamp(config.getDouble("threshold", s.threshold), 0.0, 1.0));
    s.top = float(std::clamp(config.getDouble("top", s.top), 0.05, 4.0));
    s.glow = float(std::clamp(config.getDouble("glow", s.glow), 0.0, 4.0));
    s.size = float(std::clamp(config.getDouble("size", s.size), 2.0, 1000.0));
    s.star = float(std::clamp(config.getDouble("star", s.star), 0.0, 4.0));
    s.length = float(std::clamp(config.getDouble("length", s.length), 2.0, 2000.0));
    // an aperture's blades; settings from before counted the star's points, all even, which as many blades make
    s.blades = std::clamp(config.getInt("blades", config.getInt("points", s.blades)), 3, 16);
    s.angle = float(std::clamp(config.getDouble("angle", s.angle), -180.0, 180.0));
    s.streak = float(std::clamp(config.getDouble("streak", s.streak), 0.0, 4.0));
    s.streakLength = float(std::clamp(config.getDouble("streak_length", s.streakLength), 2.0, 4000.0));
    s.streakAngle = float(std::clamp(config.getDouble("streak_angle", s.streakAngle), -180.0, 180.0));
    s.halation = float(std::clamp(config.getDouble("halation", s.halation), 0.0, 4.0));
    s.halationSize = float(std::clamp(config.getDouble("halation_size", s.halationSize), 2.0, 1000.0));
    const QColor color(config.getString("streak_color", s.streakColor.name()));
    if (color.isValid()) s.streakColor = color;
    return s;
}

void Settings::writeTo(KisPropertiesConfiguration &config) const
{
    config.setProperty("threshold", double(threshold));
    config.setProperty("top", double(top));
    config.setProperty("glow", double(glow));
    config.setProperty("size", double(size));
    config.setProperty("star", double(star));
    config.setProperty("length", double(length));
    config.setProperty("blades", blades);
    config.setProperty("angle", double(angle));
    config.setProperty("streak", double(streak));
    config.setProperty("streak_length", double(streakLength));
    config.setProperty("streak_angle", double(streakAngle));
    config.setProperty("streak_color", streakColor.name());
    config.setProperty("halation", double(halation));
    config.setProperty("halation_size", double(halationSize));
}

bool Settings::operator==(const Settings &other) const
{
    return threshold == other.threshold && top == other.top && glow == other.glow && size == other.size && star == other.star && length == other.length
        && blades == other.blades && angle == other.angle && streak == other.streak && streakLength == other.streakLength
        && streakAngle == other.streakAngle && streakColor == other.streakColor && halation == other.halation && halationSize == other.halationSize;
}

bool Settings::changesNothing() const
{
    return glow <= 0 && star <= 0 && streak <= 0 && halation <= 0;
}

Light::Light(const Settings &settings, qreal scale, bool clipped)
    : m_settings(settings)
    , m_scale(scale)
    , m_clipped(clipped)
{
}

int Light::reach() const
{
    const Settings &s = m_settings;
    if (s.changesNothing()) return 0;
    // in pixels at this scale
    qreal reach = 0;
    if (s.glow > 0) reach = glareReach(glowLargest(s, m_scale));
    if (s.halation > 0) reach = std::max<qreal>(reach, glareReach(halationMost * halationDepth(s, m_scale)));
    if (s.star > 0) reach = std::max<qreal>(reach, spikeEnd * redReach * s.length * m_scale);
    if (s.streak > 0) reach = std::max<qreal>(reach, spikeEnd * redReach * s.streakLength * m_scale);
    return int(std::ceil(reach)) + 4;
}

void Light::apply(const float *source, const QRect &sourceRect, const QRect &rect, float *out) const
{
    const Settings &s = m_settings;
    const int w = sourceRect.width(), h = sourceRect.height();
    const size_t count = size_t(w) * h;
    const QRect inside = rect.translated(-sourceRect.topLeft());
    if (s.changesNothing() || count == 0) {
        for (int y = 0; y < rect.height(); y++) {
            KisFilterStop::check();
            std::copy_n(source + (size_t(inside.top() + y) * w + inside.left()) * 4, rect.width() * 4, out + size_t(y) * rect.width() * 4);
        }
        return;
    }

    // what shines: the light above the threshold, in the picture's own colors
    Plane3 shine;
    shine.resize(w, h);
    const float cutoff = s.threshold * s.top;
    for (size_t i = 0; i < count; i++) {
        const float *pixel = source + i * 4;
        const float alpha = std::clamp(pixel[3], 0.0f, 1.0f);
        const float premultiplied[4] = {std::max(0.0f, pixel[0]) * alpha, std::max(0.0f, pixel[1]) * alpha, std::max(0.0f, pixel[2]) * alpha, alpha};
        const float shines = SkissaPixels::shineOf(premultiplied, cutoff, m_clipped);
        if (shines <= 0) continue;
        for (int c = 0; c < 3; c++) shine.c[c][i] = premultiplied[c] * shines;
    }

    Plane3 light;
    light.resize(rect.width(), rect.height());
    if (s.glow > 0) {
        addGlare(shine, sourceRect, rect, finestGlow * m_scale, glowLargest(s, m_scale),
                 [](qreal sigma) { return std::pow(sigma, glowFalloff); }, s.glow, light);
    }
    if (s.halation > 0) {
        // the film's layers fogged around what shines by what of its light reaches the base
        Plane3 fog;
        fog.resize(w, h);
        for (size_t i = 0; i < count; i++) {
            for (int c = 0; c < 3; c++) fog.c[c][i] = halationTint[c] * shine.c[c][i];
        }
        const qreal a = halationDepth(s, m_scale);
        addGlare(fog, sourceRect, rect, a * halationLeast, a * halationMost,
                 [a](qreal sigma) { return std::exp(-a * a / (2 * sigma * sigma)) / (sigma * sigma); }, s.halation, light);
    }
    if (s.star > 0) {
        // each straight blade edge diffracts light into a line square to it: an even count's edges pair up into
        // as many spikes as blades, an odd count's don't, making twice as many
        std::vector<float> directions;
        const int lines = s.blades % 2 == 0 ? s.blades / 2 : s.blades;
        for (int j = 0; j < lines; j++) directions.push_back(s.angle + 180.0f * j / lines);
        const float tint[3] = {s.star, s.star, s.star};
        addSpikes(shine, sourceRect, rect, directions, float(s.length * m_scale), tint, light);
    }
    if (s.streak > 0) {
        float tint[3];
        linearOf(s.streakColor, tint);
        // the color's hue at the streak's strength: a lighter color doesn't shine more
        const float most = std::max({tint[0], tint[1], tint[2], 1e-4f});
        for (float &c : tint) c = c / most * s.streak;
        addSpikes(shine, sourceRect, rect, {s.streakAngle}, float(s.streakLength * m_scale), tint, light);
    }

    // added as light; over what is clear, as opaque as it is bright
    for (int y = 0; y < rect.height(); y++) {
        KisFilterStop::check();
        for (int x = 0; x < rect.width(); x++) {
            const float *pixel = source + (size_t(inside.top() + y) * w + inside.left() + x) * 4;
            const size_t i = size_t(y) * rect.width() + x;
            const float alpha = std::clamp(pixel[3], 0.0f, 1.0f);
            const float added[3] = {light.c[0][i], light.c[1][i], light.c[2][i]};
            const float shown = std::min(1.0f, std::max({added[0], added[1], added[2]}));
            const float newAlpha = alpha + (1 - alpha) * shown;
            float *to = out + i * 4;
            for (int c = 0; c < 3; c++) to[c] = newAlpha > 1e-6f ? (pixel[c] * alpha + added[c]) / newAlpha : 0.0f;
            to[3] = newAlpha;
        }
    }
}

QImage applied(const QImage &image, const Settings &settings, qreal scale)
{
    const QImage picture = image.convertToFormat(QImage::Format_ARGB32);
    const QRect rect = picture.rect();
    const float *decode = KoMixing::srgbToLinearTable();
    const quint8 *encode = KoMixing::linearToSrgbTable();
    std::vector<float> in(size_t(rect.width()) * rect.height() * 4);
    for (int y = 0; y < rect.height(); y++) {
        const QRgb *line = reinterpret_cast<const QRgb *>(picture.constScanLine(y));
        for (int x = 0; x < rect.width(); x++) {
            float *pixel = in.data() + (size_t(y) * rect.width() + x) * 4;
            pixel[0] = decode[qRed(line[x])];
            pixel[1] = decode[qGreen(line[x])];
            pixel[2] = decode[qBlue(line[x])];
            pixel[3] = qAlpha(line[x]) / 255.0f;
        }
    }
    std::vector<float> out(in.size());
    Light(settings, scale).apply(in.data(), rect, rect, out.data());
    QImage result(rect.size(), QImage::Format_ARGB32);
    auto encoded = [encode](float c) { return int(encode[int(std::clamp(c, 0.0f, 1.0f) * 65535 + 0.5f)]); };
    for (int y = 0; y < rect.height(); y++) {
        QRgb *line = reinterpret_cast<QRgb *>(result.scanLine(y));
        for (int x = 0; x < rect.width(); x++) {
            const float *pixel = out.data() + (size_t(y) * rect.width() + x) * 4;
            line[x] = qRgba(encoded(pixel[0]), encoded(pixel[1]), encoded(pixel[2]), qRound(std::clamp(pixel[3], 0.0f, 1.0f) * 255));
        }
    }
    return result;
}

} // namespace SkissaLight
