/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "KisLineArtFill.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <new>
#include <vector>

#include <QColor>
#include <QImage>
#include <QVector>

#include <KoColor.h>
#include <KoColorSpace.h>

#include "KisColorSelectionPolicies.h"
#include "KisGridRenderer.h"
#include "kis_global.h"
#include "kis_paint_device.h"
#include "kis_pixel_selection.h"
#include "kis_sequential_iterator.h"

namespace
{

/// How far a fill may reach under the lines beyond where the flood stopped.
constexpr int reach = 64;
/// The most pixels a fill grows over at once (about 4900 x 4900, some 250 MB of work); larger fills grow by tiles.
constexpr qint64 largestArea = 24'000'000;
/// A tile of a large fill, and the room around it read too, so what it decides near its edges sees what is beyond
constexpr int tileSize = 4096;
constexpr int tileRoom = 2 * reach;
/// An area at least this many times as large as the square of its width is a strand
constexpr int strandLength = 8;
/// and at most this many gaps wide: a wide area with lines inside it (a face, a sleeve) is long for its size too
constexpr int strandWidth = 3;

template<typename Policy>
void measure(const Policy &policy, KisPaintDeviceSP device, const QRect &rect, std::vector<quint8> &out)
{
    KisSequentialConstIterator it(device, rect);
    size_t i = 0;
    while (it.nextPixel()) out[i++] = policy.difference(it.rawDataConst());
}

/// How much each pixel of \p rect differs from \p seedColor, on the scale of the flood fill's threshold.
std::vector<quint8> differences(KisPaintDeviceSP device, const KoColor &seedColor, int threshold, const QRect &rect)
{
    using namespace KisColorSelectionPolicies;
    std::vector<quint8> out(size_t(rect.width()) * rect.height());
    const KoColor seed = seedColor.convertedTo(device->colorSpace());
    switch (device->pixelSize()) {
    case 1: measure(OptimizedDifferencePolicy<quint8>(seed, threshold), device, rect, out); break;
    case 2: measure(OptimizedDifferencePolicy<quint16>(seed, threshold), device, rect, out); break;
    case 4: measure(OptimizedDifferencePolicy<quint32>(seed, threshold), device, rect, out); break;
    case 8: measure(OptimizedDifferencePolicy<quint64>(seed, threshold), device, rect, out); break;
    default: measure(SlowDifferencePolicy(seed, threshold), device, rect, out); break;
    }
    return out;
}

template<typename Visit>
inline void forNeighbors(int i, int width, int height, Visit visit)
{
    const int x = i % width, y = i / width;
    if (x > 0) visit(i - 1);
    if (x < width - 1) visit(i + 1);
    if (y > 0) visit(i - width);
    if (y < height - 1) visit(i + width);
}

/**
 * Gives every pixel without a label (0) the label of the region that reaches it first, the regions
 * spreading through the lowest \p level first: a watershed. Regions meet along the ridges of the
 * levels, the middle of the lines. Negative labels spread too.
 */
void watershed(const std::vector<quint8> &level, std::vector<qint32> &labels, int width, int height)
{
    const int count = width * height;
    std::array<std::vector<qint32>, 256> buckets;
    for (int i = 0; i < count; i++) {
        if (!labels[i]) continue;
        bool open = false;
        forNeighbors(i, width, height, [&](int j) { open |= labels[j] == 0; });
        if (open) buckets[level[i]].push_back(i);
    }
    for (int current = 0; current < 256; current++) {
        std::vector<qint32> &bucket = buckets[current];
        // pixels reached at this level join the same bucket, so it grows while it is read
        for (size_t n = 0; n < bucket.size(); n++) {
            const int i = bucket[n];
            forNeighbors(i, width, height, [&](int j) {
                if (labels[j]) return;
                labels[j] = labels[i];
                buckets[qMax<int>(level[j], current)].push_back(j);
            });
        }
        std::vector<qint32>().swap(bucket);
    }
}

constexpr qint32 farAway = 1 << 30;

/// The squared distance along a row from parabolas of heights \p f to the nearest (Felzenszwalb and Huttenlocher)
void lowerEnvelope(const qint32 *f, qint32 *out, int n, std::vector<int> &v, std::vector<double> &z)
{
    int k = -1;
    for (int q = 0; q < n; q++) {
        if (f[q] >= farAway) continue;
        if (k < 0) {
            k = 0;
            v[0] = q;
            z[0] = -1e300;
            z[1] = 1e300;
            continue;
        }
        double s;
        while (true) {
            const int p = v[k];
            s = ((double(f[q]) + double(q) * q) - (double(f[p]) + double(p) * p)) / (2.0 * (q - p));
            if (s > z[k]) break;
            k--;
        }
        k++;
        v[k] = q;
        z[k] = s;
        z[k + 1] = 1e300;
    }
    if (k < 0) {
        std::fill(out, out + n, farAway);
        return;
    }
    int j = 0;
    for (int q = 0; q < n; q++) {
        while (z[j + 1] < q) j++;
        out[q] = qint32(qMin<qint64>(farAway, qint64(q - v[j]) * (q - v[j]) + f[v[j]]));
    }
}

/// The squared Euclidean distance of every pixel to the nearest pixel with \p source set, on all threads
std::vector<qint32> distancesSquared(const std::vector<quint8> &source, int width, int height)
{
    std::vector<qint32> columns(size_t(width) * height);
    constexpr int band = 64;
    KisGridRenderer::forEachOnAllThreads((width + band - 1) / band, [&](int n) {
        for (int x = n * band; x < qMin(width, (n + 1) * band); x++) {
            qint32 run = farAway;
            for (int y = 0; y < height; y++) {
                const size_t i = size_t(y) * width + x;
                run = source[i] ? 0 : (run >= farAway ? farAway : run + 1);
                columns[i] = run;
            }
            run = farAway;
            for (int y = height - 1; y >= 0; y--) {
                const size_t i = size_t(y) * width + x;
                run = source[i] ? 0 : (run >= farAway ? farAway : run + 1);
                const qint32 g = qMin(columns[i], run);
                columns[i] = g >= farAway ? farAway : g * g;
            }
        }
    });
    std::vector<qint32> out(size_t(width) * height);
    KisGridRenderer::forEachOnAllThreads((height + band - 1) / band, [&](int n) {
        std::vector<int> v(width);
        std::vector<double> z(width + 1);
        for (int y = n * band; y < qMin(height, (n + 1) * band); y++) {
            lowerEnvelope(columns.data() + size_t(y) * width, out.data() + size_t(y) * width, width, v, z);
        }
    });
    return out;
}

/// The value a share \p quantile of \p values are at most, 0 if there are too few to say.
int quantile(std::vector<int> &values, qreal quantile, size_t enough)
{
    if (values.size() < enough) return 0;
    const size_t at = qMin(values.size() - 1, size_t(values.size() * quantile));
    std::nth_element(values.begin(), values.begin() + at, values.end());
    return values[at];
}

} // namespace

