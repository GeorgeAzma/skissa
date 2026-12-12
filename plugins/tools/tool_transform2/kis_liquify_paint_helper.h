/*
 *  SPDX-FileCopyrightText: 2014 Dmitry Kazakov <dimula73@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef __KIS_LIQUIFY_PAINT_HELPER_H
#define __KIS_LIQUIFY_PAINT_HELPER_H

#include <QPointF>
#include <QScopedPointer>
#include <QVector>
#include <kis_smoothing_options.h>

class KisLiquifyTransformWorker;
class KisCoordinatesConverter;
class KoPointerEvent;
class KisPaintInformation;
class KisLiquifyProperties;
class QPainterPath;
class KoCanvasResourceProvider;

class KisLiquifyPaintHelper
{
public:
    KisLiquifyPaintHelper(const KisCoordinatesConverter *converter);
    ~KisLiquifyPaintHelper();

    void configurePaintOp(const KisLiquifyProperties &_props,
                          KisLiquifyTransformWorker *worker);

    void startPaint(KoPointerEvent *event, const KoCanvasResourceProvider *manager);
    void continuePaint(KoPointerEvent *event);
    bool endPaint(KoPointerEvent *event);

    void hoverPaint(KoPointerEvent *event);

    /// Steadies the stroke as the brush tool steadies its own (KisStrokeSmoother); null for none
    void setSmoothing(KisSmoothingOptionsSP options);

    QPainterPath brushOutline(const KisLiquifyProperties &props);

private:
    /// Pushes along the line to each of \p points, the pen's other readings as \p input has them
    void paintTo(const QVector<QPointF> &points, const KisPaintInformation &input);

    struct Private;
    const QScopedPointer<Private> m_d;
};

#endif /* __KIS_LIQUIFY_PAINT_HELPER_H */
