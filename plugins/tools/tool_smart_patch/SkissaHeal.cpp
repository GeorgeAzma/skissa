/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "SkissaHeal.h"

#include <QImage>
#include <QPainter>
#include <QtConcurrentMap>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <vector>

#include <KoChannelInfo.h>
#include <KoColorSpace.h>
#include <kis_default_bounds_base.h>
#include <kis_paint_device.h>
#include <kis_pixel_selection.h>
#include <kis_selection.h>

/**
 * The covered area is cut into cells about as large as the pen. Each cell, those with the most known around them
 * first, is filled with the piece of the picture whose surroundings look most like the cell's own, so lines and
 * texture go on through it. What differs smoothly between the two, such as light across a sky, is added on top.
 *
 * Pieces are looked for in a small copy of the picture and settled at full size, so the time follows the number of
 * cells: not the pen's size, nor the canvas'.
 */
namespace
{
/// Pixels of a rectangle, colors multiplied by alpha
struct Pixels {
    QRect rect;
    int channels {0};
    std::vector<float> data;

    void reset(const QRect &r, int n)
    {
        rect = r;
        channels = n;
        data.assign(size_t(r.width()) * r.height() * n, 0.f);
    }
    float *at(int x, int y) { return data.data() + (size_t(y - rect.y()) * rect.width() + (x - rect.x())) * channels; }
    const float *at(int x, int y) const { return const_cast<Pixels *>(this)->at(x, y); }
};

/// A device's pixels as floats and back
class Access
{
public:
    explicit Access(KisPaintDeviceSP device)
        : m_device(device)
        , m_space(device->colorSpace())
        , m_channels(int(m_space->channelCount()))
        , m_pixelSize(int(m_space->pixelSize()))
    {
        Q_FOREACH (const KoChannelInfo *channel, m_space->channels()) {
            if (channel->channelType() == KoChannelInfo::ALPHA) m_alpha = channel->pos() / qMax(1, channel->size());
            const auto type = channel->channelValueType();
            if (type == KoChannelInfo::FLOAT16 || type == KoChannelInfo::FLOAT32 || type == KoChannelInfo::FLOAT64) m_float = true;
        }
    }

    int channels() const { return m_channels; }

    void read(const QRect &rect, Pixels &to) const
    {
        to.reset(rect, m_channels);
        std::vector<quint8> bytes(size_t(rect.width()) * rect.height() * m_pixelSize);
        m_device->readBytes(bytes.data(), rect);
        QVector<float> values(m_channels);
        const quint8 *pixel = bytes.data();
        float *out = to.data.data();
        for (size_t i = 0, n = size_t(rect.width()) * rect.height(); i < n; i++, pixel += m_pixelSize, out += m_channels) load(pixel, values, out);
    }

    /// Only every \p step-th pixel each way, averaged over squares of \p factor pixels
    void readSmall(const QRect &small, const QPoint &origin, int factor, const QRect &bounds, Pixels &to) const
    {
        const int step = qMax(1, factor / 4);
        QVector<float> values(m_channels);
        std::vector<float> one(m_channels);
        const QRect whole = QRect(origin + small.topLeft() * factor, small.size() * factor) & bounds;
        if (whole.isEmpty()) return;
        std::vector<quint8> bytes(size_t(whole.width()) * whole.height() * m_pixelSize);
        m_device->readBytes(bytes.data(), whole);
        for (int y = small.top(); y <= small.bottom(); y++) {
            for (int x = small.left(); x <= small.right(); x++) {
                const QRect square = QRect(origin + QPoint(x, y) * factor, QSize(factor, factor)) & whole;
                float *out = to.at(x, y);
                std::fill(out, out + m_channels, 0.f);
                int count = 0;
                for (int sy = square.top(); sy <= square.bottom(); sy += step) {
                    for (int sx = square.left(); sx <= square.right(); sx += step, count++) {
                        load(bytes.data() + (size_t(sy - whole.y()) * whole.width() + (sx - whole.x())) * m_pixelSize, values, one.data());
                        for (int c = 0; c < m_channels; c++) out[c] += one[c];
                    }
                }
                if (count) for (int c = 0; c < m_channels; c++) out[c] /= count;
            }
        }
    }

