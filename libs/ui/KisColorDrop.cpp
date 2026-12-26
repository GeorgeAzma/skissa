/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "KisColorDrop.h"
#include "KisStudioAimedLayer.h"
#include "KisStudioCanvasHandles.h"
#include "KisStudioMaskColors.h"
#include <KisLanczos.h>
#include "KisColorAreas.h"
#include "widgets/KisStudioValueRow.h"
#include <kis_default_bounds_base.h>
#include <kis_default_bounds.h>
#include <KisImageResolutionProxy.h>
#include <limits>
#include <QAbstractSpinBox>

#include <KisModernStyle.h>
#include "KisRedoLast.h"

#include <QApplication>
#include <QDrag>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QFutureWatcher>
#include <QMimeData>
#include <QMutex>
#include <QWaitCondition>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QTabletEvent>
#include <QTimer>
#include <QToolButton>
#include <atomic>
#include <new>
#include <vector>

#include <QtConcurrent>
#include <QtMath>

#include <KoColor.h>
#include <KoColorModelStandardIds.h>
#include <KoColorSpace.h>
#include <KoColorSpaceRegistry.h>
#include <KoCompositeOpRegistry.h>
#include <KoCanvasController.h>
#include <KoToolManager.h>
#include <KisSwatch.h>
#include <kconfiggroup.h>
#include <klocalizedstring.h>
#include <ksharedconfig.h>

#include "KisDocument.h"
#include "KisModernStyle.h"
#include "KisSettingsRegistry.h"
#include "KisStudioGlass.h"
#include "KisView.h"
#include "KisViewManager.h"
#include <kundo2stack.h>
#include "canvas/kis_canvas2.h"
#include "canvas/kis_canvas_decoration.h"
#include "floodfill/KisLineArtFill.h"
#include "floodfill/KisLineArtRegions.h"
#include "kis_canvas_resource_provider.h"
#include "kis_coordinates_converter.h"
#include "kis_command_utils.h"
#include "kis_fill_painter.h"
#include "kis_group_layer.h"
#include "input/kis_select_layer_action.h"
#include "kis_icon.h"
#include "kis_node_manager.h"
#include "kis_image.h"
#include "kis_adjustment_layer.h"
#include "kis_layer_utils.h"
#include "kis_painter.h"
#include "kis_paint_layer.h"
#include <KoProperties.h>
#include "kis_sequential_iterator.h"
#include "kis_pixel_selection.h"
#include "kis_resources_snapshot.h"
#include "kis_selection.h"
#include "kis_transaction.h"
#include "processing/fill_processing_visitor.h"
#include <commands/kis_image_layer_add_command.h>
#include <commands_new/kis_processing_command.h>
#include <commands_new/kis_update_command.h>
#include <kis_command_utils.h>
#include <kis_stroke_strategy_undo_command_based.h>

namespace
{

/// The settings a drop shares with the fill tool.
struct Options {
    int threshold {8};
    int closeGap {0};
    int speckSize {4};

    static Options read()
    {
        const KConfigGroup group = KSharedConfig::openConfig()->group("KritaFill/KisToolFill");
        Options o;
        o.threshold = qBound(1, group.readEntry<int>("thresholdAmount", 8), 100);
        o.closeGap = qBound(0, group.readEntry<int>("closeGapAmount", 0), KisColorDrop::maxGap);
        o.speckSize = qBound(0, group.readEntry<int>("speckSize", 4), 32);
        return o;
    }

    /// Kept for the next drops and the fill tool, which share them
    void write() const
    {
        KConfigGroup group = KSharedConfig::openConfig()->group("KritaFill/KisToolFill");
        group.writeEntry("thresholdAmount", threshold);
        group.writeEntry("closeGapAmount", closeGap);
        KisSettingsRegistry::instance()->scheduleSync();
    }
};

QString colorsLayerName()
{
    return i18nc("@item:layer name: flat colors under line art", "Colors");
}

/// A layer for fills' colors, marked as one: its name may change, or be another language's
KisPaintLayerSP newColorsLayer(KisImageSP image)
{
    KisPaintLayerSP layer = new KisPaintLayer(image.data(), colorsLayerName(), OPACITY_OPAQUE_U8);
    layer->setNodeProperty(KisColorDrop::colorsMark, true);
    return layer;
}

/**
 * The gap to close: the fill tool's, or one sized from the lines near \p point (a small one without lines
 * nearby, for gaps further away). \p share picks which lines: flats size it from the bolder ones, since
 * fine hatching beside them would make every gap look small.
 */
KisPixelSelectionSP regionAt(KisPaintDeviceSP reference, const QPoint &point, int threshold, int closeGap, const Options &options,
                             const QRect &bounds);

/// The widest Auto tries when the gap the lines suggest lets the fill out
constexpr int widestAutoGap = 32;

/**
 * The gap to close: the one set, or Auto, twice the width of the lines near \p point. A fill from inside a shape
 * that still runs out to the image's edge (\p threshold given) went through an opening wider than that: Auto then
 * widens the gap until the fill stays well inside, and keeps the one it had when no width does.
 */
int gapFor(const Options &options, KisPaintDeviceSP reference, const QPoint &point, const QRect &bounds, qreal share = 0.5, int threshold = -1,
           KisPixelSelectionSP *region = nullptr)
{
    if (options.closeGap > 0) return options.closeGap;
    const int width = KisLineArtFill::lineWidthNear(reference, point, bounds, share);
    const int gap = width > 0 ? qBound(4, 2 * width, 12) : 4;
    if (threshold < 0) return gap;
    auto reachesEdge = [&](const QRect &rect) {
        return rect.left() <= bounds.left() || rect.top() <= bounds.top() || rect.right() >= bounds.right() || rect.bottom() >= bounds.bottom();
    };
    // the flood made for the gap chosen is handed back, so it isn't made again
    const KisPixelSelectionSP firstRegion = regionAt(reference, point, threshold, gap, options, bounds);
    const QRect first = firstRegion->selectedExactRect();
    if (region) *region = firstRegion;
    if (!reachesEdge(first)) return gap;
    for (int wider = 2 * gap; wider <= widestAutoGap; wider *= 2) {
        const KisPixelSelectionSP widerRegion = regionAt(reference, point, threshold, wider, options, bounds);
        const QRect kept = widerRegion->selectedExactRect();
        // kept in: off the edges and a good deal smaller than what got out
        if (!kept.isEmpty() && !reachesEdge(kept) && qint64(kept.width()) * kept.height() * 2 < qint64(first.width()) * first.height()) {
            if (region) *region = widerRegion;
            return wider;
        }
    }
    return gap;
}

/**
 * \p picture with only its lines, the rest clear: a drop on line art stops at the lines, not at faint sketch
 * lines or smudges left under them. A drop on a line itself keeps the whole picture.
 */
KisPaintDeviceSP linesOnly(KisPaintDeviceSP picture, const QPoint &seed)
{
    const KoColorSpace *srgb = KoColorSpaceRegistry::instance()->rgb8();
    auto inkAt = [](const quint8 *px) { return KisLineArtFill::inkOf(qRgba(px[2], px[1], px[0], px[3])); };
    {
        const KoColor at = picture->pixel(seed).convertedTo(srgb);
        if (inkAt(at.data()) >= KisLineArtFill::lineInk) return picture;
    }
    KisPaintDeviceSP lines = new KisPaintDevice(srgb);
    lines->setDefaultBounds(picture->defaultBounds());
    const QRect bounds = picture->exactBounds() & picture->defaultBounds()->bounds();
    if (bounds.isEmpty()) return lines;
    const int width = bounds.width();
    std::vector<quint8> raw(size_t(width) * picture->pixelSize()), row(size_t(width) * 4);
    const bool isSrgb = *picture->colorSpace() == *srgb;
    for (int y = bounds.top(); y <= bounds.bottom(); y++) {
        picture->readBytes(isSrgb ? row.data() : raw.data(), bounds.left(), y, width, 1);
        if (!isSrgb) {
            picture->colorSpace()->convertPixelsTo(raw.data(), row.data(), srgb, width, KoColorConversionTransformation::internalRenderingIntent(),
                                                   KoColorConversionTransformation::internalConversionFlags());
        }
        for (int x = 0; x < width; x++) {
            quint8 *px = row.data() + size_t(x) * 4;
            if (inkAt(px) < KisLineArtFill::lineInk) std::fill(px, px + 4, quint8(0));
        }
        lines->writeBytes(row.data(), bounds.left(), y, width, 1);
    }
    return lines;
}

/// What a fill from \p point would cover.
KisPixelSelectionSP regionAt(KisPaintDeviceSP reference, const QPoint &point, int threshold, int closeGap, const Options &options,
                             const QRect &bounds)
{
    KisFillPainter painter;
    painter.setFillThreshold(threshold);
    painter.setOpacitySpread(100);
    painter.setCloseGap(closeGap);
    painter.setLineArt(true, options.speckSize);
    painter.setAntiAlias(false);
    painter.setCareForSelection(false);
    painter.setUseCompositing(true);
    painter.setWidth(bounds.width());
    painter.setHeight(bounds.height());
    return painter.createFloodSelection(new KisPixelSelection(), point.x(), point.y(), reference, nullptr);
}

/// A sparse look at \p device around \p point, every fourth pixel and row as far as a shape's outline is, and further
/// while there is only paper (the middle of a large empty shape): how much of it is paper (clear, or light and gray: white, cream, a scan's off-white) and clear, and how its ink lies
struct Look {
    int all {0};
    int paper {0};
    int clear {0};
    /// Ink in runs across rows and down columns, of lines (thin, or thin across) and of shapes
    qint64 thinInk {0};
    qint64 wideInk {0};

    /// drawn in lines: most of its ink is thin
    bool lines() const { return thinInk + wideInk > 0 && thinInk >= wideInk; }

    /// covered with paint, light or dark: line art leaves most of its layer paper, however dark its lines
    bool painting() const { return all > 64 && paper * 10 < all * 3; }
};

/// A line is at most this wide
constexpr int lineWidth = 32;

Look lookAt(KisPaintDeviceSP device, const QPoint &point)
{
    Look look;
    if (!device) return look;
    const QRect bounds = device->defaultBounds()->bounds();
    auto around = [&](int reach) { return QRect(point - QPoint(reach, reach), QSize(2 * reach, 2 * reach)) & bounds; };
    int reach = 384;
    int step = 4;
    QRect window = around(reach);
    if (window.isEmpty()) return look;
    const KoColorSpace *srgb = KoColorSpaceRegistry::instance()->rgb8();
    const bool isSrgb = *device->colorSpace() == *srgb;
    std::vector<quint8> raw, colors;
    std::vector<char> inked;
    // the pixels of a row or column as blue, green, red, alpha
    auto read = [&](int x, int y, int w, int h) -> const quint8 * {
        const int length = std::max(w, h);
        raw.resize(size_t(length) * device->pixelSize());
        colors.resize(size_t(length) * 4);
        device->readBytes(raw.data(), x, y, w, h);
        if (isSrgb) return raw.data();
        device->colorSpace()->convertPixelsTo(raw.data(), colors.data(), srgb, length, KoColorConversionTransformation::internalRenderingIntent(),
                                              KoColorConversionTransformation::internalConversionFlags());
        return colors.data();
    };
    auto isInk = [](const quint8 *px) {
        return px[3] >= 128 && KisLineArtFill::inkOf(qRgba(px[2], px[1], px[0], px[3])) >= KisLineArtFill::lineInk;
    };
    // a long run of ink lies along a line when it is thin across, at two of three places
    auto alongLine = [&](int x, int y, bool row, int length) {
        int thin = 0;
        for (int part = 1; part <= 3; part++) {
            const int at = length * part / 4;
            const quint8 *p = row ? read(x + at, y - lineWidth, 1, 2 * lineWidth + 1) : read(x - lineWidth, y + at, 2 * lineWidth + 1, 1);
            int across = 1;
            for (int i = lineWidth - 1; i >= 0 && isInk(p + i * 4); i--) across++;
            for (int i = lineWidth + 1; i <= 2 * lineWidth && isInk(p + i * 4); i++) across++;
            if (across <= lineWidth) thin++;
        }
        return thin >= 2;
    };
    // a line of pixels, every one read for its runs of ink, every fourth counted
    auto scan = [&](int x, int y, int w, int h, bool counted) {
        const int length = std::max(w, h);
        const quint8 *p = read(x, y, w, h);
        inked.assign(size_t(length), 0);
        for (int i = 0; i < length; i++) {
            const quint8 *px = p + size_t(i) * 4;
            inked[size_t(i)] = isInk(px);
            if (!counted || i % 4) continue;
            look.all++;
            const int high = std::max({px[0], px[1], px[2]}), low = std::min({px[0], px[1], px[2]});
            if (px[3] < 128) look.clear++;
            if (px[3] < 128 || (low >= 200 && high - low <= 40)) look.paper++;
        }
        for (int i = 0; i < length;) {
            if (!inked[size_t(i)]) {
                i++;
                continue;
            }
            int end = i;
            while (end < length && inked[size_t(end)]) end++;
            const bool row = h == 1;
            const bool line = end - i <= lineWidth || alongLine(row ? x + i : x, row ? y : y + i, row, end - i);
            (line ? look.thinInk : look.wideInk) += end - i;
            i = end;
        }
    };
    while (true) {
        look = Look();
        for (int y = window.top(); y <= window.bottom(); y += step) scan(window.left(), y, window.width(), 1, true);
        for (int x = window.left(); x <= window.right(); x += step) scan(x, window.top(), 1, window.height(), false);
        if (look.thinInk + look.wideInk > 0 || look.paper < look.all || reach > 16384) return look;
        reach *= 2;
        step *= 2;
        const QRect wider = around(reach);
        if (wider == window) return look;
        window = wider;
    }
}

/**
 * How a drop fills by color: the layer that takes it, and whether it recolors that layer's own pixels (a painting, a
 * flat of a Colors layer) or paints over the picture as it is seen, on a clear layer above it. Empty where the drop
 * fills line art, which closes gaps and reaches under the lines instead.
 */
struct ByColor {
    KisNodeSP node;
    bool inPlace {true};

