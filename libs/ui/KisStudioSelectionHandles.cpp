/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioSelectionHandles.h"

#include <QPainterPath>
#include <QPointer>
#include <QTimer>

#include <cmath>

#include "KisStudioCanvasHandles.h"
#include "KisStudioSelectionAdjust.h"
#include "KisViewManager.h"
#include "canvas/kis_canvas2.h"
#include "kis_pixel_selection.h"
#include "kis_selection.h"
#include "kis_selection_manager.h"

namespace
{
/// The edge's points farthest right and farthest down, and the box around it, in image pixels
bool edgePoints(KisSelectionSP selection, QPointF *right, QPointF *bottom, QRectF *box)
{
    QList<QPolygonF> rings;
    if (selection->outlineCacheValid()) {
        const QPainterPath outline = selection->outlineCache();
        if (outline.elementCount() > 4000) {
            // its points as they are: a polygon for each of a million pieces would hold the window
            QPolygonF points;
            points.reserve(outline.elementCount());
            for (int i = 0; i < outline.elementCount(); i++) points << QPointF(outline.elementAt(i));
            rings << points;
        } else {
            rings = outline.toSubpathPolygons();
        }
    } else {
        for (const QPolygon &ring : selection->pixelSelection()->outline()) rings << QPolygonF(ring);
    }
    // the middle of the edge's rightmost and lowest runs, so on a box the grips sit mid side, apart from each other
    qreal maxX = -1e9, maxY = -1e9, minX = 1e9, minY = 1e9;
    for (const QPolygonF &ring : rings) {
        for (const QPointF &point : ring) {
            maxX = qMax(maxX, point.x());
            maxY = qMax(maxY, point.y());
            minX = qMin(minX, point.x());
            minY = qMin(minY, point.y());
        }
    }
    if (maxX < -1e8) return false;
    qreal top = 1e9, low = -1e9, left = 1e9, far = -1e9;
    for (const QPolygonF &ring : rings) {
        for (const QPointF &point : ring) {
            if (point.x() > maxX - 1) {
                top = qMin(top, point.y());
                low = qMax(low, point.y());
            }
            if (point.y() > maxY - 1) {
                left = qMin(left, point.x());
                far = qMax(far, point.x());
            }
        }
    }
    *right = QPointF(maxX, (top + low) / 2);
    *bottom = QPointF((left + far) / 2, maxY);
    *box = QRectF(QPointF(minX, minY), QPointF(maxX, maxY));
    return true;
}

class Grips : public QObject
{
public:
    QPointer<KisViewManager> viewManager;
    QPointer<KisStudioSelectionAdjust> adjust;
    QPointer<KisStudioCanvasHandles> handles;
    QPointF growFrom;
    QPointF softFrom;
    QRectF box;
    int grow {0};
    int soft {0};
    bool dragging {false};
    QTimer later;

    ~Grips() override
    {
        // the handles may outlive these grips: nothing of theirs calls back here once gone
        if (!handles) return;
        handles->ended = nullptr;
        handles->moved = nullptr;
        handles->released = nullptr;
        handles->end();
    }

    void show()
    {
        if (dragging || !viewManager) return;
        KisSelectionSP selection = viewManager->selection();
        QPointF right, bottom;
        QRectF around;
        if (!selection || !edgePoints(selection, &right, &bottom, &around)) {
            if (handles) handles->end();
            return;
        }
        if (!handles) {
            handles = KisStudioCanvasHandles::start(viewManager->canvasBase());
            if (!handles) return;
            QPointer<Grips> self(this);
            handles->ended = [this, self]() {
                if (!self) return;
                handles = nullptr;
                if (dragging && adjust) adjust->end();
                dragging = false;
            };
            handles->moved = [this, self](int index, const QPointF &at, Qt::KeyboardModifiers modifiers) {
                if (!self || !handles || !adjust) return;
                if (!dragging) {
                    dragging = true;
                    grow = 0;
                    soft = 0;
                    adjust->begin();
                }
                if (index == 2) {
                    // the corner sizes it from the corner across; Shift keeps its proportions
                    QSizeF scale(qMax(1.0, at.x() - box.left()) / qMax(1.0, box.width()), qMax(1.0, at.y() - box.top()) / qMax(1.0, box.height()));
                    if (modifiers & Qt::ShiftModifier) scale = QSizeF(1, 1) * std::sqrt(scale.width() * scale.height());
                    adjust->resize(scale, box.topLeft());
                    auto sized = [&](const QPointF &p) {
                        return QPointF(box.left() + (p.x() - box.left()) * scale.width(), box.top() + (p.y() - box.top()) * scale.height());
                    };
                    handles->setHandles({{sized(growFrom), QColor(Qt::white)}, {sized(softFrom), QColor(), true}, {sized(box.bottomRight()), QColor()}});
                    return;
                }
                // across the edge where the grip is: out grows, in shrinks; down softens
                if (index == 0) grow = qRound(at.x() - growFrom.x());
                else soft = qMax(0, qRound(at.y() - softFrom.y()));
                adjust->set(grow, soft);
                handles->setHandles({{index == 0 ? QPointF(growFrom.x() + grow, growFrom.y()) : growFrom, QColor(Qt::white)},
                                     {index == 1 ? QPointF(softFrom.x(), softFrom.y() + soft) : softFrom, QColor(), true},
                                     {box.bottomRight(), QColor()}});
            };
            handles->released = [this, self](int) {
                if (!self || !adjust) return;
                adjust->end();
                dragging = false;
                later.start();
            };
        }
        growFrom = right;
        softFrom = bottom;
        box = around;
        handles->setHandles({{growFrom, QColor(Qt::white)}, {softFrom, QColor(), true}, {box.bottomRight(), QColor()}});
    }
};
}

void KisStudioSelectionHandles::attach(QObject *owner, KisViewManager *viewManager, KisStudioSelectionAdjust *adjust)
{
    if (!owner || !viewManager || !adjust) return;
    auto *grips = new Grips;
    grips->viewManager = viewManager;
    grips->adjust = adjust;
    grips->later.setSingleShot(true);
    grips->later.setInterval(0);
    QObject::connect(&grips->later, &QTimer::timeout, grips, [grips]() { grips->show(); });
    // a selection made, changed or gone: the grips go to its edge, after the change has settled
    QObject::connect(viewManager->selectionManager(), &KisSelectionManager::currentSelectionChanged, grips, [grips]() { grips->later.start(); });
    QObject::connect(owner, &QObject::destroyed, grips, [grips]() {
        if (grips->handles) grips->handles->end();
        grips->deleteLater();
    });
    grips->later.start();
}