    void write(const Pixels &from)
    {
        std::vector<quint8> bytes(size_t(from.rect.width()) * from.rect.height() * m_pixelSize);
        QVector<float> values(m_channels);
        quint8 *pixel = bytes.data();
        const float *in = from.data.data();
        for (size_t i = 0, n = size_t(from.rect.width()) * from.rect.height(); i < n; i++, pixel += m_pixelSize, in += m_channels) {
            const float alpha = m_alpha < 0 ? 1.f : qBound(0.f, in[m_alpha], 1.f);
            for (int c = 0; c < m_channels; c++) {
                float value = c == m_alpha ? alpha : alpha > 1e-5f ? in[c] / alpha : 0.f;
                if (!m_float) value = qBound(0.f, value, 1.f);
                values[c] = value;
            }
            m_space->fromNormalisedChannelsValue(pixel, values);
        }
        m_device->writeBytes(bytes.data(), from.rect);
    }

private:
    void load(const quint8 *pixel, QVector<float> &values, float *out) const
    {
        m_space->normalisedChannelsValue(pixel, values);
        const float alpha = m_alpha < 0 ? 1.f : values[m_alpha];
        for (int c = 0; c < m_channels; c++) out[c] = c == m_alpha ? alpha : values[c] * alpha;
    }

    KisPaintDeviceSP m_device;
    const KoColorSpace *m_space;
    int m_channels;
    int m_pixelSize;
    int m_alpha {-1};
    bool m_float {false};
};

/// How unlike two sets of pixels are: how much their difference varies, and a little of its mean
struct Unlike {
    explicit Unlike(int channels) : n(channels), sum(size_t(channels), 0.f) {}

    void add(const float *a, const float *b)
    {
        for (int c = 0; c < n; c++) {
            const float d = a[c] - b[c];
            sum[c] += d;
            squares += d * d;
        }
        count++;
    }
    float value() const
    {
        if (!count) return 0.f;
        float mean = 0.f;
        for (float s : sum) mean += (s / count) * (s / count);
        return qMax(0.f, squares / count - mean) + 0.2f * mean;
    }

    int n;
    std::vector<float> sum;
    float squares {0.f};
    int count {0};
};

struct Cell {
    QRect rect;
    float known {0.f};
    bool filled {false};
    QPoint offset;
    bool hasOffset {false};
};

struct Found {
    float score {std::numeric_limits<float>::max()};
    QPoint offset;
};

enum State : quint8 { Known, Filled, Covered };

/// The smooth part of the difference around a cell, carried across it. Squares of \p grain pixels.
class Carry
{
public:
    Carry(const QRect &rect, int channels, int grain)
        : m_rect(rect)
        , m_channels(channels)
        , m_grain(grain)
    {
        m_levels.emplace_back((rect.width() + grain - 1) / grain, (rect.height() + grain - 1) / grain, channels);
    }

    void add(int x, int y, const std::vector<float> &difference, float weight)
    {
        Level &level = m_levels.front();
        const size_t i = size_t((y - m_rect.y()) / m_grain) * level.w + (x - m_rect.x()) / m_grain;
        for (int c = 0; c < m_channels; c++) level.sum[i * m_channels + c] += difference[c] * weight;
        level.weight[i] += weight;
    }