    explicit operator bool() const { return node; }
    bool operator==(const ByColor &other) const { return node == other.node && inPlace == other.inPlace; }
};

ByColor byColorAt(KisImageSP image, KisNodeSP active, const QPoint &point)
{
    ByColor way;
    if (!image || !active || !qobject_cast<KisPaintLayer *>(active.data()) || !active->isEditable()) return way;
    auto flatAt = [&point](KisNodeSP node) { return KisColorDrop::isColorsLayer(node) && node->paintDevice()->pixel(point).opacityU8() >= 128; };
    if (KisColorDrop::isColorsLayer(active)) {
        if (flatAt(active)) way.node = active;
        return way;
    }
    // a flat beside the line art
    for (KisNodeSP beside : {active->prevSibling(), active->nextSibling()}) {
        if (flatAt(beside)) {
            way.node = beside;
            return way;
        }
    }
    // line art (on its layer, or as the picture shows: its ink mostly thin) closes gaps and fills under the lines instead
    const Look own = lookAt(active->paintDevice(), point);
    if (own.lines() || lookAt(image->projection(), point).lines()) return way;
    // a picture of colors and shapes: the layer's own paint under the drop is recolored, a clear spot painted over as it is seen
    way.node = active;
    way.inPlace = active->paintDevice()->pixel(point).opacityU8() >= 128;
    return way;
}

/**
 * The layer a drop changes: the active one, unless that holds paint of its own but none under the drop (another part's
 * layer, or one hidden there by the layers above), where the flat or painting seen there is recolored on its own layer.
 * An empty layer is a fresh sheet and takes the drop.
 */
KisNodeSP seenLayer(KisCanvas2 *canvas, KisImageSP image, KisNodeSP active, const QPoint &point)
{
    if (!canvas || !image || !active || !qobject_cast<KisPaintLayer *>(active.data())) return active;
    const KisPaintDeviceSP own = active->paintDevice();
    if (!own || own->extent().isEmpty()) return active;
    return KisStudioAimedLayer::at(canvas, active, point, 128, [&](KisNodeSP node) {
        if (!node->paintDevice()) return false;
        const ByColor way = byColorAt(image, node, point);
        return way && way.inPlace && way.node == node;
    });
}

/// Spread as the smallest color step that is an edge, in Oklab distance: 8 about the least difference the eye notices
/// (0.02), 100 a quarter of black to white
qreal stepOf(int spread)
{
    return 0.0025 * spread;
}

int spreadOf(qreal step)
{
    return qBound(1, qRound(step / 0.0025), 100);
}

/// What a drop by color covers, worked out by KisColorAreas over \c bounds, and the Spread it was found with
struct Covered {
    KisPixelSelectionSP region;
    QSharedPointer<const KisColorAreas::Cover> cover;
    QRect bounds;
    int spread {0};