/// \p region grown within \p room (of the image's \p bounds), written into \p into where it is inside \p written.
/// \p strands says the fill began in a strand, or is found to have (then strands near it are taken in too).
/// Returns whether it took in anything.
static bool growArea(KisPixelSelectionSP region, KisPaintDeviceSP reference, const KoColor &seedColor, int threshold,
                     bool underLines, int speckSize, int closeGap, const QRect &bounds, KisPaintDeviceSP target,
                     const QRect &room, KisPixelSelectionSP into, const QRect &written, bool &strands)
{
    const QRect filled = region->selectedExactRect() & room;
    if (filled.isEmpty()) return false;
    const QRect area = filled.adjusted(-reach, -reach, reach, reach) & room;
    const int width = area.width(), height = area.height(), count = width * height;

    const std::vector<quint8> level = differences(reference, seedColor, threshold, area);
    auto open = [&](int i) { return level[i] <= threshold; };

    // the flooded region is label 1
    std::vector<qint32> labels(count, 0);
    std::vector<quint8> own(count, 0);
    {
        KisSequentialConstIterator it(region, area);
        int i = 0;
        while (it.nextPixel()) {
            if (*it.rawDataConst() > MIN_SELECTED) {
                own[i] = 1;
                labels[i] = 1;
            }
            i++;
        }
    }

    // Every other area of one color competes for the pixels between it and the region: the paper beyond a
    // line, a color filled earlier, the solid middle of a thick line. Areas without an inside have no say:
    // the soft edges of lines (thin bands, however long), specks, and corners the gap closing cut off
    // (they touch the region without a line between).
    // the color difference of KoColorSpace::differenceA, from Lab taken once for the whole area: per pair
    // of pixels, it would convert both every time
    std::vector<quint16> lab(size_t(count) * 4);
    {
        const KoColorSpace *cs = reference->colorSpace();
        const int pixelSize = reference->pixelSize();
        std::vector<quint8> pixels(size_t(count) * pixelSize);
        reference->readBytes(pixels.data(), area);
        // in parts on all threads: through LCMS, a large fill's conversion is slow on one
        const int part = 1 << 16;
        KisGridRenderer::forEachOnAllThreads((count + part - 1) / part, [&](int n) {
            const int first = n * part;
            cs->toLabA16(pixels.data() + size_t(first) * pixelSize, reinterpret_cast<quint8 *>(lab.data() + size_t(first) * 4),
                         quint32(qMin(part, count - first)));
        });
    }
    auto difference = [&](int i, int j) {
        const quint16 *a = lab.data() + size_t(i) * 4, *b = lab.data() + size_t(j) * 4;
        const int alphaA = qRound(a[3] / 257.0), alphaB = qRound(b[3] / 257.0);
        if (alphaA == 0 || alphaB == 0) return qRound(100.0 / 255.0 * qAbs(alphaA - alphaB));
        const qreal dL = (int(a[0]) - int(b[0])) / 655.35;
        const qreal da = (int(a[1]) - int(b[1])) / 257.0;
        const qreal db = (int(a[2]) - int(b[2])) / 257.0;
        const qreal dAlpha = (int(a[3]) - int(b[3])) * 100.0 / 65535.0;
        return int(qMin<qreal>(255.0, std::sqrt(dL * dL + da * da + db * db + dAlpha * dAlpha)));
    };
    // difference() <= threshold for every neighbour tested, in integers: the squared distance in 65535ths
    // against the square of the threshold's next step. The two sides decide alike except where they are
    // too close for doubles to tell apart, which goes to difference() itself.
    const qint64 limit = threshold >= 0 && threshold < 255 ? qint64(threshold + 1) * (threshold + 1) * 65535 * 65535 : 0;
    const qint64 margin = limit >> 40;
    auto similar = [&](int i, int j) {
        const quint16 *a = lab.data() + size_t(i) * 4, *b = lab.data() + size_t(j) * 4;
        // qRound(alpha / 257.0), exactly
        if ((a[3] + 128) / 257 == 0 || (b[3] + 128) / 257 == 0) return difference(i, j) <= threshold;
        if (threshold < 0) return false;
        if (threshold >= 255) return true;
        const qint64 dL = int(a[0]) - int(b[0]), da = int(a[1]) - int(b[1]), db = int(a[2]) - int(b[2]);
        const qint64 dAlpha = int(a[3]) - int(b[3]);
        const qint64 distance = 10000 * (dL * dL + dAlpha * dAlpha) + 65025 * (da * da + db * db);
        if (qAbs(distance - limit) > margin) return distance < limit;
        return difference(i, j) <= threshold;
    };
    const int speckArea = qMax(speckSize * speckSize, 4);
    const int cornerArea = closeGap > 0 ? 9 * closeGap * closeGap : 0;
    // while areas are found, their pixels carry a tag below these
    constexpr qint32 fenced = -1, absorbed = -2;
    struct Found {
        int start;
        int size;
        int inside;
        bool touchesRegion;
        double depth;
        bool strand;
    };
    std::vector<Found> found;
    std::vector<qint32> stack, members;
    qint32 tag = absorbed;
    for (int start = 0; start < count; start++) {
        if (labels[start]) continue;
        members.clear();
        stack.push_back(start);
        labels[start] = --tag;
        bool touchesRegion = false;
        while (!stack.empty()) {
            const int i = stack.back();
            stack.pop_back();
            members.push_back(i);
            forNeighbors(i, width, height, [&](int j) {
                if (own[j]) {
                    touchesRegion = true;
                } else if (!labels[j] && similar(start, j)) {
                    labels[j] = tag;
                    stack.push_back(j);
                }
            });
        }
        // its inside: pixels with all four neighbors in it
        int inside = 0;
        for (int i : members) {
            const int x = i % width, y = i / width;
            if (x > 0 && x < width - 1 && y > 0 && y < height - 1 && labels[i - 1] == tag && labels[i + 1] == tag
                && labels[i - width] == tag && labels[i + width] == tag) {
                inside++;
            }
        }
        found.push_back({start, int(members.size()), inside, touchesRegion, 0, false});
    }
    auto foundOf = [&](qint32 label) { return absorbed - 1 - label; };

    // Filled from a strand (paper left between strokes, as in hair drawn strand by strand: long, and thin for its
    // length), the other strands near it have no say either: the fill takes the whole shape the strokes make.
    // Filled from a wide area, they keep it, so the shape stays apart from the paper around it.
    if (underLines && closeGap > 1) {
        std::vector<quint8> edge(count, 0);
        for (int i = 0; i < count; i++) {
            forNeighbors(i, width, height, [&](int j) { edge[i] |= labels[j] != labels[i]; });
        }
        // how far its pixels are from its edge, on average a quarter of its width: a strand that fans out at an end
        // is still as wide as most of it
        const std::vector<qint32> distance = distancesSquared(edge, width, height);
        double regionDepth = 0;
        qint64 regionSize = 0;
        for (int i = 0; i < count; i++) {
            if (labels[i] == 1) {
                regionDepth += std::sqrt(double(distance[i]));
                regionSize++;
            } else if (labels[i] < absorbed) {
                found[foundOf(labels[i])].depth += std::sqrt(double(distance[i]));
            }
        }
        auto strand = [&](qint64 size, double depth) {
            const double across = 4.0 * depth / qMax<qint64>(1, size) + 1.0;
            return across <= closeGap || (across <= strandWidth * closeGap && size >= strandLength * across * across);
        };
        strands = strands || strand(regionSize, regionDepth);
        if (strands) {
            for (Found &f : found) {
                f.strand = strand(f.size, f.depth);
            }
        }
    }

    std::vector<qint32> labelOf(found.size(), 0);
    std::vector<qint32> strandLabels;
    qint32 next = 2;
    for (size_t n = 0; n < found.size(); n++) {
        const Found &f = found[n];
        const bool says = f.inside >= speckArea && !(f.touchesRegion && open(f.start) && f.size < cornerArea);
        if (says) labelOf[n] = next++;
        if (says && f.strand) strandLabels.push_back(labelOf[n]);
    }
    for (qint32 &label : labels) {
        if (label < absorbed) label = labelOf[foundOf(label)];
    }

    // What lies beyond the edges of the area (but inside the image) belongs to someone else.
    auto fence = [&](int i) {
        if (!labels[i]) labels[i] = fenced;
    };
    if (area.left() > bounds.left()) for (int y = 0; y < height; y++) fence(y * width);
    if (area.right() < bounds.right()) for (int y = 0; y < height; y++) fence(y * width + width - 1);
    if (area.top() > bounds.top()) for (int x = 0; x < width; x++) fence(x);
    if (area.bottom() < bounds.bottom()) for (int x = 0; x < width; x++) fence((height - 1) * width + x);

    watershed(level, labels, width, height);

    // the strands the fill touches join it, and the strands they touch, so it stops only at the areas with a say
    if (!strandLabels.empty()) {
        std::vector<char> strandOf(static_cast<size_t>(next), 0), joined(static_cast<size_t>(next), 0);
        for (qint32 label : strandLabels) strandOf[label] = 1;
        std::vector<std::vector<qint32>> touching(static_cast<size_t>(next));
        for (int i = 0; i < count; i++) {
            const qint32 a = labels[i];
            if (a <= 0) continue;
            const int x = i % width;
            for (const int j : {x < width - 1 ? i + 1 : -1, i + width < count ? i + width : -1}) {
                if (j < 0) continue;
                const qint32 b = labels[j];
                if (b > 0 && b != a && (strandOf[a] || strandOf[b] || a == 1 || b == 1)) {
                    touching[a].push_back(b);
                    touching[b].push_back(a);
                }
            }
        }
        for (std::vector<qint32> &list : touching) {
            std::sort(list.begin(), list.end());
            list.erase(std::unique(list.begin(), list.end()), list.end());
        }
        std::vector<qint32> reached {1};
        joined[1] = 1;
        while (!reached.empty()) {
            const qint32 a = reached.back();
            reached.pop_back();
            for (qint32 b : touching[a]) {
                if (!joined[b] && strandOf[b]) {
                    joined[b] = 1;
                    reached.push_back(b);
                }
            }
        }
        for (qint32 &label : labels) {
            if (label > 1 && joined[label]) label = 1;
        }
    }

    // under lines only where the layer filled has no ink of its own: on the layer of the lines it would cover them
    std::vector<bool> targetInk;
    if (underLines && target) {
        const QImage image = target->convertToQImage(nullptr, area.x(), area.y(), area.width(), area.height());
        targetInk.resize(size_t(count));
        for (int y = 0; y < height; y++) {
            const QRgb *row = reinterpret_cast<const QRgb *>(image.constScanLine(y));
            for (int x = 0; x < width; x++) targetInk[size_t(y) * width + x] = KisLineArtFill::inkOf(row[x]) >= KisLineArtFill::lineInk;
        }
    }
    const QRect out = area & written;
    if (out.isEmpty()) return false;
    bool grew = false;
    KisSequentialIterator it(into, out);
    while (it.nextPixel()) {
        const int i = (it.y() - area.y()) * width + it.x() - area.x();
        if (!own[i] && labels[i] == 1 && (open(i) || (underLines && (targetInk.empty() || !targetInk[i])))
            && *it.rawData() != MAX_SELECTED) {
            *it.rawData() = MAX_SELECTED;
            grew = true;
        }
    }
    into->invalidateOutlineCache();
    return grew;
}

