/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisTransformBentBox.h"

#include <tuple>

#include <QPainter>
#include <QPainterPath>

#include <KisBezierUtils.h>

namespace
{
/// The curve of an edge, as pointers into the mesh
struct Edge {
    QPointF *p0;
    QPointF *p1;
    QPointF *p2;
    QPointF *p3;
};

Edge edgeOf(KisBezierTransformMesh &box, int edge)
{
    if (edge == 0 || edge == 2) {
        const int row = edge == 0 ? 0 : 1;
        auto &left = box.node(0, row);
        auto &right = box.node(1, row);
        return {&left.node, &left.rightControl, &right.leftControl, &right.node};
    }
    const int column = edge == 1 ? 1 : 0;
    auto &top = box.node(column, 0);
    auto &bottom = box.node(column, 1);
    return {&top.node, &top.bottomControl, &bottom.topControl, &bottom.node};
}
}

KisBezierTransformMesh KisTransformBentBox::make(const QRectF &source, const QTransform &transform)
{
    KisBezierTransformMesh box(source);
    // the curve's handles at its thirds: a point moves along the edge as evenly as on the straight box
    for (int edge = 0; edge < 4; edge++) {
        const Edge e = edgeOf(box, edge);
        *e.p1 = *e.p0 + (*e.p3 - *e.p0) / 3.0;
        *e.p2 = *e.p3 - (*e.p3 - *e.p0) / 3.0;
    }
    box.transform(transform);
    return box;
}

int KisTransformBentBox::edgeAt(const KisBezierTransformMesh &box, const QPointF &pos, qreal reach, qreal *param)
{
    KisBezierTransformMesh copy = box;
    int nearest = -1;
    for (int edge = 0; edge < 4; edge++) {
        const Edge e = edgeOf(copy, edge);
        qreal distance = 0;
        const qreal at = KisBezierUtils::nearestPoint({*e.p0, *e.p1, *e.p2, *e.p3}, pos, &distance);
        if (distance >= reach) continue;
        reach = distance;
        nearest = edge;
        if (param) *param = at;
    }
    return nearest;
}

void KisTransformBentBox::bend(KisBezierTransformMesh *box, int edge, qreal param, const QPointF &offset)
{
    const Edge e = edgeOf(*box, edge);
    // held near a corner, which stays, the curve would have to swing far out to follow
    QPointF first;
    QPointF second;
    std::tie(first, second) = KisBezierUtils::offsetSegment(qBound(0.2, param, 0.8), offset);
    *e.p1 += first;
    *e.p2 += second;
}

void KisTransformBentBox::paint(QPainter &gc, const KisBezierTransformMesh &box, const QTransform &imageToFlake, bool corners)
{
    KisBezierTransformMesh onScreen = box;
    onScreen.transform(imageToFlake * gc.transform());

    gc.save();
    gc.resetTransform();
    gc.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath path;
    for (int edge = 0; edge < 4; edge++) {
        const Edge e = edgeOf(onScreen, edge);
        path.moveTo(*e.p0);
        path.cubicTo(*e.p1, *e.p2, *e.p3);
    }
    const QColor shade(0, 0, 0, 90);
    const QColor light(255, 255, 255, 235);
    gc.setBrush(Qt::NoBrush);
    gc.setPen(QPen(shade, 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    gc.drawPath(path);
    gc.setPen(QPen(light, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    gc.drawPath(path);
    for (int i = 0; i < 4 && corners; i++) {
        const QPointF at = onScreen.node(i % 2, i / 2).node;
        gc.setPen(QPen(shade, 3));
        gc.setBrush(Qt::NoBrush);
        gc.drawEllipse(at, 4.5, 4.5);
        gc.setPen(QPen(QColor(60, 60, 60, 200), 1));
        gc.setBrush(light);
        gc.drawEllipse(at, 4.5, 4.5);
    }
    gc.restore();
}