    explicit operator bool() const { return region; }
};

/// What a drop at \p point covers; \p spread 0 finds it for the area there
Covered coveredAt(const KisColorAreas &areas, const QPoint &point, int reach, int spread, bool everywhere)
{
    Covered covered;
    const qreal step = spread > 0 ? stepOf(spread) : areas.autoStep(point, reach);
    covered.spread = spreadOf(step);
    covered.bounds = areas.bounds();
    auto cover = QSharedPointer<KisColorAreas::Cover>::create(areas.cover(point, reach, step, everywhere));
    covered.region = new KisPixelSelection();
    const QRect rect = cover->rect, bounds = covered.bounds;
    for (int y = rect.top(); !rect.isEmpty() && y <= rect.bottom(); y++) {
        covered.region->writeBytes(cover->mask.data() + size_t(y - bounds.top()) * bounds.width() + (rect.left() - bounds.left()), rect.left(), y,
                                   rect.width(), 1);
    }
    covered.cover = cover;
    return covered;
}

/**
 * \p covered made \p color, written into \p device, so that it looks as if the area had been painted that color.
 * \p seen is the picture before the fill: \p device's own pixels when it is recolored in place, else the picture as it
 * is seen, painted over on \p device (a clear layer above it). A pixel at its edge is a blend of the color inside and
 * the color beyond (premultiplied, in the picture's own encoding, where its edges were blended: the two colors' line,
 * as in Levin's matting); its share of the inside color, found by least squares, takes the new color. Over the
 * picture the area is solid and its edge is the least see-through paint, no less than its share, that laid over the
 * picture looks right. A clear area (\p clear) gets the color under what is there. With \p preview, \p device (empty)
 * gets the picture as it will look, only where it changes. Returns what changed.
 */
QRect fillByColor(KisPaintDeviceSP device, KisPaintDeviceSP seen, const Covered &covered, const KoColor &color, bool inPlace, bool clear, bool preview)
{
    const KisColorAreas::Cover &cover = *covered.cover;
    const QRect bounds = covered.bounds;
    if (cover.rect.isEmpty()) return QRect();
    constexpr int reach = KisColorAreas::edgeReach;
    const QRect rect = cover.rect.adjusted(-reach, -reach, reach, reach) & bounds;
    const KoColorSpace *cs = device->colorSpace();
    const KoColorSpace *seenCs = seen->colorSpace();
    const KoColorProfile *profile = seenCs->colorModelId() == RGBAColorModelID ? seenCs->profile() : nullptr;
    const KoColorSpace *floats = KoColorSpaceRegistry::instance()->colorSpace(RGBAColorModelID.id(), Float32BitsColorDepthID.id(), profile);
    const KoColor own = color.convertedTo(cs);
    KoColor solid = own;
    cs->setOpacity(solid.data(), OPACITY_OPAQUE_U8, 1);
    const KoColor paintF = color.convertedTo(floats);
    const float *paint = reinterpret_cast<const float *>(paintF.data());
    const int pixelSize = cs->pixelSize(), seenSize = seenCs->pixelSize();
    const auto intent = KoColorConversionTransformation::internalRenderingIntent();
    const auto flags = KoColorConversionTransformation::internalConversionFlags();
    const int bw = bounds.width();
    auto inArea = [&](int x, int y) { return cover.mask[size_t(y - bounds.top()) * bw + (x - bounds.left())] != 0; };

    // tiles on Krita's own tile grid, so no two threads write one tile
    constexpr int tile = 128;
    QVector<QRect> tiles;
    for (int y = rect.top() - ((rect.top() % tile) + tile) % tile; y <= rect.bottom(); y += tile) {
        for (int x = rect.left() - ((rect.left() % tile) + tile) % tile; x <= rect.right(); x += tile) {
            const QRect t = QRect(x, y, tile, tile) & rect;
            if (!t.isEmpty()) tiles.append(t);
        }
    }
    QtConcurrent::blockingMap(tiles, [&](const QRect &t) {
        // the edge pixels in the tile
        std::vector<KisColorAreas::Blend> blends;
        for (int y = t.top(); y <= t.bottom(); y++) {
            const int first = (y - bounds.top()) * bw + (t.left() - bounds.left()), last = first + t.width() - 1;
            auto it = std::lower_bound(cover.blends.begin(), cover.blends.end(), first, [](const KisColorAreas::Blend &b, int at) { return b.at < at; });
            for (; it != cover.blends.end() && it->at <= last; ++it) blends.push_back(*it);
        }
        bool whole = blends.empty(), any = !blends.empty();
        for (int y = t.top(); y <= t.bottom(); y++) {
            for (int x = t.left(); x <= t.right(); x++) {
                const bool in = inArea(x, y);
                whole = whole && in;
                any = any || in;
            }
        }
        if (!any) return;
        if (whole && !inPlace) {
            device->fill(t, solid);
            return;
        }
        // read as far around as an edge pixel's two colors may be
        const QRect wide = blends.empty() ? t : t.adjusted(-reach, -reach, reach, reach) & bounds;
        const int w = wide.width(), h = wide.height();
        auto index = [&](int x, int y) { return size_t(y - wide.top()) * w + size_t(x - wide.left()); };
        auto indexOf = [&](int at) { return index(bounds.left() + at % bw, bounds.top() + at / bw); };
        std::vector<quint8> pixels(size_t(w) * h * seenSize);
        seen->readBytes(pixels.data(), wide);
        // the tile as it will be written: nothing yet for a preview, else the layer as it is
        std::vector<quint8> out(size_t(t.width()) * t.height() * pixelSize, 0);
        if (preview) {
            cs->setOpacity(out.data(), OPACITY_TRANSPARENT_U8, t.width() * t.height());
        } else if (inPlace) {
            for (int y = t.top(); y <= t.bottom(); y++) {
                memcpy(out.data() + size_t(y - t.top()) * t.width() * pixelSize, pixels.data() + index(t.left(), y) * seenSize,
                       size_t(t.width()) * pixelSize);
            }
        } else {
            device->readBytes(out.data(), t);
        }
        auto outAt = [&](int x, int y) { return out.data() + (size_t(y - t.top()) * t.width() + (x - t.left())) * pixelSize; };
        // the area itself; on a clear area, paint there goes over the color
        std::vector<QPoint> under;
        for (int y = t.top(); y <= t.bottom(); y++) {
            for (int x = t.left(); x <= t.right(); x++) {
                if (!inArea(x, y)) continue;
                if (!inPlace) {
                    memcpy(outAt(x, y), solid.data(), pixelSize);
                    continue;
                }
                const quint8 *src = pixels.data() + index(x, y) * seenSize;
                if (clear && seenCs->opacityU8(src) > 0) {
                    under.push_back(QPoint(x, y));
                    continue;
                }
                memcpy(outAt(x, y), own.data(), pixelSize);
                cs->setOpacity(outAt(x, y), clear ? 1.0 : seenCs->opacityF(src), 1);
            }
        }
        if (blends.empty() && under.empty()) {
            device->writeBytes(out.data(), t);
            return;
        }
        // premultiplied, so a blend is a straight line between two colors, transparency included
        std::vector<float> f(size_t(w) * h * 4);
        seenCs->convertPixelsTo(pixels.data(), reinterpret_cast<quint8 *>(f.data()), floats, w * h, intent, flags);
        for (size_t i = 0; i < size_t(w) * h; i++) {
            for (int c = 0; c < 3; c++) f[i * 4 + c] *= f[i * 4 + 3];
        }
        std::vector<QPoint> changed;
        std::vector<float> results;
        for (const QPoint &at : under) {
            const float *p = f.data() + index(at.x(), at.y()) * 4;
            float q[4];
            for (int c = 0; c < 3; c++) q[c] = p[c] + (1 - p[3]) * paint[c];
            q[3] = 1;
            changed.push_back(at);
            results.insert(results.end(), q, q + 4);
        }
        // over the picture: what the layer holds at the edge, which the paint goes over
        std::vector<float> layer;
        if (!inPlace && !preview && !blends.empty()) {
            std::vector<quint8> held(blends.size() * pixelSize);
            for (size_t k = 0; k < blends.size(); k++) {
                memcpy(held.data() + k * pixelSize, outAt(bounds.left() + blends[k].at % bw, bounds.top() + blends[k].at / bw), pixelSize);
            }
            layer.resize(blends.size() * 4);
            cs->convertPixelsTo(held.data(), reinterpret_cast<quint8 *>(layer.data()), floats, int(blends.size()), intent, flags);
        }
        for (size_t k = 0; k < blends.size(); k++) {
            const KisColorAreas::Blend &blend = blends[k];
            const QPoint at(bounds.left() + blend.at % bw, bounds.top() + blend.at / bw);
            const float *p = f.data() + indexOf(blend.at) * 4;
            const float *o = f.data() + indexOf(blend.inside) * 4;
            // a mark on the area moves with it; an edge pixel by its share of the inside color, by least squares: the
            // pixel as share × the inside color + the rest × the color beyond
            float share = 1;
            if (blend.beyond >= 0) {
                const float *b = f.data() + indexOf(blend.beyond) * 4;
                float along = 0, span2 = 0;
                for (int c = 0; c < 4; c++) {
                    along += (p[c] - b[c]) * (o[c] - b[c]);
                    span2 += (o[c] - b[c]) * (o[c] - b[c]);
                }
                const float read = span2 > 1e-8f ? qBound(0.0f, along / span2, 1.0f) : 0.0f;
                // How well that reading explains the pixel: off the two colors' line (a seam darker than either where
                // two near alike shapes overlap) or with the two alike, the pixel says little, and where it lies
                // between the two sides does: the share then follows the distances, as an edge's anti-aliasing would
                float off2 = 0;
                for (int c = 0; c < 4; c++) {
                    const float d = p[c] - b[c] - read * (o[c] - b[c]);
                    off2 += d * d;
                }
                const float trust = span2 / (span2 + off2 + 1e-12f);
                auto gap = [&](int other) { return std::hypot(float(other % bw - blend.at % bw), float(other / bw - blend.at / bw)); };
                const float toInside = gap(blend.inside), toBeyond = gap(blend.beyond);
                const float placed = toBeyond / std::max(toInside + toBeyond, 1e-6f);
                share = trust * read + (1 - trust) * placed;
            }
            if (share <= 0) continue;
            // the inside color made the new one: as opaque as it was, or on a clear area, opaque
            float made[4];
            for (int c = 0; c < 3; c++) made[c] = paint[c] * (clear ? 1.0f : o[3]);
            made[3] = clear ? 1.0f : o[3];
            float target[4];
            for (int c = 0; c < 4; c++) target[c] = p[c] + share * (made[c] - o[c]);
            target[3] = qBound(0.0f, target[3], 1.0f);
            for (int c = 0; c < 3; c++) target[c] = qBound(0.0f, target[c], target[3]);
            float q[4];
            if (inPlace || preview) {
                memcpy(q, target, sizeof(q));
            } else {
                // paint that, laid over the picture, gives the target: as see-through as it can be but no less than its
                // share, so the layer holds the area's shape, then laid over what the layer already holds
                float alpha;
                if (p[3] < 0.999f) {
                    alpha = qBound(0.0f, (target[3] - p[3]) / (1 - p[3]), 1.0f);
                } else {
                    alpha = share;
                    for (int c = 0; c < 3; c++) {
                        if (target[c] < p[c] && p[c] > 0) alpha = std::max(alpha, (p[c] - target[c]) / p[c]);
                        if (target[c] > p[c] && p[c] < 1) alpha = std::max(alpha, (target[c] - p[c]) / (1 - p[c]));
                    }
                    alpha = qBound(0.0f, alpha, 1.0f);
                }
                const float *held = layer.data() + k * 4;
                for (int c = 0; c < 3; c++) {
                    const float added = qBound(0.0f, target[c] - (1 - alpha) * p[c], alpha);
                    q[c] = added + (1 - alpha) * held[c] * held[3];
                }
                q[3] = alpha + (1 - alpha) * held[3];
            }
            changed.push_back(at);
            results.insert(results.end(), q, q + 4);
        }
        for (size_t k = 0; k < changed.size(); k++) {
            float *q = results.data() + k * 4;
            q[3] = qBound(0.0f, q[3], 1.0f);
            for (int c = 0; c < 3; c++) q[c] = q[3] > 1e-6f ? std::max(0.0f, q[c]) / q[3] : 0.0f;
        }
        std::vector<quint8> native(changed.size() * pixelSize);
        floats->convertPixelsTo(reinterpret_cast<const quint8 *>(results.data()), native.data(), cs, int(changed.size()), intent, flags);
        for (size_t k = 0; k < changed.size(); k++) memcpy(outAt(changed[k].x(), changed[k].y()), native.data() + k * pixelSize, pixelSize);
        device->writeBytes(out.data(), t);
    });
    return rect;
}

/// The picture as it will look after a fill by color, only where it changes, at most \p longest pixels across
QImage previewOf(KisPaintDeviceSP seen, const Covered &covered, const KoColor &color, bool inPlace, const QPoint &seed, QRect *rect, int longest = 4096)
{
    KisPaintDeviceSP shown = new KisPaintDevice(seen->colorSpace());
    const bool clear = seen->pixel(seed).opacityU8() < 128;
    *rect = fillByColor(shown, seen, covered, color, inPlace, clear, true);
    if (rect->isEmpty()) return QImage();
    QImage image = shown->convertToQImage(nullptr, *rect);
    if (std::max(image.width(), image.height()) > longest) image = image.scaled(QSize(longest, longest), Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return image;
}

/// \p region in \p color, at most 1600 pixels across.
QImage tintedOverlay(KisPixelSelectionSP region, const QRect &rect, const QColor &color)
{
    if (rect.isEmpty()) return QImage();
    QImage mask(rect.size(), QImage::Format_Alpha8);
    QVector<quint8> bytes(rect.width() * rect.height());
    region->readBytes(bytes.data(), rect);
    for (int y = 0; y < rect.height(); y++) memcpy(mask.scanLine(y), bytes.constData() + y * rect.width(), rect.width());
    const qreal scale = qMin<qreal>(1.0, 1600.0 / qMax(rect.width(), rect.height()));
    if (scale < 1) mask = KisLanczos::scaled(mask, (QSizeF(rect.size()) * scale).toSize().expandedTo(QSize(1, 1)));
    QImage overlay(mask.size(), QImage::Format_ARGB32_Premultiplied);
    // as the fill will look
    overlay.fill(color);
    QPainter painter(&overlay);
    painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    painter.drawImage(0, 0, mask);
    return overlay;
}

/// Where in \p selection a drop at \p point lands: there, or the nearest selected pixel within \p reach, so a drop
/// on the selection's outline fills it; (-1, -1) when it lands outside
QPoint onSelection(KisSelectionSP selection, const QPoint &point, int reach)
{
    if (!selection) return QPoint(-1, -1);
    KisPixelSelectionSP pixels = selection->projection();
    if (pixels->pixel(point).opacityU8() > 0) return point;
    const QRect around = QRect(point, QSize(1, 1)).adjusted(-reach, -reach, reach, reach);
    QVector<quint8> bytes(around.width() * around.height());
    pixels->readBytes(bytes.data(), around);
    QPoint nearest(-1, -1);
    int best = std::numeric_limits<int>::max();
    for (int y = 0; y < around.height(); y++) {
        for (int x = 0; x < around.width(); x++) {
            if (!bytes[y * around.width() + x]) continue;
            const int dx = x - reach;
            const int dy = y - reach;
            const int distance = dx * dx + dy * dy;
            if (distance <= reach * reach && distance < best) {
                best = distance;
                nearest = around.topLeft() + QPoint(x, y);
            }
        }
    }
    return nearest;
}

/// The area under the color as the drag goes.
class Preview : public KisCanvasDecoration
{
public:
    explicit Preview(QPointer<KisView> view)
        : KisCanvasDecoration(QStringLiteral("colorDropPreview"), view)
    {
        setVisible(true);
    }

    QImage overlay;
    QRect rect;

protected:
    void drawDecoration(QPainter &gc, const QRectF &, const KisCoordinatesConverter *converter, KisCanvas2 *) override
    {
        if (overlay.isNull()) return;
        gc.save();
        gc.setTransform(converter->imageToWidgetTransform(), false);
        gc.setRenderHint(QPainter::SmoothPixmapTransform, true);
        gc.drawImage(QRectF(rect), overlay);
        gc.restore();
    }
};

/// The button by a drop that keeps filling with its color: a fill bucket on a round chip.
class KeepFillingChip : public QToolButton
{
public:
    explicit KeepFillingChip(QWidget *parent)
        : QToolButton(parent)
    {
        setCheckable(true);
        setFixedSize(34, 34);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setIcon(KisIconUtils::loadIcon(QStringLiteral("krita_tool_color_fill")));
        setIconSize(QSize(18, 18));
        setToolTip(i18nc("@info:tooltip", "Keep filling"));
    }

    QColor color;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        // on, or under the pointer: a ring around it
        if (isChecked() || underMouse()) {
            QColor ring = palette().color(QPalette::WindowText);
            ring.setAlphaF(isChecked() ? 0.9 : 0.3);
            painter.setPen(QPen(ring, 1.5));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(QRectF(rect()).adjusted(0.75, 0.75, -0.75, -0.75));
        }
        // a drop of the color it fills with, the bucket on it in an ink that shows
        painter.setPen(QPen(QColor(0, 0, 0, 50), 1));
        painter.setBrush(color);
        painter.drawEllipse(QRectF(rect()).adjusted(3.5, 3.5, -3.5, -3.5));
        const QColor ink = qGray(color.rgb()) > 150 ? QColor(24, 24, 24) : QColor(Qt::white);
        QPixmap glyph = window() && window()->windowHandle() ? icon().pixmap(window()->windowHandle(), iconSize()) : icon().pixmap(iconSize());
        {
            QPainter tint(&glyph);
            tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
            tint.fillRect(glyph.rect(), ink);
        }
        painter.drawPixmap(QRect(QPoint((width() - iconSize().width()) / 2, (height() - iconSize().height()) / 2), iconSize()), glyph);
    }
};

/**
 * By a drop: how it filled, changed in place (the fill is made again while it is the newest step), and the
 * bucket that keeps filling with its color. It goes a moment after the pointer leaves it.
 */
class DropPanel : public QWidget
{
public:
    explicit DropPanel(QWidget *canvas)
        : QWidget(canvas)
    {
        setAttribute(Qt::WA_Hover);
        // a pen's taps stay on the panel (its sliders get them as mouse presses), not on the canvas under it
        setAttribute(Qt::WA_NoMousePropagation);
        // the canvas under it hides the pointer (it draws the brush's outline instead), which the panel would take on
        setCursor(Qt::ArrowCursor);
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(KisModernStyle::space2, KisModernStyle::space2, KisModernStyle::space3, KisModernStyle::space2);
        row->setSpacing(KisModernStyle::space2);
        bucket = new KeepFillingChip(this);
        row->addWidget(bucket, 0, Qt::AlignVCenter);
        // the values as the Studio's rows: drag, a click on the bar, double-click types, right-click resets
        auto *grid = new QVBoxLayout();
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setSpacing(KisModernStyle::hairline);
        auto value = [this](const QString &name, int low, int high, const QString &suffix, int reset) {
            auto *valueRow = new KisStudioValueRow(name, this);
            KisStudioValueRow::Range range;
            range.minimum = low;
            range.maximum = high;
            range.suffix = suffix;
            valueRow->setRange(range);
            valueRow->setClickSetsValue(true);
            valueRow->setDefaultValue(reset);
            valueRow->setCompact(true);
            valueRow->setMinimumWidth(10 * fontMetrics().averageCharWidth() + 120);
            return valueRow;
        };
        gap = value(i18nc("color drop: openings in the lines it closes", "Gap"), 0, KisColorDrop::maxGap, i18nc("unit", " px"), 0);
        gap->setToolTip(i18nc("@info:tooltip", "Seals breaks in the lines"));
        spread = value(i18nc("color drop: how far into similar colors it fills", "Spread"), 1, 100, QString(), 8);
        {
            // by ratios: the small values, where most fills are, get most of the bar
            KisStudioValueRow::Range range = spread->range();
            range.size = true;
            spread->setRange(range);
        }
        spread->setToolTip(i18nc("@info:tooltip", "Higher takes in nearby shades"));
        grid->addWidget(gap);
        grid->addWidget(spread);
        row->addLayout(grid);
        // the fill is made as it drops: done keeps it as it is, cancel takes it back
        auto *ends = new QHBoxLayout();
        ends->setContentsMargins(0, 0, 0, 0);
        ends->setSpacing(KisModernStyle::hairline);
        auto end = [this](const QString &icon, const QString &toolTip) {
            auto *button = new QToolButton(this);
            button->setIcon(KisIconUtils::loadIcon(icon));
            button->setToolTip(toolTip);
            button->setAutoRaise(true);
            button->setFocusPolicy(Qt::NoFocus);
            button->setFixedSize(28, 26);
            return button;
        };
        // every area of the color, not only the one dropped on
        everywhere = end(QStringLiteral("studio_everywhere"), i18nc("@info:tooltip color drop", "Every area of this color"));
        everywhere->setCheckable(true);
        QObject::connect(everywhere, &QToolButton::toggled, everywhere, [this]() { showEverywhere(); });
        done = end(QStringLiteral("studio_done"), i18nc("@info:tooltip", "Done (Enter)"));
        cancel = end(QStringLiteral("studio_cancel"), i18nc("@info:tooltip", "Take back the fill (Esc)"));
        ends->addWidget(everywhere);
        ends->addWidget(done);
        ends->addWidget(cancel);
        row->addLayout(ends);
        row->setAlignment(ends, Qt::AlignVCenter);
        for (QWidget *widget : std::initializer_list<QWidget *>{gap, spread, everywhere}) {
            KisStudioGlass::setSeeThrough(widget, true);
        }
        adjustSize();
    }

    KeepFillingChip *bucket {nullptr};
    KisStudioValueRow *gap {nullptr};
    KisStudioValueRow *spread {nullptr};
    QToolButton *everywhere {nullptr};

    /// Drawn solid while on
    void showEverywhere()
    {
        everywhere->setIcon(KisIconUtils::loadIcon(everywhere->isChecked() ? QStringLiteral("studio_everywhere_on") : QStringLiteral("studio_everywhere")));
    }
    QToolButton *done {nullptr};
    QToolButton *cancel {nullptr};

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QPainterPath shape = KisStudioGlass::paint(painter, this, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), KisModernStyle::panelRadius);
        QColor border = palette().color(QPalette::WindowText);
        border.setAlphaF(0.14);
        KisStudioGlass::paintBorder(painter, this, shape, border);
    }

    bool event(QEvent *event) override
    {
        // presses on the panel stay on it, not on the canvas under it
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease) {
            QWidget::event(event);
            event->accept();
            return true;
        }
        return QWidget::event(event);
    }
};

