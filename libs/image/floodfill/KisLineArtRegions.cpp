/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "KisLineArtRegions.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <new>
#include <utility>

#include <QColor>
#include <QImage>
#include <QList>
#include <QMutex>
#include <QMutexLocker>

#include "KisGridRenderer.h"
#include "KisLineArtFill.h"
#include "kis_global.h"
#include "kis_paint_device.h"
#include "kis_pixel_selection.h"
#include "kis_sequential_iterator.h"

namespace
{

/// A neck under this share of the thinner side's thickness keeps two regions apart
constexpr float ratio = 0.5f;
/// ... and so does one under this share of the enclosed side's thickness
constexpr float narrow = 0.5f;
/// ... whose opening is under this share of the outline it would complete
constexpr float opening = 0.25f;
/// A neck less than this much lower than either peak is no neck
constexpr float shallow = 1.0f;
/// A region thinner than this many half-widths of its lines is paper between strokes (a strand)
constexpr float strandWidths = 6.0f;

constexpr qint32 farAway = 1 << 30;

/// The squared distance of every pixel to the nearest source pixel, and which pixel that is (-1 for none)
struct Field {
    std::vector<qint32> d2;
    std::vector<qint32> nearest;
};

/// One row of an exact distance transform (Felzenszwalb and Huttenlocher): the lower envelope of the
/// parabolas the columns give, each from its nearest source pixel in its column (\p rowOf)
void envelope(const qint32 *f, const qint32 *rowOf, qint32 *outD2, qint32 *outNearest, int width, std::vector<int> &v,
              std::vector<double> &z)
{
    int k = -1;
    for (int q = 0; q < width; q++) {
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
        std::fill(outD2, outD2 + width, farAway);
        std::fill(outNearest, outNearest + width, -1);
        return;
    }
    int j = 0;
    for (int q = 0; q < width; q++) {
        while (z[j + 1] < q) j++;
        const int c = v[j];
        outD2[q] = qint32(qMin<qint64>(farAway, qint64(q - c) * (q - c) + f[c]));
        outNearest[q] = rowOf[c] * width + c;
    }
}

/// The exact Euclidean distance field of \p source (pixels where it equals \p value), on all threads
Field distances(const std::vector<quint8> &source, quint8 value, int width, int height)
{
    std::vector<qint32> columns(size_t(width) * height), rows(size_t(width) * height);
    constexpr int band = 64;
    KisGridRenderer::forEachOnAllThreads((width + band - 1) / band, [&](int n) {
        for (int x = n * band; x < qMin(width, (n + 1) * band); x++) {
            int last = -1;
            for (int y = 0; y < height; y++) {
                const size_t i = size_t(y) * width + x;
                if (source[i] == value) last = y;
                rows[i] = last;
            }
            int next = -1;
            for (int y = height - 1; y >= 0; y--) {
                const size_t i = size_t(y) * width + x;
                if (source[i] == value) next = y;
                const int up = rows[i];
                int row = up;
                if (next >= 0 && (up < 0 || next - y < y - up)) row = next;
                rows[i] = row;
                columns[i] = row < 0 ? farAway : (row - y) * (row - y);
            }
        }
    });
    Field field;
    field.d2.resize(size_t(width) * height);
    field.nearest.resize(size_t(width) * height);
    KisGridRenderer::forEachOnAllThreads((height + band - 1) / band, [&](int n) {
        std::vector<int> v(width);
        std::vector<double> z(width + 1);
        for (int y = n * band; y < qMin(height, (n + 1) * band); y++) {
            const size_t at = size_t(y) * width;
            envelope(columns.data() + at, rows.data() + at, field.d2.data() + at, field.nearest.data() + at, width, v, z);
        }
    });
    return field;
}

/// The free pixels, farthest from ink first, ties in reading order (a stable radix sort)
std::vector<qint32> descending(const std::vector<qint32> &d2)
{
    qint32 top = 0;
    size_t count = 0;
    for (qint32 d : d2) {
        if (d > 0) {
            count++;
            top = qMax(top, d);
        }
    }
    std::vector<qint32> order, other(count);
    std::vector<quint32> key, otherKey(count);
    order.reserve(count);
    key.reserve(count);
    for (size_t i = 0; i < d2.size(); i++) {
        if (d2[i] > 0) {
            order.push_back(qint32(i));
            key.push_back(quint32(top - d2[i]));
        }
    }
    constexpr int bits = 11;
    std::vector<size_t> bucket((1 << bits) + 1);
    for (int shift = 0; shift < 32 && (quint32(top) >> shift) != 0; shift += bits) {
        std::fill(bucket.begin(), bucket.end(), 0);
        for (quint32 k : key) bucket[((k >> shift) & ((1 << bits) - 1)) + 1]++;
        for (size_t b = 1; b < bucket.size(); b++) bucket[b] += bucket[b - 1];
        for (size_t i = 0; i < count; i++) {
            const size_t to = bucket[(key[i] >> shift) & ((1 << bits) - 1)]++;
            other[to] = order[i];
            otherKey[to] = key[i];
        }
        order.swap(other);
        key.swap(otherKey);
    }
    return order;
}

inline qint32 find(std::vector<qint32> &parent, qint32 i)
{
    qint32 root = i;
    while (parent[size_t(root)] != root) root = parent[size_t(root)];
    while (parent[size_t(i)] != root) {
        const qint32 next = parent[size_t(i)];
        parent[size_t(i)] = root;
        i = next;
    }
    return root;
}

/// The ink pixel across the neck at (\p x, \p y) of half-width \p d from its nearest ink \p near: the nearest
/// on the other side, -1 if there is none within reach
qint32 opposite(const std::vector<quint8> &wall, int width, int height, int x, int y, float d, qint32 near)
{
    const int ax = near % width, ay = near / width;
    const int r = int(d) + 3;
    qint64 best = LLONG_MAX;
    qint32 found = -1;
    for (int yy = qMax(0, y - r); yy <= qMin(height - 1, y + r); yy++) {
        for (int xx = qMax(0, x - r); xx <= qMin(width - 1, x + r); xx++) {
            const qint32 i = yy * width + xx;
            if (!wall[size_t(i)]) continue;
            if ((yy - y) * (ay - y) + (xx - x) * (ax - x) >= 0) continue;
            const qint64 dd = qint64(yy - y) * (yy - y) + qint64(xx - x) * (xx - x);
            if (dd < best) {
                best = dd;
                found = i;
            }
        }
    }
    return found;
}

/// The merge tree of free space: every flooded pixel's parent, each root's peak and outline, and the necks kept apart
struct Tree {
    std::vector<qint32> parent;
    std::vector<float> peak;
    std::vector<qint32> edge;
    std::vector<qint32> necks;
};

/**
 * Floods the distance field from its peaks down, joining regions where they meet unless the neck between
 * them is narrow: for the thinner one, or for the outline the enclosed one would complete when both sides
 * of the opening are strokes (\p component, with each one's \p extent across) longer than it.
 */
Tree flood(const Field &ink, const std::vector<quint8> &wall, const std::vector<qint32> &component,
           const std::vector<float> &extent, int width, int height)
{
    const size_t n = size_t(width) * height;
    Tree tree;
    tree.parent.assign(n, -1);
    tree.peak.assign(n, 0.0f);
    tree.edge.assign(n, 0);
    std::vector<qint32> &parent = tree.parent;
    std::vector<float> &peak = tree.peak;
    std::vector<qint32> &edge = tree.edge;
    const std::vector<qint32> order = descending(ink.d2);
    qint32 roots[8];
    for (const qint32 p : order) {
        const float d = std::sqrt(float(ink.d2[size_t(p)]));
        const int y = p / width, x = p % width;
        int count = 0;
        for (int dy = -1; dy <= 1; dy++) {
            for (int dx = -1; dx <= 1; dx++) {
                if (dy == 0 && dx == 0) continue;
                const int yy = y + dy, xx = x + dx;
                if (yy < 0 || yy >= height || xx < 0 || xx >= width) continue;
                const qint32 q = yy * width + xx;
                if (parent[size_t(q)] < 0) continue;
                const qint32 r = find(parent, q);
                if (std::find(roots, roots + count, r) == roots + count) roots[count++] = r;
            }
        }
        // the outline: edges to pixels not flooded yet, and to the frame
        qint32 own = 0;
        const int sides[4][2] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
        for (const auto &s : sides) {
            const int yy = y + s[0], xx = x + s[1];
            if (yy < 0 || yy >= height || xx < 0 || xx >= width) {
                own++;
                continue;
            }
            const qint32 q = yy * width + xx;
            if (parent[size_t(q)] >= 0) edge[size_t(find(parent, q))]--;
            else own++;
        }
        if (count == 0) {
            parent[size_t(p)] = p;
            peak[size_t(p)] = d;
            edge[size_t(p)] = own;
            continue;
        }
        int best = 0;
        for (int j = 1; j < count; j++) {
            if (peak[size_t(roots[j])] > peak[size_t(roots[best])]) best = j;
        }
        qint32 a = roots[best];
        parent[size_t(p)] = a;
        edge[size_t(a)] += own;
        // a neck against the frame is the background narrowing: the picture goes on past it
        const float frame = float(qMin(qMin(x, y), qMin(width - 1 - x, height - 1 - y)));
        bool kept = false;
        for (int j = 0; j < count; j++) {
            if (j == best) continue;
            qint32 b = find(parent, roots[j]);
            a = find(parent, a);
            if (a == b) continue;
            const float thinner = qMin(peak[size_t(a)], peak[size_t(b)]);
            // the enclosed side: the one with the shorter outline
            const qint32 e = edge[size_t(b)] < edge[size_t(a)] ? b : a;
            bool apart = false;
            if (frame > d + 1.5f && thinner - d >= shallow) {
                if (d < ratio * thinner) {
                    apart = true;
                } else if (d < narrow * peak[size_t(e)] && 2 * d < opening * float(edge[size_t(e)])) {
                    // an opening in a contour: both its sides are strokes longer than it, not specks
                    const qint32 near = ink.nearest[size_t(p)];
                    const qint32 across = near >= 0 ? opposite(wall, width, height, x, y, d, near) : -1;
                    apart = across >= 0 && extent[size_t(component[size_t(near)])] >= 2 * d
                        && extent[size_t(component[size_t(across)])] >= 2 * d;
                }
            }
            if (apart) {
                kept = true;
            } else {
                if (peak[size_t(b)] > peak[size_t(a)]) std::swap(a, b);
                parent[size_t(b)] = a;
                edge[size_t(a)] += edge[size_t(b)];
            }
        }
        if (kept) tree.necks.push_back(p);
    }
    return tree;
}

/// \p wall with each neck closed by its chord: a 4-connected line between the two ink points it lies between
std::vector<quint8> chords(const std::vector<quint8> &wall, const Field &ink, const std::vector<qint32> &necks, int width,
                           int height)
{
    std::vector<quint8> out = wall;
    for (const qint32 p : necks) {
        const int y = p / width, x = p % width;
        const float d = std::sqrt(float(ink.d2[size_t(p)]));
        const qint32 near = ink.nearest[size_t(p)];
        if (near < 0) continue;
        const qint32 across = opposite(wall, width, height, x, y, d, near);
        if (across < 0) continue;
        const qint64 ax = near % width, ay = near / width, bx = across % width, by = across / width;
        qint64 cx = ax, cy = ay;
        out[size_t(cy * width + cx)] = 1;
        while (cx != bx || cy != by) {
            const int sy = (by > cy) - (by < cy), sx = (bx > cx) - (bx < cx);
            // a step on the axis that keeps it nearest the true line; never diagonal, so no flood slips through
            if (sx != 0 && sy != 0) {
                const qint64 ex = qAbs((cx + sx - ax) * (by - ay) - (cy - ay) * (bx - ax));
                const qint64 ey = qAbs((cx - ax) * (by - ay) - (cy + sy - ay) * (bx - ax));
                if (ex <= ey) cx += sx;
                else cy += sy;
            } else if (sx != 0) {
                cx += sx;
            } else {
                cy += sy;
            }
            out[size_t(cy * width + cx)] = 1;
        }
    }
    return out;
}

/// The 8-connected strokes of \p wall (0 off them) and how far each reaches across, its longer side
void strokes(const std::vector<quint8> &wall, int width, int height, std::vector<qint32> &component, std::vector<float> &extent)
{
    component.assign(wall.size(), 0);
    extent.assign(1, 0.0f);
    std::vector<qint32> todo;
    for (size_t start = 0; start < wall.size(); start++) {
        if (!wall[start] || component[start]) continue;
        const qint32 id = qint32(extent.size());
        int left = width, right = -1, top = height, bottom = -1;
        component[start] = id;
        todo.push_back(qint32(start));
        while (!todo.empty()) {
            const qint32 p = todo.back();
            todo.pop_back();
            const int y = p / width, x = p % width;
            left = qMin(left, x);
            right = qMax(right, x);
            top = qMin(top, y);
            bottom = qMax(bottom, y);
            for (int yy = qMax(0, y - 1); yy <= qMin(height - 1, y + 1); yy++) {
                for (int xx = qMax(0, x - 1); xx <= qMin(width - 1, x + 1); xx++) {
                    const size_t q = size_t(yy) * width + xx;
                    if (wall[q] && !component[q]) {
                        component[q] = id;
                        todo.push_back(qint32(q));
                    }
                }
            }
        }
        extent.push_back(float(qMax(right - left + 1, bottom - top + 1)));
    }
}

/// The median of square roots of \p values[from, to), sorted
float medianRoot(const std::vector<std::pair<qint32, qint32>> &values, size_t from, size_t to)
{
    const size_t count = to - from, mid = from + count / 2;
    if (count % 2) return std::sqrt(float(values[mid].second));
    return 0.5f * (std::sqrt(float(values[mid - 1].second)) + std::sqrt(float(values[mid].second)));
}

struct Cached {
    QRect bounds;
    QSharedPointer<const KisLineArtRegions> regions;
};

} // namespace