    void spread()
    {
        while (m_levels.back().w > 1 || m_levels.back().h > 1) {
            const Level &fine = m_levels.back();
            Level coarse((fine.w + 1) / 2, (fine.h + 1) / 2, m_channels);
            for (int y = 0; y < fine.h; y++) {
                for (int x = 0; x < fine.w; x++) {
                    const size_t from = size_t(y) * fine.w + x, to = size_t(y / 2) * coarse.w + x / 2;
                    for (int c = 0; c < m_channels; c++) coarse.sum[to * m_channels + c] += fine.sum[from * m_channels + c];
                    coarse.weight[to] += fine.weight[from];
                }
            }
            m_levels.push_back(std::move(coarse));
        }
        std::vector<float> above(m_channels);
        for (int i = int(m_levels.size()) - 1; i >= 0; i--) {
            Level &level = m_levels[i];
            for (int y = 0; y < level.h; y++) {
                for (int x = 0; x < level.w; x++) {
                    const size_t at = size_t(y) * level.w + x;
                    const float weight = level.weight[at];
                    const float own = qMin(1.f, weight);
                    if (i + 1 < int(m_levels.size())) m_levels[i + 1].sample((x + 0.5f) / 2, (y + 0.5f) / 2, above.data());
                    else std::fill(above.begin(), above.end(), 0.f);
                    for (int c = 0; c < m_channels; c++) {
                        float &value = level.sum[at * m_channels + c];
                        value = (weight > 0.f ? value / weight * own : 0.f) + above[c] * (1.f - own);
                    }
                }
            }
        }
    }

    void at(int x, int y, float *out) const
    {
        m_levels.front().sample((x - m_rect.x() + 0.5f) / m_grain, (y - m_rect.y() + 0.5f) / m_grain, out);
    }

private:
    struct Level {
        Level(int width, int height, int channels)
            : w(width), h(height), n(channels), sum(size_t(width) * height * channels, 0.f), weight(size_t(width) * height, 0.f) {}

        void sample(float x, float y, float *out) const
        {
            x = qBound(0.f, x - 0.5f, float(w - 1));
            y = qBound(0.f, y - 0.5f, float(h - 1));
            const int x0 = int(x), y0 = int(y), x1 = qMin(x0 + 1, w - 1), y1 = qMin(y0 + 1, h - 1);
            const float fx = x - x0, fy = y - y0;
            for (int c = 0; c < n; c++) {
                auto v = [&](int px, int py) { return sum[(size_t(py) * w + px) * n + c]; };
                out[c] = (v(x0, y0) * (1 - fx) + v(x1, y0) * fx) * (1 - fy) + (v(x0, y1) * (1 - fx) + v(x1, y1) * fx) * fy;
            }
        }

        int w, h, n;
        std::vector<float> sum;
        std::vector<float> weight;
    };

    QRect m_rect;
    int m_channels;
    int m_grain;
    std::vector<Level> m_levels;
};

class Healer
{
public:
    Healer(KisPaintDeviceSP device, const QRect &bounds, const QRect &area, std::vector<quint8> &&cover, int cellSize)
        : m_access(device)
        , m_n(m_access.channels())
        , m_bounds(bounds)
        , m_area(area)
        , m_cover(std::move(cover))
        , m_cellSize(cellSize)
        , m_factor(qMax(1, cellSize / 16))
    {
        m_state.resize(m_cover.size());
        std::transform(m_cover.begin(), m_cover.end(), m_state.begin(), [](quint8 c) { return c ? Covered : Known; });
        const int reach = m_cellSize * 6;
        m_origin = m_area.topLeft() - QPoint(reach, reach);
        m_origin = QPoint(qMax(m_origin.x(), m_bounds.x()), qMax(m_origin.y(), m_bounds.y()));
        const QPoint end(qMin(m_area.right() + reach, m_bounds.right()), qMin(m_area.bottom() + reach, m_bounds.bottom()));
        // only whole squares, so none is dimmed by what lies past the edge
        m_small = QSize(qMax(1, (end.x() - m_origin.x() + 1) / m_factor), qMax(1, (end.y() - m_origin.y() + 1) / m_factor));
    }