using Target = KisColorDrop::FillTarget;

bool isColorsLayer(KisNodeSP node, bool multiply)
{
    // layers from before the mark are known by their name
    return node && qobject_cast<KisPaintLayer *>(node.data())
        && (node->nodeProperties().boolProperty(KisColorDrop::colorsMark) || node->name() == colorsLayerName())
        && node->isEditable() && (node->compositeOpId() == COMPOSITE_MULT) == multiply;
}

/**
 * The layer to fill. When the active layer holds the lines around \p point, the fill goes on a layer of its
 * own: below clear line art, or above opaque line art with Multiply, so the lines stay on top either way.
 */
Target targetFor(KisImageSP image, KisNodeSP active, const QPoint &point)
{
    Target target;
    // a painting: the layer it is on takes the paint, as a brush's would
    if (active && qobject_cast<KisPaintLayer *>(active.data()) && !isColorsLayer(active, false) && !isColorsLayer(active, true)
        && KisColorDrop::isPaintingAt(active, point)) {
        target.node = active;
        return target;
    }
    if (!active) {
        target.newLayer = newColorsLayer(image);
        target.parent = image->root();
        target.above = image->root()->lastChild();
        return target;
    }
    if (!qobject_cast<KisPaintLayer *>(active.data())) {
        // a group, a mask or a layer that cannot be painted: a new layer above it (above a mask's layer)
        KisNodeSP anchor = active;
        while (anchor->parent() && !qobject_cast<KisLayer *>(anchor.data())) anchor = anchor->parent();
        target.newLayer = newColorsLayer(image);
        target.parent = anchor->parent() ? anchor->parent() : image->root();
        target.above = anchor->parent() ? anchor : image->root()->lastChild();
        return target;
    }

    // a layer of colors from earlier drops takes the next ones too
    if (isColorsLayer(active, false) || isColorsLayer(active, true)) {
        target.node = active;
        return target;
    }

    // Lines are the dark ink of the picture around the point; does the active layer hold them? Far enough around
    // that the middle of a large shape still sees its outline
    const QRect window = QRect(point - QPoint(768, 768), QSize(1536, 1536)) & image->bounds();
    // and is the layer's paper (what isn't ink) clear, or painted? Counted over the window: the point itself may
    // be on a line. Every other row is enough, as the counts are compared as shares and lines cross rows; of the
    // layer only its opacity is read, and the picture is converted only if it isn't 8-bit sRGB already.
    KisPaintDeviceSP picture = image->projection();
    KisPaintDeviceSP own = active->paintDevice();
    const KoColorSpace *srgb = KoColorSpaceRegistry::instance()->rgb8();
    const bool pictureIsSrgb = *picture->colorSpace() == *srgb;
    const int width = window.width();
    std::vector<quint8> pictureRow(size_t(width) * picture->pixelSize()), colors(size_t(width) * 4);
    std::vector<quint8> ownRow(size_t(width) * own->pixelSize()), ownAlpha(static_cast<size_t>(width));
    int lines = 0, held = 0, clear = 0, opaque = 0;
    for (int y = window.top(); !window.isEmpty() && y <= window.bottom(); y += 2) {
        picture->readBytes(pictureRow.data(), window.left(), y, width, 1);
        if (!pictureIsSrgb) {
            picture->colorSpace()->convertPixelsTo(pictureRow.data(), colors.data(), srgb, width,
                                                   KoColorConversionTransformation::internalRenderingIntent(),
                                                   KoColorConversionTransformation::internalConversionFlags());
        }
        own->readBytes(ownRow.data(), window.left(), y, width, 1);
        own->colorSpace()->copyOpacityU8(ownRow.data(), ownAlpha.data(), width);
        // blue, green, red, alpha
        const quint8 *p = pictureIsSrgb ? pictureRow.data() : colors.data();
        for (int x = 0; x < width; x++, p += 4) {
            if (KisLineArtFill::inkOf(qRgba(p[2], p[1], p[0], p[3])) < KisLineArtFill::lineInk) {
                (ownAlpha[x] < 128 ? clear : opaque)++;
                continue;
            }
            lines++;
            if (ownAlpha[x] >= 128) held++;
        }
    }
    // half the rows were counted
    if (lines * 2 < 24 || held * 5 < lines * 3) {
        target.node = active;
        return target;
    }
    const bool clearPaper = clear >= opaque;
    KisNodeSP neighbor = clearPaper ? active->prevSibling() : active->nextSibling();
    if (isColorsLayer(neighbor, !clearPaper)) {
        target.node = neighbor;
        return target;
    }
    target.newLayer = newColorsLayer(image);
    if (!clearPaper) target.newLayer->setCompositeOpId(COMPOSITE_MULT);
    target.parent = active->parent() ? active->parent() : image->root();
    target.above = clearPaper ? active->prevSibling() : active;
    return target;
}

void addLayerJob(KisImageSP image, KisStrokeId stroke, const Target &target)
{
    if (!target.newLayer) return;
    image->addJob(stroke, new KisStrokeStrategyUndoCommandBased::Data(
                              KUndo2CommandSP(new KisImageLayerAddCommand(image, target.newLayer, target.parent, target.above)),
                              false, KisStrokeJobData::SEQUENTIAL, KisStrokeJobData::EXCLUSIVE));
}

} // namespace

struct KisColorDrop::Private {
    KisColorDrop *q {nullptr};
    QPointer<KisView> view;
    KisSharedPtr<Preview> preview;

    KoColor color;
    Options options;
    QPoint pointer;
    QPoint seed {-1, -1};
    int threshold {8};
    /// The area last shown, to skip work while the pointer stays inside it.
    KisPixelSelectionSP region;
    /// How it was worked out, so a drop on it takes it over instead of working it out again
    ByColor previewWay;
    KisPaintDeviceSP previewReference;
    Covered previewCovered;
    QPoint previewSeed {-1, -1};
    int previewReach {1};
    bool previewEverywhere {false};
    /// The last picture's edges and areas, read once while it stays as it is (the device and its sequence number)
    QSharedPointer<KisColorAreas> areas;
    const KisPaintDevice *areasOf {nullptr};
    int areasSequence {-1};
    /// The picture's lines (linesOnly) for line art drops, kept while the picture doesn't change
    KisPaintDeviceSP linesCache;
    const KisPaintDevice *linesOf {nullptr};
    int linesSequence {-1};
    /// The areas those lines enclose (Auto), kept the same way
    QSharedPointer<const KisLineArtRegions> regionsCache;
    const KisPaintDevice *regionsOf {nullptr};
    int regionsSequence {-1};
    int generation {0};
    bool computing {false};
    bool pending {false};

    QPointer<DropPanel> panel;
    /// The gap Auto chose for the last fill, shown on the panel and kept while it is made again; 0 before one
    int autoChosen {0};
    /// The gap Auto chose for the area shown, worked out with it in the background; 0 while none is
    int previewGap {0};
    /// The gap a drop takes over from the area shown under it
    int dropGap {0};
    /// The last fill was by color (ByColor): the panel has Spread and Everywhere, not the lines' settings
    ByColor lastWay;
    /// The picture before it, which it is made again from as the panel changes it, its areas, and the area to cover
    KisPaintDeviceSP lastReference;
    QSharedPointer<KisColorAreas> lastAreas;
    /// The areas of the same picture before its last change, while lastAreas isn't read yet
    QSharedPointer<KisColorAreas> lastEarlier;
    int lastReach {1};
    Covered readyCovered;
    /// The spread the last fill by color found for itself
    int autoSpread {8};
    int fillTicket {0};
    bool fillComputing {false};
    bool fillPending {false};
    /// Every area of the color, not only the one dropped on (a recoloring drop's)
    bool everywhere {false};
    bool keepFilling {false};
    KoColor keepColor;

    // the last drop, made again as its panel changes it while it is still the newest step
    QPoint lastSeed {-1, -1};
    KoColor lastColor;
    KoPatternSP pattern;
    KoPatternSP lastPattern;
    /// Where the pattern's tile starts, how far it is turned (degrees) and scaled: moved by its handles
    QPointF patternOrigin;
    qreal patternAngle {0};
    qreal patternScale {1};
    QPointer<KisStudioCanvasHandles> patternHandles;

    QTransform patternTransform() const
    {
        return QTransform().translate(patternOrigin.x(), patternOrigin.y()).rotate(patternAngle).scale(patternScale, patternScale);
    }

    /// The tile's corner, and the end of its top edge, which turns and scales it
    QVector<KisStudioCanvasHandles::Handle> patternHandlePoints() const
    {
        const QTransform t = patternTransform();
        const qreal width = lastPattern ? lastPattern->width() : 1;
        return {{patternOrigin, QColor()}, {t.map(QPointF(width, 0)), QColor(Qt::white)}};
    }