KisLineArtRegions::KisLineArtRegions(const std::vector<quint8> &wall, const QRect &bounds)
    : m_bounds(bounds)
{
    const int width = bounds.width(), height = bounds.height();
    const size_t n = size_t(width) * height;
    if (n == 0 || wall.size() != n) return;
    m_wall = wall;
    m_labels.assign(n, 0);
    const bool anyInk = std::find(wall.begin(), wall.end(), quint8(1)) != wall.end();
    const bool anyFree = std::find(wall.begin(), wall.end(), quint8(0)) != wall.end();
    if (!anyInk || !anyFree) {
        m_count = 1;
        m_strand.assign(1, false);
        m_extents.assign(1, QRect(0, 0, width, height));
        m_nearStart.assign(2, 0);
        m_enclosed.assign(1, {});
        return;
    }

    std::vector<qint32> component;
    std::vector<float> extent;
    strokes(wall, width, height, component, extent);
    Field ink = distances(wall, 1, width, height);
    Tree tree = flood(ink, wall, component, extent, width, height);
    // the necks kept apart, closed by their chords: built again, the regions end at those lines
    std::vector<quint8> closed;
    if (!tree.necks.empty()) {
        closed = chords(wall, ink, tree.necks, width, height);
        ink = distances(closed, 1, width, height);
        tree = flood(ink, closed, component, extent, width, height);
    }
    const std::vector<quint8> &lines = closed.empty() ? wall : closed;
    ink = Field();

    // free pixels by their root, numbered from 0
    std::vector<qint32> &labels = m_labels;
    std::vector<float> peaks;
    {
        std::vector<qint32> idOf(n, -1);
        for (size_t p = 0; p < n; p++) {
            if (tree.parent[p] < 0) continue;
            const qint32 root = find(tree.parent, qint32(p));
            if (idOf[size_t(root)] < 0) {
                idOf[size_t(root)] = qint32(peaks.size());
                peaks.push_back(tree.peak[size_t(root)]);
            }
            labels[p] = idOf[size_t(root)];
        }
    }
    tree = Tree();
    m_count = int(peaks.size());

    // ink takes the region of its nearest free pixel
    const Field free = distances(lines, 0, width, height);
    for (size_t p = 0; p < n; p++) {
        if (lines[p] && free.nearest[p] >= 0) labels[p] = labels[size_t(free.nearest[p])];
    }

    // strands: regions thinner than a few half-widths of the lines around them, measured on the lines' ridges
    std::vector<std::pair<qint32, qint32>> ridge;
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            const size_t p = size_t(y) * width + x;
            if (!lines[p]) continue;
            const qint32 half = free.d2[p];
            bool top = true;
            for (int yy = qMax(0, y - 1); yy <= qMin(height - 1, y + 1) && top; yy++) {
                for (int xx = qMax(0, x - 1); xx <= qMin(width - 1, x + 1); xx++) {
                    const size_t q = size_t(yy) * width + xx;
                    if (lines[q] && free.d2[q] > half) {
                        top = false;
                        break;
                    }
                }
            }
            if (top) ridge.emplace_back(labels[p], half);
        }
    }
    std::sort(ridge.begin(), ridge.end(), [](const auto &a, const auto &b) { return a.second < b.second; });
    const float everywhere = ridge.empty() ? 1.0f : medianRoot(ridge, 0, ridge.size());
    std::stable_sort(ridge.begin(), ridge.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    std::vector<float> lineWidth(size_t(m_count), everywhere);
    for (size_t from = 0; from < ridge.size();) {
        size_t to = from;
        while (to < ridge.size() && ridge[to].first == ridge[from].first) to++;
        if (to - from >= 8) lineWidth[size_t(ridge[from].first)] = medianRoot(ridge, from, to);
        from = to;
    }
    m_strand.assign(size_t(m_count), false);
    for (int r = 0; r < m_count; r++) m_strand[size_t(r)] = peaks[size_t(r)] < strandWidths * lineWidth[size_t(r)];

    // where each region is, and which strands touch
    m_extents.assign(size_t(m_count), QRect());
    std::vector<std::pair<qint32, qint32>> touching;
    // strands beside wide regions, to find the strands one shape surrounds
    std::vector<std::pair<qint32, qint32>> besideWide;
    // strands that meet a wide region with no ink between them
    std::vector<bool> open(size_t(m_count), false);
    for (int y = 0; y < height; y++) {
        int runStart = 0;
        for (int x = 0; x < width; x++) {
            const size_t p = size_t(y) * width + x;
            const qint32 a = labels[p];
            if (x + 1 == width || labels[p + 1] != a) {
                m_extents[size_t(a)] |= QRect(runStart, y, x - runStart + 1, 1);
                runStart = x + 1;
            }
            for (const qint32 b : {x + 1 < width ? labels[p + 1] : a, y + 1 < height ? labels[p + width] : a}) {
                if (b == a) continue;
                const bool strandA = m_strand[size_t(a)], strandB = m_strand[size_t(b)];
                if (strandA != strandB && !wall[p] && !wall[x + 1 < width && b == labels[p + 1] ? p + 1 : p + width]) open[size_t(strandA ? a : b)] = true;
                if (strandA && strandB) touching.emplace_back(a, b);
                else if (strandA) besideWide.emplace_back(a, b);
                else if (strandB) besideWide.emplace_back(b, a);
            }
        }
    }
    const size_t one = touching.size();
    for (size_t i = 0; i < one; i++) touching.emplace_back(touching[i].second, touching[i].first);
    std::sort(touching.begin(), touching.end());
    touching.erase(std::unique(touching.begin(), touching.end()), touching.end());
    m_nearStart.assign(size_t(m_count) + 1, 0);
    for (const auto &t : touching) m_nearStart[size_t(t.first) + 1]++;
    for (int r = 0; r < m_count; r++) m_nearStart[size_t(r) + 1] += m_nearStart[size_t(r)];
    m_near.resize(touching.size());
    for (size_t i = 0; i < touching.size(); i++) m_near[i] = touching[i].second;

    // a group of touching strands beside a single wide region lies inside it (hatching, shading strokes) and fills with it,
    // unless a line closes it off: a lock of hair is a shape of its own, while hatching opens at the ends of its strokes
    std::vector<qint32> group(size_t(m_count), -1);
    std::vector<std::vector<qint32>> groups;
    for (int r = 0; r < m_count; r++) {
        if (!m_strand[size_t(r)] || group[size_t(r)] >= 0) continue;
        const qint32 g = qint32(groups.size());
        groups.emplace_back();
        std::vector<qint32> todo {r};
        group[size_t(r)] = g;
        while (!todo.empty()) {
            const qint32 a = todo.back();
            todo.pop_back();
            groups.back().push_back(a);
            for (qint32 i = m_nearStart[size_t(a)]; i < m_nearStart[size_t(a) + 1]; i++) {
                const qint32 b = m_near[size_t(i)];
                if (group[size_t(b)] < 0) {
                    group[size_t(b)] = g;
                    todo.push_back(b);
                }
            }
        }
    }
    std::vector<qint32> wideOf(groups.size(), -1);
    std::vector<int> rim(groups.size(), 0), opened(groups.size(), 0);
    std::vector<bool> counted(size_t(m_count), false);
    for (const auto &t : besideWide) {
        if (!counted[size_t(t.first)]) {
            counted[size_t(t.first)] = true;
            rim[size_t(group[size_t(t.first)])]++;
            opened[size_t(group[size_t(t.first)])] += open[size_t(t.first)];
        }
        qint32 &wide = wideOf[size_t(group[size_t(t.first)])];
        wide = wide == -1 || wide == t.second ? t.second : -2;
    }
    m_enclosed.assign(size_t(m_count), {});
    for (size_t g = 0; g < groups.size(); g++) {
        if (wideOf[g] < 0 || opened[g] * 2 < rim[g]) continue;
        std::vector<qint32> &inside = m_enclosed[size_t(wideOf[g])];
        inside.insert(inside.end(), groups[g].begin(), groups[g].end());
    }
}

