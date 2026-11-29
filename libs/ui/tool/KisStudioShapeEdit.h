/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOSHAPEEDIT_H
#define KISSTUDIOSHAPEEDIT_H

#include <QObject>
#include <QPointer>
#include <QPointF>
#include <QVector>

#include <kis_paint_information.h>
#include <kis_types.h>

#include "KisRedoLast.h"

class KisCanvas2;
class KisStudioCanvasHandles;
class KisToolFreehandHelper;

/**
 * A stroke snapped to a line or an arc stays editable until the next stroke: handles on its ends and its middle,
 * the middle bending it into the circle's arc through all three (a line when they are in a row), painted again
 * live as they move, as one step with the stroke (`KisRedoLast`). The pen's pressure along the way is kept.
 */
class KisStudioShapeEdit : public QObject
{
public:
    explicit KisStudioShapeEdit(QObject *parent = nullptr);
    ~KisStudioShapeEdit() override;

    /// \p helper painted the stroke again as \p points, a line or an arc, on \p node of \p image
    void snapped(KisToolFreehandHelper *helper, KisCanvas2 *canvas, const QVector<KisPaintInformation> &points, KisImageSP image, KisNodeSP node);
    /// The pen lifted: the handles show
    void strokeEnded();
    /// Ends editing (another stroke, the tool put away)
    void forget();

private:
    QVector<KisPaintInformation> pointsNow() const;

    QPointer<KisToolFreehandHelper> m_helper;
    QPointer<KisCanvas2> m_canvas;
    KisImageWSP m_image;
    KisNodeWSP m_node;
    /// The shape as first painted, carrying the pen along its way
    QVector<KisPaintInformation> m_infos;
    QPointF m_start;
    QPointF m_end;
    QPointF m_middle;
    bool m_armed {false};
    KisRedoLast m_redo;
    QPointer<KisStudioCanvasHandles> m_handles;
};

#endif // KISSTUDIOSHAPEEDIT_H