    void showPatternHandles()
    {
        if (!lastPattern || !view) return;
        KisStudioCanvasHandles *handles = KisStudioCanvasHandles::start(view->canvasBase());
        if (!handles) return;
        patternHandles = handles;
        handles->moved = [this](int index, const QPointF &at, Qt::KeyboardModifiers modifiers) {
            if (index == 0) {
                patternOrigin = at;
            } else {
                const QPointF arm = at - patternOrigin;
                qreal angle = qRadiansToDegrees(std::atan2(arm.y(), arm.x()));
                // Shift: in steps of 15°
                if (modifiers & Qt::ShiftModifier) angle = qRound(angle / 15) * 15.0;
                patternAngle = angle;
                patternScale = qBound(0.05, std::hypot(arm.x(), arm.y()) / qMax(1, lastPattern->width()), 20.0);
            }
            if (patternHandles) patternHandles->setHandles(patternHandlePoints());
            redo.settingChanged();
        };
        handles->drawUnder = [this](QPainter &painter, const QTransform &toWidget) {
            if (!lastPattern) return;
            // one tile, as it lies now
            const QPolygonF tile = toWidget.map(patternTransform().map(QPolygonF(QRectF(0, 0, lastPattern->width(), lastPattern->height()))));
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(0, 0, 0, 110), 3));
            painter.drawPolygon(tile);
            painter.setPen(QPen(QColor(255, 255, 255, 220), 1.25));
            painter.drawPolygon(tile);
        };
        handles->alive = [this]() { return redo.isLive(); };
        handles->setHandles(patternHandlePoints());
    }
    KisRedoLast redo;
    /// Making the last fill again: its layer is the one active at the drop, not what is active now
    bool refilling {false};
    /// The layer active when the last fill was made
    KisNodeWSP lastActive;
    QPoint pressAt;
    bool pressed {false};
    /// Space held on the canvas: its presses pan, as without the chip
    bool spaceHeld {false};

    KisCanvas2 *canvas() const { return view ? view->canvasBase() : nullptr; }
    QWidget *canvasWidget() const { return canvas() ? canvas()->canvasWidget() : nullptr; }

    QPoint imagePoint(const QPoint &canvasPos) const
    {
        return canvas()->coordinatesConverter()->widgetToImage(QPointF(canvasPos)).toPoint();
    }

    /// How far the pointer covers in the image: two screen pixels, so a drop takes the area it is mostly on
    int reach() const
    {
        const qreal zoom = canvas() ? canvas()->coordinatesConverter()->effectiveZoom() : 1.0;
        return qBound(1, qCeil(2.0 / qMax<qreal>(zoom, 1e-3)), 64);
    }

    /// How near the selection's outline, in image pixels, a drop still fills the selection: a few screen pixels
    int outlineReach() const
    {
        const qreal zoom = canvas() ? canvas()->coordinatesConverter()->effectiveZoom() : 1.0;
        return qBound(1, qCeil(6.0 / qMax<qreal>(zoom, 1e-3)), 256);
    }

    /// The areas of \p source as already read, if it hasn't changed since
    QSharedPointer<KisColorAreas> knownAreas(KisPaintDeviceSP source) const
    {
        return areas && areasOf == source.data() && areasSequence == source->sequenceNumber() ? areas : QSharedPointer<KisColorAreas>();
    }

    /// The areas last read of \p source, changed since or not: a new reading works out again only what changed
    QSharedPointer<KisColorAreas> earlierAreas(KisPaintDeviceSP source) const
    {
        return areas && areasOf == source.data() ? areas : QSharedPointer<KisColorAreas>();
    }

    void showPreview()
    {
        if (canvas()) canvas()->updateCanvasDecorations();
    }

    void clearPreview()
    {
        generation++;
        pending = false;
        region = nullptr;
        previewWay = ByColor();
        previewReference = nullptr;
        previewCovered = Covered();
        previewGap = 0;
        seed = QPoint(-1, -1);
        if (preview) preview->overlay = QImage();
        if (canvas()) canvas()->updateCanvasDecorations();
    }

    /// Works out in the background what a fill from the seed covers, and shows it.
    void compute()
    {
        KisImageSP image = view ? view->image() : nullptr;
        if (!image) return;
        if (computing) {
            pending = true;
            return;
        }
        computing = true;
        pending = false;
        const int ticket = ++generation;
        const QRect bounds = image->bounds();
        KisSelectionSP selection = view->viewManager() ? view->viewManager()->selection() : nullptr;
        const QPoint inside = onSelection(selection, seed, outlineReach());
        const bool inSelection = inside != QPoint(-1, -1);
        const QPoint at = inSelection ? inside : seed;
        const int t = threshold;
        const Options o = options;
        const bool all = everywhere;
        // as the fill will be made: in a selection all of it, else a painting or a flat by the layer's own colors,
        // line art by the picture
        KisNodeSP active = view->viewManager() ? view->viewManager()->activeNode() : nullptr;
        if (!inSelection && !pattern) active = seenLayer(canvas(), image, active, at);
        const KisPixelSelectionSP whole = inSelection ? new KisPixelSelection(*selection->projection()) : nullptr;
        const ByColor way = inSelection ? ByColor() : byColorAt(image, active, at);
        // a snapshot, as the image may change while this runs
        KisPaintDeviceSP source = way && way.inPlace ? way.node->paintDevice() : image->projection();
        KisPaintDeviceSP reference = new KisPaintDevice(*source);
        const QSharedPointer<KisColorAreas> known = way ? knownAreas(source) : QSharedPointer<KisColorAreas>();
        const QSharedPointer<KisColorAreas> earlier = way && !known ? earlierAreas(source) : QSharedPointer<KisColorAreas>();
        const KisPaintDevice *sourceOf = source.data();
        const int sequence = source->sequenceNumber();
        const int pointer = reach();
        const KoColor fill = color;
        // a drop on a line itself floods the picture as it is (linesOnly)
        const bool onLine = !way && KisLineArtFill::inkOf(source->pixel(at).convertedTo(KoColorSpaceRegistry::instance()->rgb8()).toQColor().rgba()) >= KisLineArtFill::lineInk;
        const KisPaintDeviceSP cachedLines = !way && !onLine && linesOf == sourceOf && linesSequence == sequence ? linesCache : KisPaintDeviceSP();
        const QSharedPointer<const KisLineArtRegions> cachedRegions =
            !way && !onLine && regionsOf == sourceOf && regionsSequence == sequence ? regionsCache : QSharedPointer<const KisLineArtRegions>();
        struct Result {
            KisPixelSelectionSP region;
            KisPaintDeviceSP lines;
            QSharedPointer<const KisLineArtRegions> regions;
            Covered covered;
            QSharedPointer<KisColorAreas> areas;
            QImage overlay;
            QRect rect;
            int gap {0};
        };
        auto *watcher = new QFutureWatcher<Result>(q);
        QObject::connect(watcher, &QFutureWatcher<Result>::finished, q, [=]() {
            const Result result = watcher->result();
            watcher->deleteLater();
            computing = false;
            if (result.areas) {
                areas = result.areas;
                areasOf = sourceOf;
                areasSequence = sequence;
            }
            if (result.lines) {
                linesCache = result.lines;
                linesOf = sourceOf;
                linesSequence = sequence;
            }
            if (result.regions) {
                regionsCache = result.regions;
                regionsOf = sourceOf;
                regionsSequence = sequence;
            }
            if (ticket == generation && preview) {
                region = result.region;
                previewWay = way;
                previewReference = reference;
                previewCovered = result.covered;
                previewSeed = at;
                previewReach = pointer;
                previewEverywhere = all;
                previewGap = result.gap;
                preview->overlay = result.overlay;
                preview->rect = result.rect;
                showPreview();
            }
            if (pending) compute();
        });
        const bool inPlace = way.inPlace;
        const bool byColor = bool(way);
        watcher->setFuture(QtConcurrent::run([=]() {
            Result result;
            // out of memory on a huge image: no preview, rather than an exception thrown into the window's thread
            try {
                if (whole) {
                    result.region = whole;
                    result.rect = whole->selectedExactRect();
                    result.overlay = tintedOverlay(whole, result.rect, fill.toQColor());
                } else if (byColor) {
                    // the picture as it will look
                    result.areas = known ? known : QSharedPointer<KisColorAreas>::create(reference, bounds, earlier.data());
                    result.covered = coveredAt(*result.areas, at, pointer, 0, all);
                    result.region = result.covered.region;
                    result.overlay = previewOf(reference, result.covered, fill, inPlace, at, &result.rect);
                } else {
                    // Auto's search for a gap that keeps the fill inside floods several times: here, never on the window's thread
                    const KisPaintDeviceSP lines = cachedLines ? cachedLines : linesOnly(reference, at);
                    if (!cachedLines && lines != reference) result.lines = lines;
                    // Auto: the area the lines enclose, found once for the picture; hovering is then a lookup
                    QSharedPointer<const KisLineArtRegions> regions = o.closeGap <= 0 ? cachedRegions : nullptr;
                    if (!regions && o.closeGap <= 0 && lines != reference) result.regions = regions = KisLineArtRegions::of(lines, bounds);
                    if (regions && !regions->isInk(at)) {
                        result.region = regions->selectionAt(at, true);
                    } else {
                        result.gap = gapFor(o, lines, at, bounds, 0.5, t, &result.region);
                        if (!result.region) result.region = regionAt(lines, at, t, result.gap, o, bounds);
                    }
                    result.rect = result.region->selectedExactRect();
                    result.overlay = tintedOverlay(result.region, result.rect, fill.toQColor());
                }
            } catch (const std::exception &) {
                result = Result();
            }
            return result;
        }));
    }

    /// Recoloring by the layer's own colors there are no lines: the gap and filling under them go, Everywhere comes
    void fitPanel()
    {
        if (!panel) return;
        const bool recolor = bool(lastWay);
        if (panel->gap->isVisibleTo(panel) == !recolor && panel->everywhere->isVisibleTo(panel) == recolor
            && panel->spread->isVisibleTo(panel) == recolor) return;
        panel->gap->setVisible(!recolor);
        // line art stops at its lines; how alike colors must be matters only by color
        panel->spread->setVisible(recolor);
        panel->everywhere->setVisible(recolor);
        // the layout sees the rows go only once it is run again
        panel->layout()->activate();
        panel->resize(panel->sizeHint());
    }

    /// A fill by color from \p point: the area shown under the drop if it was worked out for this same fill, else
    /// worked out in the background; either way never on the window's thread
    void startByColor(const ByColor &way, const QPoint &point, const KoColor &fill)
    {
        KisImageSP image = view ? view->image() : nullptr;
        if (!image) return;
        lastWay = way;
        lastColor = fill;
        if (previewCovered && previewReference && previewWay == way && previewEverywhere == everywhere
            && (point == previewSeed || region->pixel(point).opacityU8() > 0)) {
            lastSeed = previewSeed;
            lastReach = previewReach;
            lastReference = previewReference;
            lastAreas = areas;
            showSpread(previewCovered.spread);
            commitByColor(previewCovered);
            return;
        }
        KisPaintDeviceSP source = way.inPlace ? way.node->paintDevice() : image->projection();
        lastSeed = point;
        lastReach = reach();
        lastReference = new KisPaintDevice(*source);
        lastAreas = knownAreas(source);
        lastEarlier = lastAreas ? QSharedPointer<KisColorAreas>() : earlierAreas(source);
        coverInBackground(false);
    }

    /// The spread a fill by color found for itself: shown, what a right click on it goes back to, and what it is made
    /// again with until it is dragged
    void showSpread(int spread)
    {
        threshold = spread;
        autoSpread = spread;
        if (!panel) return;
        const QSignalBlocker blocker(panel->spread);
        panel->spread->setValue(spread);
        panel->spread->setDefaultValue(spread);
    }

    /**
     * What the last fill by color covers with the settings now, worked out from the picture before it; then the fill is
     * made (\p again: made again in place of the last, while that is still the newest step). One at a time: each one
     * done is shown, and the newest change waiting is worked out next, so a drag shows every step it can keep up with.
     */
    void coverInBackground(bool again)
    {
        KisImageSP image = view ? view->image() : nullptr;
        if (!image || !lastReference) return;
        if (fillComputing) {
            fillPending = true;
            return;
        }
        fillComputing = true;
        fillPending = false;
        const KisPaintDeviceSP reference = lastReference;
        const QSharedPointer<KisColorAreas> known = lastAreas;
        const QSharedPointer<KisColorAreas> earlier = lastEarlier;
        const QPoint at = lastSeed;
        const int pointer = lastReach;
        // a new drop finds its own spread; made again, the one dragged to
        const int t = again ? threshold : 0;
        const bool all = everywhere;
        const QRect bounds = image->bounds();
        struct Result {
            Covered covered;
            QSharedPointer<KisColorAreas> areas;
        };
        auto *watcher = new QFutureWatcher<Result>(q);
        QObject::connect(watcher, &QFutureWatcher<Result>::finished, q, [this, watcher, again]() {
            const Result result = watcher->result();
            watcher->deleteLater();
            fillComputing = false;
            if (result.areas) {
                lastAreas = result.areas;
                lastEarlier.reset();
            }
            if (result.covered) {
                if (again) {
                    readyCovered = result.covered;
                    redo.settingChanged();
                } else {
                    showSpread(result.covered.spread);
                    commitByColor(result.covered);
                }
            }
            if (fillPending) coverInBackground(true);
        });
        watcher->setFuture(QtConcurrent::run([reference, known, earlier, at, pointer, t, all, bounds]() {
            Result result;
            try {
                result.areas = known ? known : QSharedPointer<KisColorAreas>::create(reference, bounds, earlier.data());
                result.covered = coveredAt(*result.areas, at, pointer, t, all);
            } catch (const std::exception &) {
                result = Result();
            }
            return result;
        }));
    }

    /// The last fill by color made over what \p covered covers, as one step
    void commitByColor(const Covered &covered)
    {
        KisImageSP image = view ? view->image() : nullptr;
        if (!image || !lastWay || !covered) return;
        readyCovered = covered;
        redo.made(view->document() ? view->document()->undoStack() : nullptr, kundo2_i18n("Fill"), [this]() { commitByColor(readyCovered); });
        KisStrokeStrategyUndoCommandBased *strategy = new KisStrokeStrategyUndoCommandBased(kundo2_i18n("Fill"), false, image.data());
        KisStrokeId stroke = image->startStroke(strategy);
        KIS_SAFE_ASSERT_RECOVER_RETURN(stroke);
        KisNodeSP node = lastWay.node;
        const bool inPlace = lastWay.inPlace;
        const KisPaintDeviceSP reference = lastReference;
        const KoColor fill = lastColor;
        const QPoint at = lastSeed;
        image->addJob(stroke, new KisStrokeStrategyUndoCommandBased::Data(
                                  KUndo2CommandSP(new KisCommandUtils::LambdaCommand([node, inPlace, reference, covered, fill, at]() mutable -> KUndo2Command * {
                                      if (covered.region->selectedExactRect().isEmpty()) return nullptr;
                                      KisPaintDeviceSP device = node->paintDevice();
                                      const bool clear = reference->pixel(at).opacityU8() < 128;
                                      KisTransaction transaction(device);
                                      const QRect changed = fillByColor(device, reference, covered, fill, inPlace, clear, false);
                                      node->setDirty(changed);
                                      return transaction.endAndTake();
                                  })),
                                  false, KisStrokeJobData::SEQUENTIAL, KisStrokeJobData::EXCLUSIVE));
        image->endStroke(stroke);
    }

    /// Auto shows the size it chose for the last fill
    void showAutoGap()
    {
        if (!panel) return;
        if (qRound(panel->gap->value()) != 0) {
            panel->gap->setValueText(QString());
            return;
        }
        panel->gap->setValueText(autoChosen > 0 ? i18nc("color drop gap sized from the lines, and the size", "Auto %1 px", autoChosen)
                                                : i18nc("color drop gap: sized from the lines", "Auto"));
    }

    /// The last fill taken back, while it is still the newest step
    void takeBack()
    {
        redo.takeBack();
    }

    void hidePanel()
    {
        keepFilling = false;
        everywhere = false;
        redo.forget();
        if (patternHandles) patternHandles->end();
        qApp->removeEventFilter(q);
        if (panel) panel->deleteLater();
        panel = nullptr;
    }

    /// A color picked while the fill is still open recolors it
    bool paintsMask() const
    {
        const KisStudioMaskColors *mask = view && view->viewManager() ? KisStudioMaskColors::of(view->viewManager()->mainWindow()) : nullptr;
        return mask && (mask->isOn() || mask->isSwapping());
    }

    void colorPicked(const KoColor &color)
    {
        if (!panel || !panel->isVisible() || lastPattern || paintsMask() || color.toQColor() == lastColor.toQColor()) return;
        lastColor = color;
        this->color = color;
        if (lastWay) coverInBackground(true);
        else redo.settingChanged();
    }

    /// The panel's values changed: kept for the next drops, and the last drop is made again with them
    void changed()
    {
        if (!panel) return;
        everywhere = panel->everywhere->isChecked();
        // by color: the spread is this fill's own (each drop finds one); the new area is worked out in the background
        // first, the fill made again only once it is ready
        if (lastWay) {
            threshold = qRound(panel->spread->value());
            coverInBackground(true);
            return;
        }
        options.closeGap = qRound(panel->gap->value());
        options.threshold = qRound(panel->spread->value());
        showAutoGap();
        options.write();
        threshold = options.threshold;
        redo.settingChanged();
    }

    void showPanel(const QPoint &canvasPos)
    {
        QWidget *widget = canvasWidget();
        if (!widget) return;
        if (!panel) {
            panel = new DropPanel(widget);
            QObject::connect(panel->bucket, &QToolButton::toggled, q, [this](bool on) { keepFilling = on; });
            QObject::connect(panel->done, &QToolButton::clicked, q, [this]() { hidePanel(); });
            QObject::connect(panel->cancel, &QToolButton::clicked, q, [this]() {
                takeBack();
                hidePanel();
            });
            // Enter and Esc in the window while it shows, a press on the canvas, and keeping on filling
            qApp->installEventFilter(q);
            QObject::connect(panel->gap, &KisStudioValueRow::valueChanged, q, [this]() { changed(); });
            QObject::connect(panel->spread, &KisStudioValueRow::valueChanged, q, [this]() { changed(); });
            QObject::connect(panel->everywhere, &QToolButton::toggled, q, [this]() { changed(); });
            // beside the drop, clear of the pointer
            const QPoint at = canvasPos + QPoint(22, 22);
            panel->move(qBound(0, at.x(), widget->width() - panel->width()), qBound(0, at.y(), widget->height() - panel->height()));
        }
        {
            const QSignalBlocker everywhereBlocker(panel->everywhere);
            panel->gap->setValue(options.closeGap);
            panel->spread->setValue(threshold);
            // a right click goes back to the spread a fill by color found, or the line fills' default
            panel->spread->setDefaultValue(lastWay ? autoSpread : 8);
            panel->everywhere->setChecked(everywhere);
            panel->showEverywhere();
        }
        showAutoGap();
        fitPanel();
        panel->bucket->color = color.toQColor();
        keepColor = color;
        panel->show();
        panel->raise();
        panel->bucket->update();
    }
};