void KisLineArtFill::grow(KisPixelSelectionSP region, KisPaintDeviceSP reference, const KoColor &seedColor, int threshold,
                          bool underLines, int speckSize, int closeGap, const QRect &bounds, KisPaintDeviceSP target)
{
    if (!region || !reference || (!underLines && speckSize <= 1 && closeGap <= 0)) return;
    const QRect filled = region->selectedExactRect() & bounds;
    if (filled.isEmpty()) return;
    const QRect area = filled.adjusted(-reach, -reach, reach, reach) & bounds;
    // without the memory it needs, the fill stays as Krita's flood fill made it
    try {
        if (qint64(area.width()) * area.height() <= largestArea) {
            // a fill that took strands in reaches as far again from them, until the shape they make is filled
            bool strands = false;
            for (int round = 0; round < 16; round++) {
                const bool grew = growArea(region, reference, seedColor, threshold, underLines, speckSize, closeGap, bounds, target, bounds,
                                           region, bounds, strands);
                if (!strands || !grew) break;
            }
            return;
        }
        // each tile reads the fill as the flood made it, not as the tiles before grew it
        KisPixelSelectionSP flooded = new KisPixelSelection(*region);
        for (int y = area.top(); y <= area.bottom(); y += tileSize) {
            for (int x = area.left(); x <= area.right(); x += tileSize) {
                const QRect tile = QRect(x, y, tileSize, tileSize) & area;
                const QRect room = tile.adjusted(-tileRoom, -tileRoom, tileRoom, tileRoom) & bounds;
                bool strands = false;
                growArea(flooded, reference, seedColor, threshold, underLines, speckSize, closeGap, bounds, target, room, region, tile, strands);
            }
        }
    } catch (const std::bad_alloc &) {
    }
}