    QRect run()
    {
        cutCells();
        if (m_cells.empty()) return QRect();
        readPicture();
        for (Cell &cell : m_cells) cell.known = knownAround(cell);
        QRect changed;
        for (size_t i = 0; i < m_cells.size(); i++) {
            Cell *next = nullptr;
            for (Cell &cell : m_cells) {
                if (!cell.filled && (!next || cell.known > next->known)) next = &cell;
            }
            fill(*next);
            changed |= next->rect;
            const QRect nearby = next->rect.adjusted(-m_cellSize, -m_cellSize, m_cellSize, m_cellSize);
            for (Cell &cell : m_cells) {
                if (!cell.filled && cell.rect.intersects(nearby)) cell.known = knownAround(cell);
            }
        }
        return changed;
    }

private:
    size_t index(int x, int y) const { return size_t(y - m_area.y()) * m_area.width() + (x - m_area.x()); }
    State state(int x, int y) const { return m_area.contains(x, y) ? State(m_state[index(x, y)]) : Known; }
    int ring() const { return qMax(4, m_cellSize / 4); }
    QRect around(const QRect &rect) const { return rect.adjusted(-ring(), -ring(), ring(), ring()) & m_bounds; }

    void cutCells()
    {
        auto coveredPart = [this](const QRect &rect) {
            QRect part;
            for (int y = rect.top(); y <= rect.bottom(); y++) {
                const quint8 *row = m_state.data() + index(rect.left(), y);
                int first = -1, last = -1;
                for (int x = 0; x < rect.width(); x++) {
                    if (row[x] != Covered) continue;
                    if (first < 0) first = x;
                    last = x;
                }
                if (first >= 0) part |= QRect(rect.left() + first, y, last - first + 1, 1);
            }
            return part;
        };
        // one dab is one cell
        const int across = m_area.width() <= m_cellSize * 3 / 2 ? 1 : (m_area.width() + m_cellSize - 1) / m_cellSize;
        const int down = m_area.height() <= m_cellSize * 3 / 2 ? 1 : (m_area.height() + m_cellSize - 1) / m_cellSize;
        for (int j = 0; j < down; j++) {
            for (int i = 0; i < across; i++) {
                const QPoint from(m_area.x() + m_area.width() * i / across, m_area.y() + m_area.height() * j / down);
                const QPoint to(m_area.x() + m_area.width() * (i + 1) / across - 1, m_area.y() + m_area.height() * (j + 1) / down - 1);
                Cell cell;
                cell.rect = coveredPart(QRect(from, to));
                if (!cell.rect.isEmpty()) m_cells.push_back(cell);
            }
        }
    }

    void readPicture()
    {
        m_picture.reset(QRect(QPoint(), m_small), m_n);
        QVector<QRect> tiles;
        for (int y = 0; y < m_small.height(); y += 32) {
            for (int x = 0; x < m_small.width(); x += 32) tiles << (QRect(x, y, 32, 32) & m_picture.rect);
        }
        QtConcurrent::blockingMap(tiles, [this](const QRect &tile) { m_access.readSmall(tile, m_origin, m_factor, m_bounds, m_picture); });

        m_smallState.assign(size_t(m_small.width()) * m_small.height(), Known);
        updateSmallState(m_picture.rect);
        // how many covered squares lie up and left of each: any rectangle is asked about in four reads
        m_taken.assign(size_t(m_small.width() + 1) * (m_small.height() + 1), 0);
        for (int y = 0; y < m_small.height(); y++) {
            int row = 0;
            for (int x = 0; x < m_small.width(); x++) {
                row += smallState(x, y) != Known;
                m_taken[size_t(y + 1) * (m_small.width() + 1) + x + 1] = m_taken[size_t(y) * (m_small.width() + 1) + x + 1] + row;
            }
        }
    }

    quint8 &smallState(int x, int y) { return m_smallState[size_t(y) * m_small.width() + x]; }