KisColorDrop::KisColorDrop(KisView *view)
    : QObject(view)
    , d(new Private)
{
    d->q = this;
    d->view = view;
    d->preview = new Preview(view);
    view->canvasBase()->addDecoration(KisCanvasDecorationSP(d->preview.data()));
    // picking another tool ends keeping on filling
    if (KoToolManager *tools = view && view->viewManager() ? view->viewManager()->toolManager() : nullptr) {
        connect(tools, &KoToolManager::changedTool, this, [this]() {
            if (d->keepFilling) d->hidePanel();
        });
    }
    if (KisCanvasResourceProvider *resources = view && view->viewManager() ? view->viewManager()->canvasResourceProvider() : nullptr) {
        connect(resources, &KisCanvasResourceProvider::sigFGColorChanged, this, [this](const KoColor &color) { d->colorPicked(color); });
    }
}

KisColorDrop::~KisColorDrop() = default;

KisColorDrop::FillTarget KisColorDrop::fillTarget(KisImageSP image, KisNodeSP active, const QPoint &point, KisSelectionSP selection)
{
    const bool inSelection = selection && selection->projection()->pixel(point).opacityU8() > 0;
    if (inSelection && active && qobject_cast<KisPaintLayer *>(active.data())) return Target{active, nullptr, nullptr, nullptr};
    return targetFor(image, active, point);
}

void KisColorDrop::addFillLayer(KisImageSP image, KisStrokeId stroke, const FillTarget &target)
{
    addLayerJob(image, stroke, target);
}

int KisColorDrop::autoGap(KisPaintDeviceSP reference, const QPoint &point, const QRect &bounds)
{
    Options automatic;
    automatic.closeGap = 0;
    return gapFor(automatic, reference, point, bounds);
}

namespace
{
bool holdsFills(KisNodeSP node)
{
    return qobject_cast<KisPaintLayer *>(node.data())
        && (node->nodeProperties().boolProperty(KisColorDrop::colorsMark) || node->name() == colorsLayerName());
}

/// A layer of the picture the lines are read from: its pixels, or the layers in it when some of those are fills
struct LinesPart {
    KisPaintDeviceSP pixels;
    QVector<LinesPart> inside;
    QString compositeOp;
    quint8 opacity {255};
    QBitArray channels;
};

/// What the areas of an image's line art are read from, and a key that changes only when that does
struct LinesPicture {
    KisImageWSP image;
    QRect bounds;
    QByteArray key;
    /// the whole picture, or its layers without the fills
    KisPaintDeviceSP whole;
    QVector<LinesPart> parts;
    const KoColorSpace *colorSpace {nullptr};
    KoColor paper;
};

/// Adds the visible layers of \p parent, less the layers of fills, to \p parts, as copies when \p snapshot is set
void gatherLines(KisNodeSP parent, bool snapshot, QVector<LinesPart> *parts, QByteArray *key)
{
    for (KisNodeSP node = parent->firstChild(); node; node = node->nextSibling()) {
        KisLayer *layer = qobject_cast<KisLayer *>(node.data());
        // an adjustment layer's picture is what lies below it, fills and all
        if (!layer || !node->visible() || holdsFills(node) || qobject_cast<KisAdjustmentLayer *>(node.data())) continue;
        const KisPaintDeviceSP own = node->projection();
        KisGroupLayer *group = qobject_cast<KisGroupLayer *>(node.data());
        const bool among = group && KisLayerUtils::recursiveFindNode(node, [](KisNodeSP n) { return holdsFills(n); });
        key->append(QByteArray::number(quintptr(node.data()), 16) + ' ' + QByteArray::number(node->opacity()) + ' '
                    + node->compositeOpId().toLatin1() + ' ' + QByteArray::number(int(layer->alphaChannelDisabled())) + ' '
                    + QByteArray::number(node->x()) + ' ' + QByteArray::number(node->y()) + ' '
                    + QByteArray::number(own && !among ? own->sequenceNumber() : -1) + ';');
        if (among && group->passThroughMode()) {
            gatherLines(node, snapshot, parts, key);
            continue;
        }
        LinesPart part;
        part.compositeOp = node->compositeOpId();
        part.opacity = node->opacity();
        if (layer->alphaChannelDisabled()) part.channels = layer->channelFlags();
        if (among) gatherLines(node, snapshot, &part.inside, key);
        else if (own) part.pixels = snapshot ? KisPaintDeviceSP(new KisPaintDevice(*own)) : own;
        parts->append(part);
    }
}

void composeLines(const QVector<LinesPart> &parts, KisPaintDeviceSP picture)
{
    for (const LinesPart &part : parts) {
        KisPaintDeviceSP source = part.pixels;
        if (!source) {
            source = new KisPaintDevice(picture->colorSpace());
            composeLines(part.inside, source);
        }
        const QRect rect = source->extent();
        if (rect.isEmpty()) continue;
        KisPainter painter(picture);
        painter.setCompositeOpId(part.compositeOp);
        painter.setOpacityU8(part.opacity);
        if (!part.channels.isEmpty()) painter.setChannelFlags(part.channels);
        painter.bitBlt(rect.topLeft(), source, rect);
    }
}

LinesPicture linesPictureOf(KisImageSP image, bool snapshot)
{
    LinesPicture lines;
    lines.image = image;
    lines.bounds = image->bounds();
    lines.colorSpace = image->colorSpace();
    lines.paper = image->projection()->defaultPixel();
    if (KisLayerUtils::recursiveFindNode(image->root(), [](KisNodeSP node) { return holdsFills(node) && node->visible(); })) {
        gatherLines(image->root(), snapshot, &lines.parts, &lines.key);
    } else {
        const KisPaintDeviceSP projection = image->projection();
        lines.key = "whole " + QByteArray::number(projection->sequenceNumber());
        lines.whole = snapshot ? KisPaintDeviceSP(new KisPaintDevice(*projection)) : projection;
    }
    return lines;
}

/// The areas last found (none where the picture has none), and what they were read from
struct LastRegions {
    QMutex mutex;
    QWaitCondition found;
    KisImageWSP image;
    QByteArray key;
    QRect bounds;
    QSharedPointer<const KisLineArtRegions> regions;
    /// what is being worked out now
    QVector<QByteArray> underWay;

    /// With the mutex held. Another image may lie where a closed one did
    bool holds(const LinesPicture &lines) const
    {
        return image.isValid() && lines.image.isValid() && image.data() == lines.image.data() && key == lines.key && bounds == lines.bounds;
    }

    bool knows(const LinesPicture &lines)
    {
        QMutexLocker locker(&mutex);
        return holds(lines);
    }

    void keep(const LinesPicture &lines, const QSharedPointer<const KisLineArtRegions> &areas)
    {
        QMutexLocker locker(&mutex);
        image = lines.image;
        key = lines.key;
        bounds = lines.bounds;
        regions = areas;
    }
};

LastRegions &lastRegions()
{
    static LastRegions last;
    return last;
}

QSharedPointer<const KisLineArtRegions> regionsOf(const LinesPicture &lines)
{
    LastRegions &last = lastRegions();
    {
        // the same areas already being worked out come sooner than from the start again
        QMutexLocker locker(&last.mutex);
        while (!last.holds(lines) && last.underWay.contains(lines.key)) last.found.wait(&last.mutex);
        if (last.holds(lines)) return last.regions;
        last.underWay << lines.key;
    }
    struct Done {
        LastRegions &last;
        const QByteArray key;
        ~Done()
        {
            QMutexLocker locker(&last.mutex);
            last.underWay.removeOne(key);
            last.found.wakeAll();
        }
    } done {last, lines.key};
    KisPaintDeviceSP picture = lines.whole;
    if (!picture) {
        picture = new KisPaintDevice(lines.colorSpace);
        picture->setDefaultPixel(lines.paper);
        composeLines(lines.parts, picture);
    }
    const QSharedPointer<const KisLineArtRegions> regions = KisLineArtRegions::of(picture, lines.bounds);
    last.keep(lines, regions);
    return regions;
}

/**
 * The areas of the image's line art. Fills already laid are no lines, however dark or narrow they are, so the layers
 * made by fills are left out of the picture that is read.
 */
QSharedPointer<const KisLineArtRegions> regionsIn(KisImageSP image)
{
    return regionsOf(linesPictureOf(image, false));
}

KisPixelSelectionSP followRegions(const QSharedPointer<const KisLineArtRegions> &regions, KisPixelSelectionSP drawn);
}

QSharedPointer<const KisLineArtRegions> KisColorDrop::lineArtRegions(KisImageSP image)
{
    try {
        return image ? regionsIn(image) : QSharedPointer<const KisLineArtRegions>();
    } catch (const std::bad_alloc &) {
        return {};
    }
}

bool KisColorDrop::prepareRegions(KisImageSP image, KisPaintDeviceSP layer)
{
    if (!image || qint64(image->width()) * image->height() > KisLineArtRegions::largest) return true;
    static std::atomic<bool> busy {false};
    if (busy) return false;
    LinesPicture lines;
    if (layer) {
        lines.image = image;
        lines.bounds = image->bounds();
        lines.key = "layer " + QByteArray::number(quintptr(layer.data()), 16) + ' ' + QByteArray::number(layer->sequenceNumber());
        lines.whole = new KisPaintDevice(*layer);
    } else {
        if (lastRegions().knows(linesPictureOf(image, false))) return true;
        lines = linesPictureOf(image, true);
    }
    if (lastRegions().knows(lines)) return true;
    busy = true;
    QtConcurrent::run([lines]() {
        // out of memory: a picture without areas, not tried again until it changes
        try {
            regionsOf(lines);
        } catch (const std::exception &) {
            lastRegions().keep(lines, {});
        }
        busy = false;
    });
    return true;
}

KisSelectionSP KisColorDrop::insideLines(KisImageSP image, KisNodeSP node, const QPoint &point, KisSelectionSP selection, bool erasing)
{
    if (!image || !image->bounds().contains(point)) return nullptr;
    try {
        // only ink counts as a wall, so the regions stay the same while colors are painted and are found again at once
        const QSharedPointer<const KisLineArtRegions> regions = regionsIn(image);
        if (!regions || regions->regionAt(point) < 0) return nullptr;
        KisPaintDeviceSP target = qobject_cast<KisPaintLayer *>(node.data()) ? node->paintDevice() : nullptr;
        // erasing begun on the layer's own paint is about that paint, not about what is under it
        if (erasing && target) {
            const QImage under = target->convertToQImage(nullptr, point.x(), point.y(), 1, 1);
            if (!under.isNull() && KisLineArtFill::inkOf(under.pixel(0, 0)) >= KisLineArtFill::lineInk) target = nullptr;
        }
        KisPixelSelectionSP area = regions->selectionAt(point, true, target);
        if (!area) return nullptr;
        if (selection) area->applySelection(selection->projection(), SELECTION_INTERSECT);
        KisSelectionSP inside = new KisSelection(new KisDefaultBounds(image), toQShared(new KisImageResolutionProxy(image)));
        inside->pixelSelection()->applySelection(area, SELECTION_REPLACE);
        inside->updateProjection();
        return inside;
    } catch (const std::bad_alloc &) {
        return nullptr;
    }
}

