/*
 *  SPDX-FileCopyrightText: 2017 Eugene Ingerman
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "kis_tool_smart_patch.h"

#include <QCoreApplication>
#include <QPainterPath>
#include <QPointer>

#include <cmath>
#include <functional>

#include <klocalizedstring.h>
#include <KisViewManager.h>
#include "kis_canvas2.h"
#include "kis_cursor.h"
#include "kis_coordinates_converter.h"
#include "kis_painter.h"
#include "kis_paintop_preset.h"
#include "kis_paintop_settings.h"

#include "commands_new/kis_transaction_based_command.h"
#include "kis_transaction.h"
#include "kis_stroke_strategy_undo_command_based.h"

#include "kis_paint_layer.h"
#include "kis_algebra_2d.h"
#include "kis_resources_snapshot.h"

#include "SkissaHeal.h"

namespace
{
class HealCommand : public KisTransactionBasedCommand
{
public:
    HealCommand(KisPaintDeviceSP device, const QPolygonF &stroke, qreal width, KisSelectionSP selection)
        : m_device(device), m_stroke(stroke), m_width(width), m_selection(selection) {}

    KUndo2Command *paint() override
    {
        KisTransaction transaction(m_device);
        SkissaHeal::heal(m_device, m_stroke, m_width, m_selection);
        return transaction.endAndTake();
    }

private:
    KisPaintDeviceSP m_device;
    QPolygonF m_stroke;
    qreal m_width;
    KisSelectionSP m_selection;
};

/// Tells when what came before it in the stroke is done
class HealedCommand : public KUndo2Command
{
public:
    explicit HealedCommand(std::function<void()> done) : m_done(std::move(done)) {}
    void redo() override { m_done(); }

private:
    std::function<void()> m_done;
};
}

struct KisToolSmartPatch::Private {
    /// What the pen covered, in image pixels
    struct Stroke {
        QPolygonF points;
        qreal width;
    };
    /// Lifted strokes stay marked until they are healed, the oldest first
    QVector<Stroke> healing;
    Stroke stroke;
    qreal diameter = 50.;
    QRectF oldOutlineRect;
    QPainterPath brushOutline;

    static QRectF rectOf(const QPolygonF &points, qreal width)
    {
        const qreal around = 0.5 * width + 2;
        return points.boundingRect().adjusted(-around, -around, around, around);
    }
};


KisToolSmartPatch::KisToolSmartPatch(KoCanvasBase * canvas)
    : KisToolPaint(canvas, KisCursor::blankCursor()),
      m_d(new Private)
{
    setSupportOutline(true);
    setObjectName("tool_SmartPatch");
}

KisToolSmartPatch::~KisToolSmartPatch()
{
}

void KisToolSmartPatch::activate(const QSet<KoShape*> &shapes)
{
    KisToolPaint::activate(shapes);
}

void KisToolSmartPatch::deactivate()
{
    m_d->stroke.points.clear();
    KisToolPaint::deactivate();
}

void KisToolSmartPatch::resetCursorStyle()
{
    KisToolPaint::resetCursorStyle();
}

void KisToolSmartPatch::activatePrimaryAction()
{
    setOutlineVisible(true);
    KisToolPaint::activatePrimaryAction();
}

void KisToolSmartPatch::deactivatePrimaryAction()
{
    setOutlineVisible(false);
    KisToolPaint::deactivatePrimaryAction();
}

void KisToolSmartPatch::addPoint(KoPointerEvent *event)
{
    const QPointF at = currentImage()->documentToPixel(event->point);
    QPolygonF &points = m_d->stroke.points;
    if (!points.isEmpty() && QLineF(points.last(), at).length() < qMax(1.0, m_d->stroke.width / 16)) return;
    points << at;
    canvas()->updateCanvas(currentImage()->pixelToDocument(Private::rectOf(points.mid(points.size() - 2), m_d->stroke.width)));
}

void KisToolSmartPatch::beginPrimaryAction(KoPointerEvent *event)
{
    //we can only apply inpaint operation to paint layer
    if ( currentNode().isNull() || !currentNode()->inherits("KisPaintLayer") || nodePaintAbility()!=NodePaintAbility::PAINT ) {
        KisCanvas2 * kiscanvas = static_cast<KisCanvas2*>(canvas());
        kiscanvas->viewManager()->
                showFloatingMessage(
                    i18n("Select a paint layer to use this tool"),
                    QIcon(), 2000, KisFloatingMessage::Medium, Qt::AlignCenter);
        event->ignore();
        return;
    }

    m_d->stroke = {QPolygonF(), m_d->diameter};
    addPoint(event);
    setMode(KisTool::PAINT_MODE);
    KisToolPaint::beginPrimaryAction(event);
}

void KisToolSmartPatch::continuePrimaryAction(KoPointerEvent *event)
{
    CHECK_MODE_SANITY_OR_RETURN(KisTool::PAINT_MODE);
    addPoint(event);
    KisToolPaint::continuePrimaryAction(event);
}

void KisToolSmartPatch::endPrimaryAction(KoPointerEvent *event)
{
    CHECK_MODE_SANITY_OR_RETURN(KisTool::PAINT_MODE);
    addPoint(event);
    KisToolPaint::endPrimaryAction(event);
    setMode(KisTool::HOVER_MODE);

    KisImageSP image = this->image();
    KisNodeSP node = currentNode();
    const Private::Stroke stroke = m_d->stroke;
    m_d->stroke.points.clear();
    if (!image || !node || !node->paintDevice() || stroke.points.isEmpty()) return;
    m_d->healing << stroke;

    KisResourcesSnapshotSP resources = new KisResourcesSnapshot(image, node, canvas()->resourceManager());
    KisStrokeId id = image->startStroke(new KisStrokeStrategyUndoCommandBased(kundo2_i18n("Heal"), false, image.data()));
    image->addJob(id, new KisStrokeStrategyUndoCommandBased::Data(
                          KUndo2CommandSP(new HealCommand(node->paintDevice(), stroke.points, stroke.width, resources->activeSelection())),
                          false, KisStrokeJobData::SEQUENTIAL, KisStrokeJobData::EXCLUSIVE));
    // the mark goes when the picture under it is whole
    QPointer<KisToolSmartPatch> tool(this);
    image->addJob(id, new KisStrokeStrategyUndoCommandBased::Data(
                          KUndo2CommandSP(new HealedCommand([tool]() {
                              QMetaObject::invokeMethod(qApp, [tool]() { if (tool) tool->healed(); }, Qt::QueuedConnection);
                          })), false, KisStrokeJobData::SEQUENTIAL, KisStrokeJobData::NORMAL, false));
    image->endStroke(id);
}

void KisToolSmartPatch::healed()
{
    if (m_d->healing.isEmpty()) return;
    const Private::Stroke stroke = m_d->healing.takeFirst();
    if (canvas() && currentImage()) canvas()->updateCanvas(currentImage()->pixelToDocument(Private::rectOf(stroke.points, stroke.width)));
}

QPainterPath KisToolSmartPatch::brushOutline( void )
{
    const qreal diameter = m_d->diameter;
    QPainterPath outline;
    outline.addEllipse(QPointF(0,0), -0.5 * diameter, -0.5 * diameter );
    return outline;
}

QPainterPath KisToolSmartPatch::getBrushOutlinePath(const QPointF &documentPos,
                                          const KoPointerEvent *event)
{
    Q_UNUSED(event);

    QPointF imagePos = currentImage()->documentToPixel(documentPos);
    QPainterPath path = brushOutline();

    KisCanvas2 *canvas2 = dynamic_cast<KisCanvas2 *>(canvas());
    KIS_SAFE_ASSERT_RECOVER_RETURN_VALUE(canvas2, QPainterPath());
    const KisCoordinatesConverter *converter = canvas2->coordinatesConverter();

    return path.translated(KisAlgebra2D::alignForZoom(imagePos, converter->effectivePhysicalZoom()));
}

void KisToolSmartPatch::requestUpdateOutline(const QPointF &outlineDocPoint, const KoPointerEvent *event)
{
    static QPointF lastDocPoint = QPointF(0,0);
    if( event )
        lastDocPoint=outlineDocPoint;

    m_d->diameter = currentPaintOpPreset()->settings()->paintOpSize();
    m_d->brushOutline = getBrushOutlinePath(lastDocPoint, event);

    QRectF outlinePixelRect = m_d->brushOutline.boundingRect();
    QRectF outlineDocRect = currentImage()->pixelToDocument(outlinePixelRect);

    // This adjusted call is needed as we paint with a 3 pixel wide brush and the pen is outside the bounds of the path
    // Pen uses view coordinates so we have to zoom the document value to match 2 pixel in view coordinates
    // See BUG 275829
    qreal zoomX;
    qreal zoomY;
    canvas()->viewConverter()->zoom(&zoomX, &zoomY);
    qreal xoffset = 2.0/zoomX;
    qreal yoffset = 2.0/zoomY;

    if (!outlineDocRect.isEmpty()) {
        outlineDocRect.adjust(-xoffset,-yoffset,xoffset,yoffset);
    }

    if (!m_d->oldOutlineRect.isEmpty()) {
        canvas()->updateCanvas(m_d->oldOutlineRect);
    }

    if (!outlineDocRect.isEmpty()) {
        canvas()->updateCanvas(outlineDocRect);
    }

    m_d->oldOutlineRect = outlineDocRect;
}

void KisToolSmartPatch::paint(QPainter &painter, const KoViewConverter &converter)
{
    Q_UNUSED(converter);

    painter.save();
    QPainterPath path = pixelToView(m_d->brushOutline);
    paintToolOutline(&painter, path);
    painter.restore();

    // one path for the whole stroke: where it crosses itself it is no darker
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    auto mark = [&](const Private::Stroke &stroke) {
        if (stroke.points.isEmpty()) return;
        const QPointF width = pixelToView(QPointF(stroke.width, 0)) - pixelToView(QPointF());
        painter.setPen(QPen(QColor(255, 0, 170, 110), std::hypot(width.x(), width.y()), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPolygonF points;
        for (const QPointF &point : stroke.points) points << pixelToView(point);
        if (points.size() == 1) painter.drawPoint(points.first());
        else painter.drawPolyline(points);
    };
    for (const Private::Stroke &stroke : qAsConst(m_d->healing)) mark(stroke);
    mark(m_d->stroke);
    painter.restore();
}
