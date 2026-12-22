/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISTRANSFORMBENTBOX_H
#define KISTRANSFORMBENTBOX_H

#include <QPointF>
#include <QRectF>
#include <QTransform>

#include <KisBezierTransformMesh.h>

class QPainter;

/**
 * The transform box with bent edges: Krita's mesh transform of a single patch, whose four edges are curves between the
 * box's corners. Edges are numbered from the top one clockwise.
 */
namespace KisTransformBentBox
{
/// The box of \p source as \p transform (affine) places it, its edges still straight
KisBezierTransformMesh make(const QRectF &source, const QTransform &transform);

/// The edge within \p reach of \p pos, or -1; \p param is where along it (0 to 1, from its left or top end)
int edgeAt(const KisBezierTransformMesh &box, const QPointF &pos, qreal reach, qreal *param = nullptr);

/// Bends \p edge so that the point of it at \p param moves by \p offset; its corners stay
void bend(KisBezierTransformMesh *box, int edge, qreal param, const QPointF &offset);

/// Draws the box as the transform tool draws its straight one: a light line over a soft dark one, with round corners
void paint(QPainter &gc, const KisBezierTransformMesh &box, const QTransform &imageToFlake, bool corners);
}

#endif // KISTRANSFORMBENTBOX_H
