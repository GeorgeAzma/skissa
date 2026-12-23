/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisSelectionGestures.h"

#include <QPainter>
#include <QImage>
#include <QColor>
#include <QPainterPath>
#include <QPolygon>
#include <QRectF>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <vector>

#include <KoColor.h>
#include <KoColorSpace.h>
#include <kis_config.h>
#include <kis_paint_device.h>
#include <kis_painter.h>
#include <kis_pixel_selection.h>
#include <kis_random_accessor_ng.h>

namespace
{
/// The least a rough shape shares with the clean one, of the area the two cover together
constexpr qreal fitShare = 0.86;
/// The least lightness step, 0 to 1, that counts as an edge
constexpr qreal leastEdge = 0.06;
/// What a step sideways costs the outline from one point to the next, against an edge's lightness step
constexpr float sidestep = 0.04f;

/// How light a picture is at a point, 0 to 1
class Lightness
{
public:
    explicit Lightness(KisPaintDeviceSP picture)
        : m_pixels(picture->createRandomConstAccessorNG())
        , m_space(picture->colorSpace())
    {
    }

    qreal operator()(const QPointF &p) const
    {
        m_pixels->moveTo(qFloor(p.x()), qFloor(p.y()));
        QColor color;
        m_space->toQColor(m_pixels->oldRawData(), &color);
        // see-through counts as its own lightness, so a drawing on clear paper has edges too
        return (0.2126 * color.redF() + 0.7152 * color.greenF() + 0.0722 * color.blueF()) * color.alphaF() + (1 - color.alphaF());
    }

private:
    mutable KisRandomConstAccessorSP m_pixels;
    const KoColorSpace *m_space;
};

/// Points along the closed line \p outline, about \p apart from each other
QVector<QPointF> evenly(const QPolygon &outline, qreal apart)
{
    QVector<QPointF> points;
    qreal left = 0;
    for (int i = 0; i < outline.size(); i++) {
        const QPointF a = outline[i], b = outline[(i + 1) % outline.size()];
        const qreal length = std::hypot(b.x() - a.x(), b.y() - a.y());
        for (; left < length; left += apart) points << a + (b - a) * (left / length);
        left -= length;
    }
    return points;
}
} // namespace

bool KisSelectionGestures::followsEdges()
{
    return KisConfig(true).readEntry<bool>("StudioSelectFollowEdges", false);
}

void KisSelectionGestures::setFollowsEdges(bool on)
{
    KisConfig(false).writeEntry("StudioSelectFollowEdges", on);
}

bool KisSelectionGestures::takesEverywhere()
{
    return KisConfig(true).readEntry<bool>("StudioSelectEverywhere", false);
}

void KisSelectionGestures::setTakesEverywhere(bool on)
{
    KisConfig(false).writeEntry("StudioSelectEverywhere", on);
}

QVector<QPointF> KisSelectionGestures::cleanShape(const QVector<QPointF> &points)
{
    if (points.size() < 8) return {};
    QRectF box(points.first(), QSizeF());
    for (const QPointF &p : points) box |= QRectF(p, QSizeF(0.0001, 0.0001));
    const qreal shorter = qMin(box.width(), box.height());
    if (shorter < 4) return {};
    // only a loop: a line that ends near where it began
    if (QLineF(points.first(), points.last()).length() > 0.3 * qMax(box.width(), box.height())) return {};

    // by area, not by how near the line runs: a circle's line is never far from the box around it
    constexpr int side = 96;
    auto drawn = [](auto draw) {
        QImage mask(side, side, QImage::Format_Grayscale8);
        mask.fill(0);
        QPainter painter(&mask);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::white);
        draw(painter);
        return mask;
    };
    QPolygonF loop;
    for (const QPointF &p : points) loop << QPointF((p.x() - box.left()) / box.width() * side, (p.y() - box.top()) / box.height() * side);
    const QImage rough = drawn([&](QPainter &painter) { painter.drawPolygon(loop, Qt::WindingFill); });
    const QImage round = drawn([](QPainter &painter) { painter.drawEllipse(QRectF(0, 0, side, side)); });
    int inLoop = 0, inEllipse = 0, inBoth = 0;
    for (int y = 0; y < side; y++) {
        const uchar *l = rough.constScanLine(y);
        const uchar *e = round.constScanLine(y);
        for (int x = 0; x < side; x++) {
            inLoop += l[x] > 0;
            inEllipse += e[x] > 0;
            inBoth += l[x] > 0 && e[x] > 0;
        }
    }
    const qreal asBox = inLoop / qreal(side * side);
    const qreal asEllipse = inBoth / qreal(qMax(1, inLoop + inEllipse - inBoth));
    if (qMax(asBox, asEllipse) < fitShare) return {};

    if (asBox >= asEllipse) return {box.topLeft(), box.topRight(), box.bottomRight(), box.bottomLeft()};
    QVector<QPointF> shape;
    const QPointF center = box.center();
    const qreal a = box.width() / 2;
    const qreal b = box.height() / 2;
    // nearly round is meant round
    qreal rx = a;
    qreal ry = b;
    if (qAbs(a - b) < 0.12 * qMax(a, b)) rx = ry = (a + b) / 2;
    const int steps = qBound(32, int(2 * M_PI * qMax(rx, ry) / 4), 256);
    for (int i = 0; i < steps; i++) {
        const qreal t = 2 * M_PI * i / steps;
        shape.append(center + QPointF(rx * std::cos(t), ry * std::sin(t)));
    }
    return shape;
}