int KisLineArtFill::lineWidthNear(KisPaintDeviceSP reference, const QPoint &point, const QRect &bounds, qreal share)
{
    const QRect area = QRect(point - QPoint(256, 256), QSize(512, 512)) & bounds;
    if (area.isEmpty() || !reference) return 0;
    const QImage picture = reference->convertToQImage(nullptr, area).convertToFormat(QImage::Format_ARGB32);
    const int width = picture.width(), height = picture.height();
    std::vector<quint8> ink(size_t(width) * height);
    for (int y = 0; y < height; y++) {
        const QRgb *row = reinterpret_cast<const QRgb *>(picture.constScanLine(y));
        for (int x = 0; x < width; x++) ink[y * width + x] = quint8(KisLineArtFill::inkOf(row[x]));
    }
    // runs of ink with something else on both sides, across and down
    std::vector<int> runs;
    auto scan = [&](int lines, int length, auto at) {
        for (int a = 0; a < lines; a++) {
            int run = 0;
            bool bounded = false;
            for (int b = 0; b < length; b++) {
                // the line's core: its antialiased edges would widen it
                if (ink[at(a, b)] > 96) {
                    run++;
                } else {
                    if (run && bounded && run <= 64) runs.push_back(run);
                    run = 0;
                    bounded = true;
                }
            }
        }
    };
    scan(height, width, [width](int y, int x) { return y * width + x; });
    scan(width, height, [width](int x, int y) { return y * width + x; });
    return quantile(runs, share, 8);
}