    void updateSmallState(const QRect &small)
    {
        for (int y = small.top(); y <= small.bottom(); y++) {
            for (int x = small.left(); x <= small.right(); x++) {
                const QRect square = QRect(m_origin + QPoint(x, y) * m_factor, QSize(m_factor, m_factor)) & m_area;
                quint8 worst = Known;
                for (int sy = square.top(); sy <= square.bottom(); sy++) {
                    for (int sx = square.left(); sx <= square.right(); sx++) worst = qMax(worst, m_state[index(sx, sy)]);
                }
                smallState(x, y) = worst;
            }
        }
    }

    bool takenIn(const QRect &r) const
    {
        const int w = m_small.width() + 1;
        auto sum = [&](int x, int y) { return m_taken[size_t(y) * w + x]; };
        return sum(r.right() + 1, r.bottom() + 1) - sum(r.left(), r.bottom() + 1) - sum(r.right() + 1, r.top()) + sum(r.left(), r.top()) > 0;
    }

    QRect toSmall(const QRect &rect) const
    {
        const QPoint from = rect.topLeft() - m_origin, to = rect.bottomRight() - m_origin;
        return QRect(QPoint(from.x() / m_factor, from.y() / m_factor), QPoint(to.x() / m_factor, to.y() / m_factor)) & m_picture.rect;
    }

    float knownAround(const Cell &cell) const
    {
        const QRect rect = around(cell.rect);
        const int step = qMax(1, m_factor);
        int known = 0, all = 0;
        for (int y = rect.top(); y <= rect.bottom(); y += step) {
            for (int x = rect.left(); x <= rect.right(); x += step) {
                if (cell.rect.contains(x, y)) continue;
                all++;
                known += state(x, y) != Covered;
            }
        }
        return all ? float(known) / all : 0.f;
    }

    /// The offsets of the pieces that look most like \p cell belongs among them, in small pixels
    std::vector<Found> search(const Cell &cell)
    {
        const QRect target = toSmall(around(cell.rect)), inside = toSmall(cell.rect);
        std::vector<QPoint> edge, middle;
        for (int y = target.top(); y <= target.bottom(); y++) {
            for (int x = target.left(); x <= target.right(); x++) {
                if (smallState(x, y) != Covered) edge.emplace_back(x, y);
                else if (inside.contains(x, y) && (x + y) % 2 == 0) middle.emplace_back(x, y);
            }
        }
        if (edge.empty()) return {};

        const int n = m_n, stride = m_small.width();
        const float *picture = m_picture.data.data();
        std::vector<float> wanted(edge.size() * n);
        std::vector<int> edgeAt(edge.size()), middleAt(middle.size());
        std::vector<float> mean(n, 0.f);
        for (size_t i = 0; i < edge.size(); i++) {
            edgeAt[i] = (edge[i].y() * stride + edge[i].x()) * n;
            for (int c = 0; c < n; c++) mean[c] += wanted[i * n + c] = picture[edgeAt[i] + c];
        }
        for (size_t i = 0; i < middle.size(); i++) middleAt[i] = (middle[i].y() * stride + middle[i].x()) * n;
        // how much the surroundings vary: a piece far busier than that brings something in that wasn't there
        float busy = 0.f;
        for (float &m : mean) m /= edge.size();
        for (size_t i = 0; i < edge.size(); i++) {
            for (int c = 0; c < n; c++) busy += (wanted[i * n + c] - mean[c]) * (wanted[i * n + c] - mean[c]);
        }
        busy = busy / edge.size() * 1.5f + 1e-5f;

        const int reach = m_cellSize * 6 / m_factor;
        const int left = qMax(-reach, -target.left()), right = qMin(reach, m_small.width() - 1 - target.right());
        const int top = qMax(-reach, -target.top()), bottom = qMin(reach, m_small.height() - 1 - target.bottom());
        if (left > right || top > bottom) return {};
        QVector<int> rows(bottom - top + 1);
        std::iota(rows.begin(), rows.end(), top);
        std::vector<Found> best(rows.size());

        QtConcurrent::blockingMap(rows, [&](const int &dy) {
            std::vector<float> sum(n);
            Found &found = best[dy - top];
            for (int dx = left; dx <= right; dx++) {
                if (takenIn(target.translated(dx, dy))) continue;
                const float *moved = picture + (dy * stride + dx) * n;
                std::fill(sum.begin(), sum.end(), 0.f);
                float squares = 0.f;
                for (size_t i = 0; i < edgeAt.size(); i++) {
                    const float *a = wanted.data() + i * n, *b = moved + edgeAt[i];
                    for (int c = 0; c < n; c++) {
                        const float d = a[c] - b[c];
                        sum[c] += d;
                        squares += d * d;
                    }
                }
                float even = 0.f;
                for (int c = 0; c < n; c++) even += (sum[c] / edgeAt.size()) * (sum[c] / edgeAt.size());
                float score = qMax(0.f, squares / edgeAt.size() - even) + 0.2f * even;
                // of equals, the nearer
                score += 2e-5f * std::hypot(float(dx), float(dy)) / reach;
                if (score >= found.score) continue;
                if (!middleAt.empty()) {
                    std::fill(sum.begin(), sum.end(), 0.f);
                    squares = 0.f;
                    for (int at : middleAt) {
                        for (int c = 0; c < n; c++) {
                            sum[c] += moved[at + c];
                            squares += moved[at + c] * moved[at + c];
                        }
                    }
                    even = 0.f;
                    for (int c = 0; c < n; c++) even += (sum[c] / middleAt.size()) * (sum[c] / middleAt.size());
                    score += 0.5f * qMax(0.f, squares / middleAt.size() - even - busy);
                }
                if (score < found.score) found = {score, QPoint(dx, dy)};
            }
        });
        std::sort(best.begin(), best.end(), [](const Found &a, const Found &b) { return a.score < b.score; });
        std::vector<Found> few;
        for (const Found &found : best) {
            if (found.score == std::numeric_limits<float>::max() || few.size() == 6) break;
            few.push_back(found);
        }
        return few;
    }