int KisLineArtRegions::regionAt(const QPoint &point) const
{
    if (!m_bounds.contains(point) || m_labels.empty()) return -1;
    return m_labels[size_t(point.y() - m_bounds.y()) * m_bounds.width() + point.x() - m_bounds.x()];
}

bool KisLineArtRegions::isInk(const QPoint &point) const
{
    if (!m_bounds.contains(point) || m_wall.empty()) return false;
    return m_wall[size_t(point.y() - m_bounds.y()) * m_bounds.width() + point.x() - m_bounds.x()];
}

std::vector<bool> KisLineArtRegions::pick(const QPoint &point) const
{
    std::vector<bool> taken(size_t(m_count), false);
    const int start = regionAt(point);
    if (start < 0) return taken;
    taken[size_t(start)] = true;
    if (!m_strand[size_t(start)]) {
        if (size_t(start) < m_enclosed.size()) {
            for (const qint32 r : m_enclosed[size_t(start)]) taken[size_t(r)] = true;
        }
        return taken;
    }
    std::vector<qint32> todo {start};
    while (!todo.empty()) {
        const qint32 r = todo.back();
        todo.pop_back();
        for (qint32 i = m_nearStart[size_t(r)]; i < m_nearStart[size_t(r) + 1]; i++) {
            const qint32 b = m_near[size_t(i)];
            if (!taken[size_t(b)]) {
                taken[size_t(b)] = true;
                todo.push_back(b);
            }
        }
    }
    return taken;
}