KisPixelSelectionSP KisColorDrop::followLines(KisPaintDeviceSP picture, const QRect &bounds, KisPixelSelectionSP drawn)
{
    if (!picture || !drawn) return nullptr;
    return followRegions(KisLineArtRegions::of(picture, bounds), drawn);
}

KisPixelSelectionSP KisColorDrop::followLines(KisImageSP image, KisPixelSelectionSP drawn)
{
    if (!image || !drawn) return nullptr;
    try {
        return followRegions(regionsIn(image), drawn);
    } catch (const std::bad_alloc &) {
        return nullptr;
    }
}

namespace
{
KisPixelSelectionSP followRegions(const QSharedPointer<const KisLineArtRegions> &regions, KisPixelSelectionSP drawn)
{
    try {
        if (!regions || regions->count() < 1) return nullptr;
        const QRect area = drawn->selectedExactRect() & regions->bounds();
        if (area.isEmpty()) return nullptr;
        const std::vector<qint32> &labels = regions->labels();
        const QRect all = regions->bounds();
        const int width = all.width();
        const size_t count = size_t(regions->count());
        std::vector<qint64> size(count, 0), covered(count, 0);
        for (const qint32 label : labels) {
            if (label >= 0) size[size_t(label)]++;
        }
        std::vector<QPoint> seen(count);
        KisSequentialConstIterator it(drawn, area);
        while (it.nextPixel()) {
            if (*it.rawDataConst() < MAX_SELECTED / 2) continue;
            const qint32 label = labels[size_t(it.y() - all.y()) * width + (it.x() - all.x())];
            if (label < 0) continue;
            if (!covered[size_t(label)]) seen[size_t(label)] = QPoint(it.x(), it.y());
            covered[size_t(label)]++;
        }
        std::vector<bool> taken(count, false);
        QRect takenArea;
        size_t most = 0;
        for (size_t r = 0; r < count; r++) {
            if (covered[r] > covered[most]) most = r;
            if (covered[r] * 2 < size[r] || !covered[r]) continue;
            taken[r] = true;
            takenArea |= QRect(seen[r], QSize(1, 1));
        }
        if (takenArea.isEmpty()) {
            // a loop within one area keeps to it, as a stroke does
            if (!covered[most]) return nullptr;
            KisPixelSelectionSP inside = regions->selectionAt(seen[most], true);
            inside->applySelection(drawn, SELECTION_INTERSECT);
            inside->invalidateOutlineCache();
            return inside;
        }
        KisPixelSelectionSP result = new KisPixelSelection();
        KisSequentialIterator out(result, all);
        while (out.nextPixel()) {
            const qint32 label = labels[size_t(out.y() - all.y()) * width + (out.x() - all.x())];
            if (label < 0 || !taken[size_t(label)]) continue;
            *out.rawData() = MAX_SELECTED;
        }
        result->invalidateOutlineCache();
        return result;
    } catch (const std::bad_alloc &) {
        return nullptr;
    }
}
}

bool KisColorDrop::linesAt(KisImageSP image, const QPoint &point, KisNodeSP active)
{
    if (!image || !image->bounds().contains(point)) return false;
    if (active) {
        for (const KisNodeSP &node : {active, active->prevSibling(), active->nextSibling()}) {
            if (isColorsLayer(node)) return true;
        }
        if (lookAt(active->paintDevice(), point).lines()) return true;
    }
    return lookAt(image->projection(), point).lines();
}

const QString KisColorDrop::colorsMark = QStringLiteral("skissacolors");

bool KisColorDrop::isColorsLayer(KisNodeSP node)
{
    return ::isColorsLayer(node, false) || ::isColorsLayer(node, true);
}

bool KisColorDrop::isPaintingAt(KisNodeSP layer, const QPoint &point)
{
    return layer && qobject_cast<KisPaintLayer *>(layer.data()) && lookAt(layer->paintDevice(), point).painting();
}

bool KisColorDrop::carriesColor(const QMimeData *data)
{
    return data && (data->hasColor() || data->hasFormat(QStringLiteral("krita/x-colorsetentry")));
}

bool KisColorDrop::colorOf(const QMimeData *data, KoColor *color)
{
    if (!data) return false;
    if (data->hasColor()) {
        *color = KoColor(data->colorData().value<QColor>(), KoColorSpaceRegistry::instance()->rgb8());
        return true;
    }
    if (data->hasFormat(QStringLiteral("krita/x-colorsetentry"))) {
        QByteArray bytes = data->data(QStringLiteral("krita/x-colorsetentry"));
        *color = KisSwatch::fromByteArray(bytes).color();
        return true;
    }
    return false;
}

void KisColorDrop::hover(const KoColor &color, const QPoint &canvasPos)
{
    KisImageSP image = d->view ? d->view->image() : nullptr;
    if (!image || !d->canvas()) return;
    if (d->seed == QPoint(-1, -1)) {
        d->options = Options::read();
        d->threshold = d->options.threshold;
    }
    d->color = color;
    d->pointer = canvasPos;

    const QPoint point = d->imagePoint(canvasPos);
    if (!image->bounds().contains(point)) {
        d->clearPreview();
        return;
    }
    // still over the area shown: nothing new to work out
    if (d->region && d->region->pixel(point).opacityU8() > 0) {
        d->showPreview();
        return;
    }
    d->seed = point;
    d->compute();
}

void KisColorDrop::leave()
{
    d->clearPreview();
}

bool KisColorDrop::drop(const KoColor &color, const QPoint &canvasPos)
{
    if (!d->canvas()) return false;
    const QPoint point = d->imagePoint(canvasPos);
    // the gap Auto found for the area shown under it, if it was worked out there
    d->dropGap = d->region && d->region->pixel(point).opacityU8() > 0 ? d->previewGap : 0;
    d->options = Options::read();
    d->threshold = d->options.threshold;
    const bool filled = fillAt(color, point);
    d->clearPreview();
    if (!filled) return false;
    d->color = color;
    d->showPanel(canvasPos);
    if (d->lastPattern && !d->lastWay) d->showPatternHandles();
    return true;
}

KisPixelSelectionSP KisColorDrop::areaShown(const QPoint &canvasPos) const
{
    const QPoint point = d->imagePoint(canvasPos);
    return d->region && d->region->pixel(point).opacityU8() > 0 ? d->region : nullptr;
}

QPoint KisColorDrop::imagePointOf(const QPoint &canvasPos) const
{
    return d->imagePoint(canvasPos);
}

void KisColorDrop::setPattern(KoPatternSP pattern)
{
    d->pattern = pattern;
}

void KisColorDrop::refillLast()
{
    KisImageSP image = d->view ? d->view->image() : nullptr;
    if (!image || d->lastSeed == QPoint(-1, -1)) return;
    // the fill was just taken back, as a stroke of its own: done before the fill reads which layers there are
    image->waitForDone();
    d->refilling = true;
    fillAt(d->lastColor, d->lastSeed);
    d->refilling = false;
}

bool KisColorDrop::fillAt(const KoColor &color, const QPoint &dropped)
{
    // on the selection's outline: in the selection
    const QPoint inside = d->view && d->view->viewManager() ? onSelection(d->view->viewManager()->selection(), dropped, d->outlineReach()) : QPoint(-1, -1);
    const QPoint point = inside != QPoint(-1, -1) ? inside : dropped;
    KisImageSP image = d->view ? d->view->image() : nullptr;
    KisViewManager *viewManager = d->view ? d->view->viewManager() : nullptr;
    if (!image || !viewManager) return false;
    const int threshold = d->threshold;
    if (!image->bounds().contains(point)) return false;

    KisSelectionSP selection = viewManager->selection();
    const bool inSelection = selection && selection->projection()->pixel(point).opacityU8() > 0;
    const KoPatternSP pattern = d->refilling ? d->lastPattern : d->pattern;

    KisNodeSP active = viewManager->activeNode();
    // a fill made again: the layer it made was just taken back with it, and may still be the active one
    if (d->refilling || (active && !active->parent())) active = d->lastActive;
    else if (!inSelection && !pattern) {
        // the layer seen there becomes the one in use, so the panel shows where the paint went
        const KisNodeSP seen = seenLayer(d->canvas(), image, active, point);
        if (seen != active) viewManager->nodeManager()->slotNonUiActivatedNode(seen);
        active = seen;
    }
    if (active && !active->isEditable()) {
        d->view->showFloatingMessage(i18nc("@info:status", "Locked"), KisIconUtils::loadIcon(QStringLiteral("object-locked")));
        return false;
    }
    d->lastActive = active;
    d->lastPattern = pattern;
    if (pattern && !d->refilling) {
        // a tile's corner near the drop, as the untouched pattern lies: it starts where it would anyway
        d->patternOrigin = QPointF(std::floor(qreal(point.x()) / pattern->width()) * pattern->width(),
                                   std::floor(qreal(point.y()) / pattern->height()) * pattern->height());
        d->patternAngle = 0;
        d->patternScale = 1;
    }
    // a painting, a flat, or a clear layer over a painting: filled by color, its soft edges taking the new color by their share
    const ByColor way = inSelection || pattern ? ByColor() : byColorAt(image, active, point);
    d->lastWay = way;
    if (d->panel) d->fitPanel();
    if (way) {
        d->startByColor(way, point, color);
        return true;
    }

    d->lastSeed = point;
    d->lastColor = color;
    // made again while its panel changes it and it is still the newest step
    d->redo.made(d->view->document() ? d->view->document()->undoStack() : nullptr, kundo2_i18n("Fill"), [this]() { refillLast(); });
    KisStrokeStrategyUndoCommandBased *strategy =
        new KisStrokeStrategyUndoCommandBased(kundo2_i18n("Fill"), false, image.data());
    strategy->setSupportsWrapAroundMode(true);
    KisStrokeId stroke = image->startStroke(strategy);
    KIS_SAFE_ASSERT_RECOVER_RETURN_VALUE(stroke, false);

    const Target target = fillTarget(image, active, point, selection);
    KisNodeSP node = target.filled();
    addLayerJob(image, stroke, target);

    KisResourcesSnapshotSP resources =
        new KisResourcesSnapshot(image, node, viewManager->canvasResourceProvider()->resourceManager());
    resources->setFGColorOverride(color.convertedTo(image->colorSpace()));
    // a new layer is empty: with Preserve Alpha the fill would show nowhere
    if (target.newLayer) resources->setGlobalAlphaLock(false);
    if (pattern) {
        resources->setPatternOverride(pattern);
        resources->setFillTransform(d->patternTransform());
    }

    // the picture's lines only, made in the stroke (not on the window's thread) from the picture as it is then
    KisPaintDeviceSP lines = new KisPaintDevice(KoColorSpaceRegistry::instance()->rgb8());
    {
        KisPaintDeviceSP picture = image->projection();
        image->addJob(stroke, new KisStrokeStrategyUndoCommandBased::Data(
                                  KUndo2CommandSP(new KisCommandUtils::LambdaCommand([lines, picture, point]() mutable -> KUndo2Command * {
                                      lines->makeCloneFromRough(linesOnly(picture, point), picture->defaultBounds()->bounds());
                                      return nullptr;
                                  })),
                                  false, KisStrokeJobData::SEQUENTIAL, KisStrokeJobData::EXCLUSIVE));
    }
    FillProcessingVisitor *visitor = new FillProcessingVisitor(lines, resources->activeSelection(), resources);
    visitor->setSeedPoint(point);
    visitor->setSelectionOnly(inSelection);
    visitor->setUsePattern(bool(pattern));
    visitor->setUseFastMode(false);
    visitor->setUseCustomBlendingOptions(true);
    visitor->setCustomOpacity(1.0);
    visitor->setCustomCompositeOp(COMPOSITE_OVER);
    visitor->setRegionFillingMode(KisFillPainter::RegionFillingMode_FloodFill);
    visitor->setFillThreshold(threshold);
    visitor->setOpacitySpread(100);
    // Auto: the area the lines enclose; a picture too large for that closes the gap found with the preview, or once
    // for a drop without one, and made again (Spread changed) the one it had
    int gap = d->options.closeGap;
    const bool byRegions = gap <= 0 && qint64(image->width()) * image->height() <= KisLineArtRegions::largest;
    if (byRegions) {
        gap = 0;
        d->autoChosen = 0;
    } else if (gap <= 0) {
        gap = d->refilling && d->autoChosen > 0 ? d->autoChosen
            : d->dropGap > 0                     ? d->dropGap
                                                 : gapFor(d->options, image->projection(), point, image->bounds());
        d->autoChosen = gap;
    }
    d->dropGap = 0;
    d->showAutoGap();
    visitor->setCloseGap(gap);
    visitor->setUseSelectionAsBoundary(true);
    visitor->setAntiAlias(true);
    visitor->setLineArt(true, d->options.speckSize);
    visitor->setLineArtRegions(byRegions);
    QSharedPointer<QRect> dirty(new QRect);
    visitor->setOutDirtyRect(dirty);
    image->addJob(stroke, new KisStrokeStrategyUndoCommandBased::Data(KUndo2CommandSP(new KisProcessingCommand(visitor, node)), false,
                                                                     KisStrokeJobData::SEQUENTIAL, KisStrokeJobData::EXCLUSIVE));
    image->addJob(stroke, new KisStrokeStrategyUndoCommandBased::Data(KUndo2CommandSP(new KisUpdateCommand(node, dirty, image.data())), false,
                                                                     KisStrokeJobData::SEQUENTIAL, KisStrokeJobData::EXCLUSIVE));
    image->endStroke(stroke);
    return true;
}

