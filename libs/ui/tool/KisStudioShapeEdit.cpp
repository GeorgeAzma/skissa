/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioShapeEdit.h"

#include <QLineF>
#include <QtMath>

#include <kundo2magicstring.h>

#include "KisStudioCanvasHandles.h"
#include "canvas/kis_canvas2.h"
#include "kis_image.h"
#include "kis_node.h"
#include "kis_tool_freehand_helper.h"

KisStudioShapeEdit::KisStudioShapeEdit(QObject *parent)
    : QObject(parent)
{
}

KisStudioShapeEdit::~KisStudioShapeEdit()
{
    forget();
}

void KisStudioShapeEdit::snapped(KisToolFreehandHelper *helper, KisCanvas2 *canvas, const QVector<KisPaintInformation> &points,
                                 KisImageSP image, KisNodeSP node)
{
    forget();
    if (!helper || !canvas || points.size() < 2) return;
    m_helper = helper;
    m_canvas = canvas;
    m_image = image;
    m_node = node;
    m_infos = points;
    m_start = points.first().pos();
    m_end = points.last().pos();
    m_middle = points[points.size() / 2].pos();
    m_armed = true;
    m_redo.made(canvas, kundo2_noi18n(m_helper->transactionText()), [this]() {
        KisImageSP image = m_image.toStrongRef();
        KisNodeSP node = m_node.toStrongRef();
        if (image && node && m_helper) m_helper->paintPoints(pointsNow(), image, node);
    });
}

void KisStudioShapeEdit::strokeEnded()
{
    if (!m_armed || !m_canvas) return;
    m_armed = false;
    m_handles = KisStudioCanvasHandles::start(m_canvas);
    auto handlesNow = [this]() {
        KisStudioCanvasHandles::Handle start;
        start.at = m_start;
        start.fill = Qt::white;
        KisStudioCanvasHandles::Handle middle;
        middle.at = m_middle;
        KisStudioCanvasHandles::Handle end;
        end.at = m_end;
        end.fill = Qt::white;
        return QVector<KisStudioCanvasHandles::Handle>{start, middle, end};
    };
    m_handles->setHandles(handlesNow());
    m_handles->moved = [this, handlesNow](int index, const QPointF &at, Qt::KeyboardModifiers) {
        const QPointF chordMiddle = (m_start + m_end) / 2;
        // the bend is kept as the middle's offset from the chord, so moving an end keeps the curve's shape
        const QPointF bend = m_middle - chordMiddle;
        if (index == 0) m_start = at;
        if (index == 2) m_end = at;
        if (index == 1) {
            m_middle = at;
        } else {
            m_middle = (m_start + m_end) / 2 + bend;
        }
        if (m_handles) m_handles->setHandles(handlesNow());
        m_redo.settingChanged();
    };
    m_handles->alive = [this]() { return m_redo.isLive(); };
    m_handles->ended = [this]() { m_redo.forget(); };
}

void KisStudioShapeEdit::forget()
{
    m_armed = false;
    if (m_handles) {
        m_handles->ended = {};
        m_handles->end();
    }
    m_handles = nullptr;
    m_redo.forget();
}

QVector<KisPaintInformation> KisStudioShapeEdit::pointsNow() const
{
    const QPointF a = m_start;
    const QPointF b = m_middle;
    const QPointF c = m_end;
    const qreal chord = QLineF(a, c).length();
    const qreal cross = (b.x() - a.x()) * (c.y() - a.y()) - (b.y() - a.y()) * (c.x() - a.x());
    // the middle's distance from the chord: under half a pixel it is a line
    const bool straight = chord < 1e-6 || std::abs(cross) / chord < 0.5;

    QPointF center;
    qreal radius = 0;
    qreal from = 0;
    qreal sweep = 0;
    qreal length = chord;
    if (!straight) {
        const qreal d = 2 * (a.x() * (b.y() - c.y()) + b.x() * (c.y() - a.y()) + c.x() * (a.y() - b.y()));
        const qreal a2 = a.x() * a.x() + a.y() * a.y();
        const qreal b2 = b.x() * b.x() + b.y() * b.y();
        const qreal c2 = c.x() * c.x() + c.y() * c.y();
        center = QPointF((a2 * (b.y() - c.y()) + b2 * (c.y() - a.y()) + c2 * (a.y() - b.y())) / d,
                         (a2 * (c.x() - b.x()) + b2 * (a.x() - c.x()) + c2 * (b.x() - a.x())) / d);
        radius = QLineF(center, a).length();
        auto angleOf = [center](const QPointF &p) { return std::atan2(p.y() - center.y(), p.x() - center.x()); };
        from = angleOf(a);
        const qreal toEnd = std::fmod(angleOf(c) - from + 4 * M_PI, 2 * M_PI);
        const qreal toMiddle = std::fmod(angleOf(b) - from + 4 * M_PI, 2 * M_PI);
        // the way round that passes the middle
        sweep = toMiddle < toEnd ? toEnd : toEnd - 2 * M_PI;
        length = std::abs(sweep) * radius;
    }

    const int count = qBound(16, int(length / 1.5), 4000);
    QVector<KisPaintInformation> points;
    points.reserve(count + 1);
    for (int i = 0; i <= count; i++) {
        const qreal t = qreal(i) / count;
        const QPointF at = straight ? a + (c - a) * t
                                    : center + radius * QPointF(std::cos(from + sweep * t), std::sin(from + sweep * t));
        // the pen as it was at the same share of the first shape's way
        const qreal place = t * (m_infos.size() - 1);
        const int k = qBound(0, int(place), m_infos.size() - 2);
        points << KisPaintInformation::mix(at, place - k, m_infos[k], m_infos[k + 1]);
    }
    return points;
}