KisPixelSelectionSP KisLineArtRegions::selectionAt(const QPoint &point, bool underLines, KisPaintDeviceSP target) const
{
    KisPixelSelectionSP selection = new KisPixelSelection();
    const std::vector<bool> taken = pick(point);
    QRect area;
    for (int r = 0; r < m_count; r++) {
        if (taken[size_t(r)]) area |= m_extents[size_t(r)];
    }
    if (area.isEmpty()) return selection;
    const int width = m_bounds.width();
    // under lines only where the layer filled has no ink of its own: on the layer of the lines it would cover them
    QImage targetImage;
    if (underLines && target) {
        targetImage = target->convertToQImage(nullptr, m_bounds.x() + area.x(), m_bounds.y() + area.y(), area.width(), area.height());
    }
    KisSequentialIterator it(selection, area.translated(m_bounds.topLeft()));
    while (it.nextPixel()) {
        const int x = it.x() - m_bounds.x(), y = it.y() - m_bounds.y();
        const size_t p = size_t(y) * width + x;
        if (!taken[size_t(m_labels[p])]) continue;
        if (m_wall[p]) {
            if (!underLines) continue;
            if (!targetImage.isNull()) {
                const QRgb *row = reinterpret_cast<const QRgb *>(targetImage.constScanLine(y - area.y()));
                if (KisLineArtFill::inkOf(row[x - area.x()]) >= KisLineArtFill::lineInk) continue;
            }
        }
        *it.rawData() = MAX_SELECTED;
    }
    selection->invalidateOutlineCache();
    return selection;
}