void KisColorDrop::startDrag(QWidget *source, const QColor &color)
{
    auto *data = new QMimeData;
    data->setColorData(color);
    // a swatch may be rebuilt while the drag runs (the color it set changes the panel): the drag isn't its child
    QDrag *drag = new QDrag(qApp);
    drag->setMimeData(data);
    const qreal ratio = source->devicePixelRatioF();
    QPixmap pixmap(QSize(30, 30) * ratio);
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    {
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        // a dark and a light ring, so it shows over any color
        painter.setPen(QPen(QColor(0, 0, 0, 110), 4));
        painter.setBrush(color);
        painter.drawEllipse(QRectF(3, 3, 24, 24));
        painter.setPen(QPen(QColor(255, 255, 255, 220), 1.5));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(QRectF(3, 3, 24, 24));
    }
    drag->setPixmap(pixmap);
    drag->setHotSpot(QPoint(15, 15));
    drag->exec(Qt::CopyAction);
    drag->deleteLater();
}

KisNodeList KisColorDrop::recolorTargets(KisNodeSP node)
{
    KisNodeList targets;
    if (!node || !node->isEditable(false)) return targets;
    // pixels of its own to recolor: a fill or filter layer's device, or a mask's, is only where it applies
    if (qobject_cast<KisPaintLayer *>(node.data())) {
        targets << node;
    } else if (qobject_cast<KisGroupLayer *>(node.data())) {
        // what shows of a group: its visible paint layers that can be edited, however deep
        for (KisNodeSP child = node->firstChild(); child; child = child->nextSibling()) {
            if (child->visible(false)) targets << recolorTargets(child);
        }
    }
    return targets;
}

bool KisColorDrop::canRecolor(KisNodeSP node)
{
    return !recolorTargets(node).isEmpty();
}

QImage KisColorDrop::recolorShape(KisNodeSP node, int longest, QRect *rect)
{
    const KisNodeList targets = recolorTargets(node);
    QRect bounds;
    for (KisNodeSP target : targets) bounds |= target->paintDevice()->exactBounds();
    *rect = bounds;
    if (bounds.isEmpty()) return QImage();
    const QSize size = bounds.size().scaled(QSize(longest, longest), Qt::KeepAspectRatio).boundedTo(bounds.size());
    QImage shape(size, QImage::Format_ARGB32_Premultiplied);
    shape.fill(Qt::transparent);
    QPainter painter(&shape);
    for (KisNodeSP target : targets) {
        KisPaintDeviceSP device = target->paintDevice();
        const QRect own = device->exactBounds();
        if (own.isEmpty()) continue;
        // where it falls in the shape, in the shape's pixels
        const qreal scale = qreal(size.width()) / bounds.width();
        const QRectF place((own.x() - bounds.x()) * scale, (own.y() - bounds.y()) * scale, own.width() * scale, own.height() * scale);
        const QSize pixels = place.toAlignedRect().size().expandedTo(QSize(1, 1));
        painter.drawImage(place, device->createThumbnailUncached(pixels.width(), pixels.height(), own, 2.0));
    }
    return shape;
}

void KisColorDrop::recolor(KisImageSP image, KisNodeSP node, const KoColor &color)
{
    const KisNodeList targets = recolorTargets(node);
    if (!image || targets.isEmpty()) return;
    KisStrokeStrategyUndoCommandBased *strategy =
        new KisStrokeStrategyUndoCommandBased(kundo2_i18n("Recolor Layer"), false, image.data());
    KisStrokeId stroke = image->startStroke(strategy);
    KIS_SAFE_ASSERT_RECOVER_RETURN(stroke);
    for (KisNodeSP target : targets) {
        image->addJob(stroke, new KisStrokeStrategyUndoCommandBased::Data(
                                  KUndo2CommandSP(new KisCommandUtils::LambdaCommand([target, color]() mutable -> KUndo2Command * {
                                      KisPaintDeviceSP device = target->paintDevice();
                                      const QRect rect = device->exactBounds();
                                      if (rect.isEmpty()) return nullptr;
                                      KisTransaction transaction(device);
                                      const KoColorSpace *colorSpace = device->colorSpace();
                                      const KoColor paint = color.convertedTo(colorSpace);
                                      const int pixelSize = colorSpace->pixelSize();
                                      // the new color in every pixel, each keeping its own transparency
                                      KisSequentialIterator it(device, rect);
                                      while (it.nextPixel()) {
                                          quint8 *pixel = it.rawData();
                                          const qreal opacity = colorSpace->opacityF(pixel);
                                          if (opacity <= 0) continue;
                                          memcpy(pixel, paint.data(), pixelSize);
                                          colorSpace->setOpacity(pixel, opacity, 1);
                                      }
                                      // through the device: its picture in the layer list is cached until then
                                      device->setDirty(rect);
                                      return transaction.endAndTake();
                                  })),
                                  false, KisStrokeJobData::CONCURRENT, KisStrokeJobData::EXCLUSIVE));
    }
    image->endStroke(stroke);
}

void KisColorDrop::autoFlats(KisViewManager *viewManager)
{
    KisImageSP image = viewManager ? viewManager->image() : nullptr;
    if (!image) return;
    KisNodeSP active = viewManager->activeNode();
    const bool fromLayer = active && qobject_cast<KisPaintLayer *>(active.data()) && !active->paintDevice()->exactBounds().isEmpty();
    // its working buffers take about twenty bytes a pixel
    if (qint64(image->bounds().width()) * image->bounds().height() > 60'000'000) {
        viewManager->showFloatingMessage(i18nc("@info:status", "Too large for flats"), KisIconUtils::loadIcon(QStringLiteral("krita_tool_color_fill")), 2000);
        return;
    }
    KisPaintDeviceSP lines = new KisPaintDevice(fromLayer ? *active->paintDevice() : *image->projection());
    const QRect bounds = image->bounds();
    const Options options = Options::read();
    const KoColorSpace *colorSpace = image->colorSpace();
    viewManager->showFloatingMessage(i18nc("@info:status", "Flats…"), KisIconUtils::loadIcon(QStringLiteral("krita_tool_color_fill")), 2000);

    KisImageWSP weakImage = image;
    QPointer<KisViewManager> manager = viewManager;
    KisNodeWSP weakActive = active;
    auto *watcher = new QFutureWatcher<KisPaintDeviceSP>(viewManager);
    QObject::connect(watcher, &QFutureWatcher<KisPaintDeviceSP>::finished, viewManager, [watcher, weakImage, manager, weakActive, fromLayer]() {
        KisPaintDeviceSP flats = watcher->result();
        watcher->deleteLater();
        KisImageSP image = weakImage;
        if (!image || !manager || !flats) return;
        KisNodeSP active = weakActive;
        Target target;
        target.newLayer = new KisPaintLayer(image.data(), i18nc("@item:layer name: a flat color for every area of the line art", "Flats"),
                                            OPACITY_OPAQUE_U8, flats);
        if (fromLayer && active && active->parent()) {
            // under clear line art; over opaque line art, multiplied, so the lines show through
            const bool opaque = active->paintDevice()->exactBounds().contains(image->bounds())
                && active->paintDevice()->pixel(image->bounds().center()).opacityU8() == OPACITY_OPAQUE_U8;
            if (opaque) target.newLayer->setCompositeOpId(COMPOSITE_MULT);
            target.parent = active->parent();
            target.above = opaque ? active : active->prevSibling();
        } else {
            target.parent = image->root();
            target.above = image->root()->lastChild();
        }
        KisStrokeStrategyUndoCommandBased *strategy =
            new KisStrokeStrategyUndoCommandBased(kundo2_i18n("Auto Flats"), false, image.data());
        KisStrokeId stroke = image->startStroke(strategy);
        KIS_SAFE_ASSERT_RECOVER_RETURN(stroke);
        addLayerJob(image, stroke, target);
        image->endStroke(stroke);
    });
    watcher->setFuture(QtConcurrent::run([lines, bounds, options, colorSpace]() -> KisPaintDeviceSP {
        // an exception thrown here would be thrown again in the window's event loop, and end the app
        try {
            // Auto: the areas the lines enclose, whatever openings they leave
            if (options.closeGap <= 0) {
                if (const QSharedPointer<const KisLineArtRegions> regions = KisLineArtRegions::of(lines, bounds)) return regions->flats(colorSpace);
            }
            return KisLineArtFill::flats(lines, bounds, gapFor(options, lines, bounds.center(), bounds, 0.75), options.speckSize, colorSpace);
        } catch (const std::exception &) {
            return nullptr;
        }
    }));
}

bool KisColorDrop::eventFilter(QObject *watched, QEvent *event)
{
    QWidget *canvas = d->canvasWidget();
    if (!d->panel || !canvas) return false;
    // Space pans: its presses only look around
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Space && !key->isAutoRepeat()) d->spaceHeld = event->type() == QEvent::KeyPress;
    } else if (event->type() == QEvent::ApplicationDeactivate) {
        d->spaceHeld = false;
    }
    // While the panel shows, the fill is still being decided: Enter keeps it as it is and Esc takes it back (keeping
    // on filling, Esc only stops), unless a number is being typed; carrying on painting keeps it too.
    if (event->type() == QEvent::KeyPress && !d->keepFilling) {
        QWidget *focus = QApplication::focusWidget();
        const bool first = focus ? watched == focus : watched == canvas->window();
        // a slider box dragged holds the focus without being typed in: its text is read only until a double click
        const QLineEdit *edit = qobject_cast<QAbstractSpinBox *>(focus) ? focus->findChild<QLineEdit *>() : qobject_cast<QLineEdit *>(focus);
        const bool typing = edit && !edit->isReadOnly();
        if (first && !typing && (!focus || focus->window() == canvas->window())) {
            const int key = static_cast<QKeyEvent *>(event)->key();
            if (key == Qt::Key_Return || key == Qt::Key_Enter) {
                d->hidePanel();
                return true;
            }
            if (key == Qt::Key_Escape) {
                d->takeBack();
                d->hidePanel();
                return true;
            }
        }
        return false;
    }
    if (watched != canvas) return false;
    if (!d->keepFilling) {
        // painting on keeps the fill; panning, zooming, turning (other buttons, modifiers, Space) look around with it open
        if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::TabletPress) {
            const Qt::MouseButton button = event->type() == QEvent::MouseButtonPress ? static_cast<QMouseEvent *>(event)->button()
                                                                                     : static_cast<QTabletEvent *>(event)->button();
            if (button == Qt::LeftButton && static_cast<QInputEvent *>(event)->modifiers() == Qt::NoModifier && !d->spaceHeld) d->hidePanel();
        }
        return false;
    }
    // Keeping on filling: a tap on the canvas fills, a drag does nothing, Esc or a right click stops.
    // a pen's tap arrives as a tablet event and then again as a mouse event made from it: one fill
    if (auto *mouse = dynamic_cast<QMouseEvent *>(event); mouse && mouse->source() != Qt::MouseEventNotSynthesized) return true;
    if (dynamic_cast<QTabletEvent *>(event)) event->accept();
    auto position = [event]() -> QPoint {
        if (auto *tablet = dynamic_cast<QTabletEvent *>(event)) return tablet->pos();
        return static_cast<QMouseEvent *>(event)->pos();
    };
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::TabletPress: {
        const bool right = event->type() == QEvent::MouseButtonPress
            ? static_cast<QMouseEvent *>(event)->button() == Qt::RightButton
            : static_cast<QTabletEvent *>(event)->button() == Qt::RightButton;
        if (right) {
            d->hidePanel();
            return true;
        }
        // only a plain tap fills: middle button, modifiers and Space keep panning, zooming and picking
        const Qt::MouseButton button = event->type() == QEvent::MouseButtonPress ? static_cast<QMouseEvent *>(event)->button()
                                                                                 : static_cast<QTabletEvent *>(event)->button();
        if (button != Qt::LeftButton || static_cast<QInputEvent *>(event)->modifiers() != Qt::NoModifier || d->spaceHeld) {
            return false;
        }
        d->pressed = true;
        d->pressAt = position();
        return true;
    }
    case QEvent::MouseMove:
    case QEvent::TabletMove:
        return d->pressed;
    case QEvent::MouseButtonRelease:
    case QEvent::TabletRelease:
        if (!d->pressed) return false;
        d->pressed = false;
        if ((position() - d->pressAt).manhattanLength() <= KisModernStyle::dragDistance(static_cast<QInputEvent *>(event))) {
            // the panel stays where it is: what it changes is this newest fill
            d->options = Options::read();
            d->threshold = d->options.threshold;
            fillAt(d->keepColor, d->imagePoint(d->pressAt));
        }
        return true;
    case QEvent::KeyPress:
        if (static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
            d->hidePanel();
            return true;
        }
        return false;
    default:
        return false;
    }
}