    /// Whether \p rect can be taken from: inside the picture and nowhere covered
    bool free(const QRect &rect) const
    {
        if (!m_bounds.contains(rect)) return false;
        const QRect shared = rect & m_area;
        for (int y = shared.top(); y <= shared.bottom(); y++) {
            const quint8 *row = m_state.data() + index(shared.left(), y);
            if (std::any_of(row, row + shared.width(), [](quint8 s) { return s != Known; })) return false;
        }
        return true;
    }

    /// Settles which piece it is, to the pixel. False when there is none.
    bool settle(const Cell &cell, const Pixels &target, QPoint &offset)
    {
        struct Try {
            QPoint offset;
            float favor;
            Found best;
        };
        QVector<Try> tries;
        for (const Found &found : search(cell)) tries << Try{found.offset * m_factor, 1.f, {}};
        // going on with a neighbor's piece leaves no seam between the two
        for (const Cell &other : m_cells) {
            if (!other.hasOffset || !other.rect.adjusted(-2, -2, 2, 2).intersects(cell.rect)) continue;
            tries << Try{other.offset, 0.7f, {}};
        }
        const int step = qMax(1, m_factor / 2);
        std::vector<QPoint> samples;
        for (int y = target.rect.top(); y <= target.rect.bottom(); y += step) {
            for (int x = target.rect.left(); x <= target.rect.right(); x += step) {
                if (state(x, y) != Covered) samples.emplace_back(x, y);
            }
        }
        QtConcurrent::blockingMap(tries, [&](Try &attempt) {
            const int reach = attempt.favor < 1.f ? 0 : m_factor;
            const QRect room = target.rect.translated(attempt.offset).adjusted(-reach, -reach, reach, reach) & m_bounds;
            if (room.isEmpty()) return;
            Pixels source;
            m_access.read(room, source);
            auto look = [&](const QPoint &at) {
                const QRect from = target.rect.translated(at);
                if (!room.contains(from) || !free(from)) return;
                Unlike unlike(m_n);
                for (const QPoint &p : samples) unlike.add(target.at(p.x(), p.y()), source.at(p.x() + at.x(), p.y() + at.y()));
                const float score = unlike.value() * attempt.favor;
                if (score < attempt.best.score) attempt.best = {score, at};
            };
            // rough steps first, then the pixels around the best of them
            const int rough = qMax(1, reach / 4);
            for (int dy = -reach; dy <= reach; dy += rough) {
                for (int dx = -reach; dx <= reach; dx += rough) look(attempt.offset + QPoint(dx, dy));
            }
            if (rough == 1 || attempt.best.score == std::numeric_limits<float>::max()) return;
            const QPoint middle = attempt.best.offset;
            for (int dy = 1 - rough; dy < rough; dy++) {
                for (int dx = 1 - rough; dx < rough; dx++) look(middle + QPoint(dx, dy));
            }
        });
        Found best;
        for (const Try &attempt : qAsConst(tries)) {
            if (attempt.best.score < best.score) best = attempt.best;
        }
        offset = best.offset;
        return best.score < std::numeric_limits<float>::max();
    }

