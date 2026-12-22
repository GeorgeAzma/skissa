/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef KISLINEARTREGIONS_H
#define KISLINEARTREGIONS_H

#include <vector>

#include <QRect>
#include <QSharedPointer>

#include "kritaimage_export.h"
#include "kis_types.h"

class KoColorSpace;

/**
 * The areas line art encloses, found without a gap size: from the distance of every free pixel (not ink) to
 * the nearest ink and the merge tree of that field. Flooded from its highest points down, a region is born at
 * a peak (how thick it is) and meets another at a saddle (half the width of the neck between them). Two regions
 * stay apart where the neck is narrow for the thinner one, or narrow for the outline it would complete; each
 * neck kept apart is closed by its chord, the line between the two ink points across it, and the field is
 * built again so the regions end at that line. Ink belongs to the region of its nearest free pixel. Regions
 * about as thin as the strokes around them are strands (hair, hatching): a click on one takes every strand
 * it reaches through touching strands. See docs/skissa/mergetree.md.
 *
 * Made once per picture; what a click fills is then a lookup.
 */
class KRITAIMAGE_EXPORT KisLineArtRegions
{
public:
    /// Pictures larger than this many pixels aren't segmented (the fill falls back to closing gaps)
    static constexpr qint64 largest = 32 * 1024 * 1024;

    /**
     * The regions of the lines in \p lines within \p bounds (ink that is thin or near black: a flat color laid among
     * the lines is no wall), the last few pictures kept by their content, so
     * a picture that hasn't changed isn't segmented again. Null for an empty or too large area or when
     * memory runs out.
     */
    static QSharedPointer<const KisLineArtRegions> of(KisPaintDeviceSP lines, const QRect &bounds);

    /// The regions of \p wall (nonzero where there is ink), row by row over \p bounds
    KisLineArtRegions(const std::vector<quint8> &wall, const QRect &bounds);

    QRect bounds() const { return m_bounds; }
    int count() const { return m_count; }
    /// The region at \p point, -1 outside
    int regionAt(const QPoint &point) const;
    bool isInk(const QPoint &point) const;
    bool isStrand(int region) const { return region >= 0 && region < m_count && m_strand[size_t(region)]; }

    /// The regions a click at \p point fills: its own, and from a strand every strand it reaches; from a wide
    /// region the strands only it surrounds
    std::vector<bool> pick(const QPoint &point) const;

    /**
     * What a click at \p point fills, as a selection: the free pixels of the regions picked and, with
     * \p underLines, their ink, except where \p target (the layer filled) holds ink of its own.
     */
    KisPixelSelectionSP selectionAt(const QPoint &point, bool underLines, KisPaintDeviceSP target = nullptr) const;

    /**
     * Flat colors: every area its own color, reaching the middle of the lines, touching strands one area. The
     * largest area at the edge (the paper around the drawing) stays empty. A device in \p colorSpace.
     */
    KisPaintDeviceSP flats(const KoColorSpace *colorSpace) const;

    /// The region of every pixel, row by row over bounds()
    const std::vector<qint32> &labels() const { return m_labels; }

private:
    QRect m_bounds;
    int m_count {0};
    std::vector<qint32> m_labels;
    std::vector<quint8> m_wall;
    std::vector<bool> m_strand;
    std::vector<QRect> m_extents;
    /// Strands touching each strand: m_near[m_nearStart[r] .. m_nearStart[r + 1])
    std::vector<qint32> m_nearStart;
    std::vector<qint32> m_near;
    /// Strands that only this wide region surrounds (hatching inside a shape), taken with it
    std::vector<std::vector<qint32>> m_enclosed;
};

#endif