KisPaintDeviceSP KisLineArtRegions::flats(const KoColorSpace *colorSpace) const
{
    if (m_count < 1) return nullptr;
    const int width = m_bounds.width(), height = m_bounds.height();
    // touching strands are one area: hair is one color, not one per gap between strokes
    std::vector<qint32> area(size_t(m_count), -1);
    int areas = 0;
    for (int r = 0; r < m_count; r++) {
        if (area[size_t(r)] >= 0) continue;
        area[size_t(r)] = areas;
        std::vector<qint32> todo {r};
        while (!todo.empty()) {
            const qint32 a = todo.back();
            todo.pop_back();
            for (qint32 i = m_nearStart[size_t(a)]; i < m_nearStart[size_t(a) + 1]; i++) {
                const qint32 b = m_near[size_t(i)];
                if (area[size_t(b)] < 0) {
                    area[size_t(b)] = areas;
                    todo.push_back(b);
                }
            }
        }
        areas++;
    }
    // the paper around the drawing: the largest area that reaches the edge
    std::vector<qint64> size(size_t(areas), 0);
    std::vector<bool> edge(size_t(areas), false);
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            const qint32 a = area[size_t(m_labels[size_t(y) * width + x])];
            size[size_t(a)]++;
            if (x == 0 || y == 0 || x == width - 1 || y == height - 1) edge[size_t(a)] = true;
        }
    }
    int paper = -1;
    for (int a = 0; a < areas; a++) {
        if (edge[size_t(a)] && (paper < 0 || size[size_t(a)] > size[size_t(paper)])) paper = a;
    }
    // colors spread around the hue circle by the golden angle, so neighbors rarely look alike
    std::vector<QRgb> colors(size_t(areas), 0);
    for (int a = 0; a < areas; a++) {
        if (a == paper) continue;
        const qreal hue = std::fmod(0.11 + (a + 1) * 0.6180339887, 1.0);
        const qreal lightness = 0.68 + 0.08 * (((a + 1) * 7) % 3) / 2.0;
        colors[size_t(a)] = QColor::fromHslF(hue, 0.45, lightness).rgba();
    }
    QImage out(width, height, QImage::Format_ARGB32);
    for (int y = 0; y < height; y++) {
        QRgb *row = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < width; x++) row[x] = colors[size_t(area[size_t(m_labels[size_t(y) * width + x])])];
    }
    KisPaintDeviceSP device = new KisPaintDevice(colorSpace);
    device->convertFromQImage(out, nullptr, m_bounds.x(), m_bounds.y());
    return device;
}