KisPaintDeviceSP KisLineArtFill::flats(KisPaintDeviceSP lines, const QRect &bounds, int closeGap, int speckSize,
                                       const KoColorSpace *colorSpace, const std::function<bool()> &cancelled)
{
    auto stop = [&]() { return cancelled && cancelled(); };
    if (!lines || bounds.isEmpty()) return nullptr;
    // How much each pixel is ink: dark and opaque. Paper, white or clear, is none. The picture goes once read
    // (four bytes a pixel, a large share of what this needs on a big image)
    int width = 0, height = 0;
    std::vector<quint8> ink;
    {
        const QImage picture = lines->convertToQImage(nullptr, bounds).convertToFormat(QImage::Format_ARGB32);
        width = picture.width();
        height = picture.height();
        ink.resize(size_t(width) * height);
        for (int y = 0; y < height; y++) {
            const QRgb *row = reinterpret_cast<const QRgb *>(picture.constScanLine(y));
            for (int x = 0; x < width; x++) {
                ink[y * width + x] = quint8(KisLineArtFill::inkOf(row[x]));
            }
        }
    }
    const int count = width * height;
    if (!count) return nullptr;
    if (stop()) return nullptr;

    // Distance to the nearest line, so gaps narrower than the closing stay shut (3-4 chamfer).
    std::vector<quint16> distance(count);
    const quint16 far = 60000;
    for (int i = 0; i < count; i++) distance[i] = ink[i] >= KisLineArtFill::lineInk ? 0 : far;
    auto relax = [&](int i, int j, int step) {
        if (distance[j] + step < distance[i]) distance[i] = quint16(distance[j] + step);
    };
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            const int i = y * width + x;
            if (x > 0) relax(i, i - 1, 3);
            if (y > 0) {
                relax(i, i - width, 3);
                if (x > 0) relax(i, i - width - 1, 4);
                if (x < width - 1) relax(i, i - width + 1, 4);
            }
        }
    }
    for (int y = height - 1; y >= 0; y--) {
        for (int x = width - 1; x >= 0; x--) {
            const int i = y * width + x;
            if (x < width - 1) relax(i, i + 1, 3);
            if (y < height - 1) {
                relax(i, i + width, 3);
                if (x < width - 1) relax(i, i + width + 1, 4);
                if (x > 0) relax(i, i + width - 1, 4);
            }
        }
    }
    if (stop()) return nullptr;

    // The cores of the areas: pixels further from any line than half the gap.
    const int clearance = closeGap > 0 ? 3 * closeGap / 2 : 0;
    const int speckArea = speckSize * speckSize;
    std::vector<qint32> labels(count, 0);
    std::vector<quint8> seen(count, 0);
    std::vector<qint32> stack, members;
    struct Area {
        qint64 size {0};
        bool edge {false};
    };
    std::vector<Area> areas(1);
    for (int start = 0; start < count; start++) {
        if (seen[start] || ink[start] >= KisLineArtFill::lineInk || distance[start] <= clearance) continue;
        members.clear();
        stack.push_back(start);
        seen[start] = 1;
        bool edge = false;
        while (!stack.empty()) {
            const int i = stack.back();
            stack.pop_back();
            members.push_back(i);
            const int x = i % width, y = i / width;
            edge |= x == 0 || y == 0 || x == width - 1 || y == height - 1;
            forNeighbors(i, width, height, [&](int j) {
                if (!seen[j] && ink[j] < KisLineArtFill::lineInk && distance[j] > clearance) {
                    seen[j] = 1;
                    stack.push_back(j);
                }
            });
        }
        if (int(members.size()) < speckArea) continue;
        const qint32 label = qint32(areas.size());
        areas.push_back({qint64(members.size()), edge});
        for (int i : members) labels[i] = label;
    }
    if (areas.size() < 2 || stop()) return nullptr;
    // not needed from here on
    std::vector<quint16>().swap(distance);
    std::vector<quint8>().swap(seen);
    std::vector<qint32>().swap(stack);
    std::vector<qint32>().swap(members);

    watershed(ink, labels, width, height);
    if (stop()) return nullptr;

    // the paper around the drawing: the largest area that reaches the edge
    qint32 paper = 0;
    for (size_t a = 1; a < areas.size(); a++) {
        if (areas[a].edge && (!paper || areas[a].size > areas[paper].size)) paper = qint32(a);
    }

    // Colors spread around the hue circle by the golden angle, so neighbors rarely look alike.
    std::vector<QRgb> colors(areas.size(), 0);
    for (size_t a = 1; a < areas.size(); a++) {
        if (qint32(a) == paper) continue;
        const qreal hue = std::fmod(0.11 + a * 0.6180339887, 1.0);
        const qreal lightness = 0.68 + 0.08 * ((a * 7) % 3) / 2.0;
        colors[a] = QColor::fromHslF(hue, 0.45, lightness).rgba();
    }
    QImage out(width, height, QImage::Format_ARGB32);
    for (int y = 0; y < height; y++) {
        QRgb *row = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < width; x++) {
            const qint32 label = labels[y * width + x];
            row[x] = label > 0 ? colors[label] : 0;
        }
    }
    KisPaintDeviceSP device = new KisPaintDevice(colorSpace);
    device->convertFromQImage(out, nullptr, bounds.x(), bounds.y());
    return device;
}