    void fill(Cell &cell)
    {
        const QRect rect = around(cell.rect);
        Pixels target, source;
        m_access.read(rect, target);
        cell.hasOffset = settle(cell, target, cell.offset);
        // with nothing to take from, the surroundings' colors run together
        if (cell.hasOffset) m_access.read(rect.translated(cell.offset), source);
        else source.reset(rect, m_n);
        source.rect = rect;

        std::vector<float> even(m_n, 0.f), difference(m_n);
        size_t count = 0;
        for (int y = rect.top(); y <= rect.bottom(); y++) {
            for (int x = rect.left(); x <= rect.right(); x++) {
                if (state(x, y) == Covered) continue;
                for (int c = 0; c < m_n; c++) even[c] += target.at(x, y)[c] - source.at(x, y)[c];
                count++;
            }
        }
        if (count) for (float &e : even) e /= count;
        Carry carry(rect, m_n, 4);
        for (int y = rect.top(); y <= rect.bottom(); y++) {
            for (int x = rect.left(); x <= rect.right(); x++) {
                if (state(x, y) == Covered) continue;
                float off = 0.f;
                for (int c = 0; c < m_n; c++) {
                    difference[c] = target.at(x, y)[c] - source.at(x, y)[c];
                    off += (difference[c] - even[c]) * (difference[c] - even[c]);
                }
                // a line that meets no line is no change of light: it would smear
                carry.add(x, y, difference, 0.1f / (1.f + off * (cell.hasOffset ? 400.f : 0.f)));
            }
        }
        carry.spread();

        const int overlap = qMin(ring(), 3 + m_cellSize / 24);
        std::vector<float> added(m_n);
        for (int y = rect.top(); y <= rect.bottom(); y++) {
            for (int x = rect.left(); x <= rect.right(); x++) {
                const State was = state(x, y);
                if (was == Known || (was == Covered && !cell.rect.contains(x, y))) continue;
                const int past = qMax(qMax(cell.rect.left() - x, x - cell.rect.right()), qMax(cell.rect.top() - y, y - cell.rect.bottom()));
                const float part = qBound(0.f, 1.f - float(qMax(0, past)) / overlap, 1.f) * m_cover[index(x, y)] / 255.f;
                if (part <= 0.f) continue;
                carry.at(x, y, added.data());
                float *to = target.at(x, y);
                const float *from = source.at(x, y);
                for (int c = 0; c < m_n; c++) to[c] += (from[c] + added[c] - to[c]) * part;
            }
        }
        const QRect written = rect & m_area;
        Pixels result;
        result.reset(written, m_n);
        for (int y = written.top(); y <= written.bottom(); y++) std::copy_n(target.at(written.left(), y), written.width() * m_n, result.at(written.left(), y));
        m_access.write(result);
        for (int y = cell.rect.top(); y <= cell.rect.bottom(); y++) {
            for (int x = cell.rect.left(); x <= cell.rect.right(); x++) {
                quint8 &s = m_state[index(x, y)];
                if (s == Covered) s = Filled;
            }
        }
        cell.filled = true;
        const QRect small = toSmall(written);
        m_access.readSmall(small, m_origin, m_factor, m_bounds, m_picture);
        updateSmallState(small);
    }