namespace
{
/// Ink this wide both ways is no line, but color laid under or between the lines, unless it is as dark as
/// lines are (a spotted black closes an area as a line does)
constexpr int flatWidth = 24;
constexpr int darkInk = 192;
/// A step of ink from a pixel to the next smaller than this is still the same color, not a line's edge
constexpr int sameInk = 8;

/**
 * The walls of a picture of ink: its ink, less the flat colors laid among the lines. A mid-tone flat has as much ink
 * as a pale line, so coloring one area walled it off and opened the areas beside it.
 */
std::vector<quint8> wallsOf(const std::vector<quint8> &ink, int width, int height)
{
    std::vector<quint8> wall(ink.size());
    // the largest square of ink ending at each pixel, a row at a time
    std::vector<int> above(size_t(width) + 1, 0);
    std::vector<int> flats;
    for (int y = 0; y < height; y++) {
        int diagonal = 0, left = 0;
        for (int x = 0; x < width; x++) {
            const int p = y * width + x;
            const bool inked = ink[size_t(p)] >= KisLineArtFill::lineInk;
            wall[size_t(p)] = inked;
            const int up = above[size_t(x)];
            const int square = inked ? std::min({up, left, diagonal}) + 1 : 0;
            above[size_t(x)] = square;
            diagonal = up;
            left = square;
            if (square < flatWidth) continue;
            const int middle = p - (flatWidth / 2) * width - flatWidth / 2;
            if (ink[size_t(middle)] < darkInk && wall[size_t(middle)]) {
                wall[size_t(middle)] = 0;
                flats.push_back(middle);
            }
        }
    }
    // each flat out to where its color ends, into its corners and narrow parts
    std::vector<int> fringe;
    while (!flats.empty()) {
        const int p = flats.back();
        flats.pop_back();
        const int x = p % width;
        const int level = ink[size_t(p)];
        for (const int q : {x > 0 ? p - 1 : -1, x < width - 1 ? p + 1 : -1, p - width, p + width}) {
            if (q < 0 || q >= int(ink.size()) || !wall[size_t(q)] || ink[size_t(q)] >= darkInk) continue;
            if (ink[size_t(q)] <= level - sameInk) fringe.push_back(q);
            if (std::abs(ink[size_t(q)] - level) >= sameInk) continue;
            wall[size_t(q)] = 0;
            flats.push_back(q);
        }
    }
    // the soft edge where it gives way to a lighter color: no line, which is darker than what it lies on
    for (int depth = 0; depth < 2; depth++) {
        std::vector<int> next;
        for (const int p : fringe) {
            if (!wall[size_t(p)]) continue;
            wall[size_t(p)] = 0;
            const int x = p % width;
            for (const int q : {x > 0 ? p - 1 : -1, x < width - 1 ? p + 1 : -1, p - width, p + width}) {
                if (q >= 0 && q < int(ink.size()) && wall[size_t(q)] && ink[size_t(q)] < ink[size_t(p)]) next.push_back(q);
            }
        }
        fringe.swap(next);
    }
    return wall;
}
}