QPointF KisSelectionGestures::onEdge(KisPaintDeviceSP picture, const QPointF &from, const QPointF &to, qreal band)
{
    const QPointF along = to - from;
    const qreal length = std::hypot(along.x(), along.y());
    if (!picture || length < 0.5 || band < 1) return to;
    const QPointF across(-along.y() / length, along.x() / length);
    const Lightness lightness(picture);
    QPointF best = to;
    qreal bestScore = leastEdge;
    for (qreal s = -band; s <= band; s += 1.0) {
        const QPointF p = to + across * s;
        const qreal step = qAbs(lightness(p + across) - lightness(p - across)) / 2;
        // a nearer edge wins over a slightly stronger far one
        const qreal score = step * (1.0 - 0.3 * qAbs(s) / band);
        if (score > bestScore) {
            bestScore = score;
            best = p;
        }
    }
    return best;
}

KisPixelSelectionSP KisSelectionGestures::snapped(KisPixelSelectionSP drawn, KisPaintDeviceSP picture, qreal band)
{
    if (!drawn || !picture) return nullptr;
    const int reach = qBound(2, qRound(band), 64);
    const int across = 2 * reach + 1;
    const Lightness lightness(picture);
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    for (const QPolygon &outline : drawn->outline()) {
        const QVector<QPointF> line = evenly(outline, 2.0);
        const int count = line.size();
        if (count < 8) continue;
        // the way out of the line at each point, over enough of it that the pixels' stairs don't show
        const int span = qMin(4, count / 4);
        QVector<QPointF> out(count);
        std::vector<float> edge(size_t(count) * across);
        for (int i = 0; i < count; i++) {
            const QPointF along = line[(i + span) % count] - line[(i - span + count) % count];
            const qreal length = std::hypot(along.x(), along.y());
            if (length > 0) out[i] = QPointF(-along.y(), along.x()) / length;
            for (int k = 0; k < across; k++) {
                const QPointF p = line[i] + out[i] * (k - reach);
                const qreal step = qAbs(lightness(p + out[i]) - lightness(p - out[i])) / 2;
                // a nearer edge wins over a slightly stronger far one, and with no edge the line stays
                const qreal away = qAbs(k - reach) / qreal(reach);
                edge[size_t(i) * across + k] = float((step > leastEdge ? step * (1.0 - 0.3 * away) : 0) - 0.01 * away);
            }
        }
        // the one line along all of it with the most edge under it and the fewest sidesteps, found twice around so that
        // it closes: each point's best comes from the best of the three beside it a point earlier
        const int laps = 2 * count;
        std::vector<qint8> from(size_t(laps) * across, 0);
        std::vector<float> best(size_t(across), 0), next(size_t(across), 0);
        for (int i = 0; i < laps; i++) {
            for (int k = 0; k < across; k++) {
                float most = best[size_t(k)];
                for (const int d : {-1, 1}) {
                    if (k + d < 0 || k + d >= across || best[size_t(k + d)] - sidestep <= most) continue;
                    most = best[size_t(k + d)] - sidestep;
                    from[size_t(i) * across + k] = qint8(d);
                }
                next[size_t(k)] = most + edge[size_t(i % count) * across + k];
            }
            best.swap(next);
        }
        int k = int(std::max_element(best.begin(), best.end()) - best.begin());
        QVector<QPointF> moved(count);
        for (int i = laps - 1; i >= count / 2; i--) {
            // the middle lap: both its ends have the line's other side beside them
            if (i < count / 2 + count) moved[i % count] = line[i % count] + out[i % count] * (k - reach);
            k += from[size_t(i) * across + k];
        }
        path.addPolygon(QPolygonF(moved));
        path.closeSubpath();
    }
    if (path.isEmpty()) return nullptr;
    KisPixelSelectionSP result = new KisPixelSelection();
    KisPainter painter(result);
    painter.setPaintColor(KoColor(Qt::white, result->colorSpace()));
    painter.setAntiAliasPolygonFill(true);
    painter.setFillStyle(KisPainter::FillStyleForegroundColor);
    painter.setStrokeStyle(KisPainter::StrokeStyleNone);
    painter.paintPainterPath(path);
    painter.end();
    result->invalidateOutlineCache();
    return result;
}