    Access m_access;
    int m_n;
    QRect m_bounds;
    QRect m_area;
    std::vector<quint8> m_cover;
    std::vector<quint8> m_state;
    int m_cellSize;
    int m_factor;
    QPoint m_origin;
    QSize m_small;
    Pixels m_picture;
    std::vector<quint8> m_smallState;
    std::vector<int> m_taken;
    std::vector<Cell> m_cells;
};
} // namespace

QPainterPath SkissaHeal::covered(const Point &a, const Point &b)
{
    QPainterPath path;
    // filled together, the overlap isn't cut out
    path.setFillRule(Qt::WindingFill);
    const qreal ra = a.width / 2, rb = b.width / 2;
    const QPointF way = b.at - a.at;
    const qreal length = std::hypot(way.x(), way.y());
    // one inside the other: the larger covers it
    if (length <= qAbs(ra - rb)) {
        const Point &larger = ra > rb ? a : b;
        path.addEllipse(larger.at, larger.width / 2, larger.width / 2);
        return path;
    }
    path.addEllipse(a.at, ra, ra);
    path.addEllipse(b.at, rb, rb);
    // between the lines that touch both circles, turned the way an ellipse is
    const QPointF u = way / length, n(-u.y(), u.x());
    const qreal lean = (ra - rb) / length, side = std::sqrt(1 - lean * lean);
    const QPointF left = u * lean - n * side, right = u * lean + n * side;
    path.addPolygon(QPolygonF({a.at + left * ra, b.at + left * rb, b.at + right * rb, a.at + right * ra, a.at + left * ra}));
    return path;
}

QRect SkissaHeal::heal(KisPaintDeviceSP device, const QVector<Point> &stroke, KisSelectionSP selection)
{
    if (!device || stroke.isEmpty()) return QRect();
    const QRect bounds = device->defaultBounds()->bounds();
    QRectF reach;
    qreal width = 1;
    for (const Point &point : stroke) {
        reach |= QRectF(point.at, QSizeF()).adjusted(-point.width / 2, -point.width / 2, point.width / 2, point.width / 2);
        width = qMax(width, point.width);
    }
    QRect area = reach.toAlignedRect().adjusted(-1, -1, 1, 1) & bounds;
    if (selection) area &= selection->selectedExactRect();
    if (area.isEmpty()) return QRect();

    QImage mask(area.size(), QImage::Format_Grayscale8);
    if (mask.isNull()) return QRect();
    mask.fill(0);
    {
        QPainter painter(&mask);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(-area.topLeft());
        for (int i = 0; i < stroke.size(); i++) painter.fillPath(covered(stroke[qMax(0, i - 1)], stroke[i]), Qt::white);
    }
    std::vector<quint8> cover(size_t(area.width()) * area.height());
    for (int y = 0; y < area.height(); y++) std::copy_n(mask.constScanLine(y), area.width(), cover.data() + size_t(y) * area.width());
    if (selection) {
        std::vector<quint8> selected(cover.size());
        selection->projection()->readBytes(selected.data(), area);
        for (size_t i = 0; i < cover.size(); i++) cover[i] = quint8(cover[i] * selected[i] / 255);
    }
    const QRect changed = Healer(device, bounds, area, std::move(cover), qBound(16, qRound(width * 1.5), 192)).run();
    if (!changed.isEmpty()) device->setDirty(area);
    return changed;
}