QSharedPointer<const KisLineArtRegions> KisLineArtRegions::of(KisPaintDeviceSP lines, const QRect &bounds)
{
    if (!lines || bounds.isEmpty() || qint64(bounds.width()) * bounds.height() > largest) return {};
    static QMutex mutex;
    static QList<Cached> cache;
    try {
        const QImage image = lines->convertToQImage(nullptr, bounds.x(), bounds.y(), bounds.width(), bounds.height());
        if (image.isNull()) return {};
        std::vector<quint8> ink(size_t(bounds.width()) * bounds.height());
        for (int y = 0; y < bounds.height(); y++) {
            const QRgb *row = reinterpret_cast<const QRgb *>(image.constScanLine(y));
            for (int x = 0; x < bounds.width(); x++) {
                ink[size_t(y) * bounds.width() + x] = quint8(KisLineArtFill::inkOf(row[x]));
            }
        }
        const std::vector<quint8> wall = wallsOf(ink, bounds.width(), bounds.height());
        auto known = [&]() -> QSharedPointer<const KisLineArtRegions> {
            QMutexLocker locker(&mutex);
            for (int i = 0; i < cache.size(); i++) {
                if (cache[i].bounds == bounds && cache[i].regions->m_wall == wall) {
                    cache.move(i, 0);
                    return cache.first().regions;
                }
            }
            return {};
        };
        if (const QSharedPointer<const KisLineArtRegions> found = known()) return found;
        // one at a time: a fill that comes while the same areas are being worked out ahead waits for those
        static QMutex building;
        QMutexLocker builder(&building);
        if (const QSharedPointer<const KisLineArtRegions> found = known()) return found;
        QSharedPointer<const KisLineArtRegions> regions(new KisLineArtRegions(wall, bounds));
        QMutexLocker locker(&mutex);
        cache.prepend(Cached {bounds, regions});
        while (cache.size() > 2) cache.removeLast();
        return regions;
    } catch (const std::bad_alloc &) {
        return {};
    }
}
