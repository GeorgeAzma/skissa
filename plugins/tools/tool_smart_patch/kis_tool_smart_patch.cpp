/*
 *  SPDX-FileCopyrightText: 2017 Eugene Ingerman
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "kis_tool_smart_patch.h"

#include <QCoreApplication>
#include <QElapsedTimer>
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
#include "KisOptimizedBrushOutline.h"
#include "kis_painting_information_builder.h"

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
    HealCommand(KisPaintDeviceSP device, const QVector<SkissaHeal::Point> &stroke, KisSelectionSP selection)
        : m_device(device), m_stroke(stroke), m_selection(selection) {}

    KUndo2Command *paint() override
    {
        KisTransaction transaction(m_device);
        SkissaHeal::heal(m_device, m_stroke, m_selection);
        return transaction.endAndTake();
    }

private:
    KisPaintDeviceSP m_device;
    QVector<SkissaHeal::Point> m_stroke;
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
        QVector<SkissaHeal::Point> points;
        QPainterPath covered;
    };
    /// Reads the pen as a brush stroke does, with the pressure curve of the settings
    QScopedPointer<KisConverterPaintingInformationBuilder> pen;
    QElapsedTimer time;
    /// Lifted strokes stay marked until they are healed, the oldest first
    QVector<Stroke> healing;
    Stroke stroke;
    qreal diameter = 50.;
    QRectF oldOutlineRect;
    QPainterPath brushOutline;

    static QRectF rectOf(const QPainterPath &covered)
    {
        return covered.boundingRect().adjusted(-2, -2, 2, 2);
    }

    /// How wide \p brush paints with the pen as \p info has it
    static qreal widthOf(KisPaintOpPresetSP brush, const KisPaintInformation &info)
    {
        if (!brush || !brush->settings()) return 1;
        KisPaintOpSettings::OutlineMode mode;
        mode.isVisible = true;
        mode.forceCircle = true;
        const QSizeF size = brush->settings()->brushOutline(info, mode, 1.0).boundingRect().size();
        const qreal width = std::sqrt(size.width() * size.height());
        return qMax(1.0, width > 0 ? width : brush->settings()->paintOpSize());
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
    m_d->stroke = {};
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
    if (!m_d->pen || !currentImage()) return;
    QVector<SkissaHeal::Point> &points = m_d->stroke.points;
    const int time = int(m_d->time.elapsed());
    const KisPaintInformation info = points.isEmpty() ? m_d->pen->startStroke(event, time, canvas()->resourceManager()) : m_d->pen->continueStroke(event, time);
    m_d->diameter = Private::widthOf(currentPaintOpPreset(), info);
    const SkissaHeal::Point point {info.pos(), m_d->diameter};
    if (!points.isEmpty()) {
        // held in place and pressed harder, it still grows
        const qreal step = qMax(1.0, point.width / 16);
        if (QLineF(points.last().at, point.at).length() < step && qAbs(points.last().width - point.width) < step) return;
    }
    const QPainterPath covered = SkissaHeal::covered(points.isEmpty() ? point : points.last(), point);
    points << point;
    m_d->stroke.covered.setFillRule(Qt::WindingFill);
    m_d->stroke.covered.addPath(covered);
    canvas()->updateCanvas(currentImage()->pixelToDocument(Private::rectOf(covered)));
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

    auto *view = dynamic_cast<KisCanvas2 *>(canvas());
    if (!view) return;
    m_d->pen.reset(new KisConverterPaintingInformationBuilder(view->coordinatesConverter()));
    m_d->time.start();
    m_d->stroke = {};
    addPoint(event);
    setMode(KisTool::PAINT_MODE);
    requestUpdateOutline(event->point, event);
    KisToolPaint::beginPrimaryAction(event);
}

void KisToolSmartPatch::continuePrimaryAction(KoPointerEvent *event)
{
    CHECK_MODE_SANITY_OR_RETURN(KisTool::PAINT_MODE);
    addPoint(event);
    // it follows the pen, as wide as the pen presses
    requestUpdateOutline(event->point, event);
    KisToolPaint::continuePrimaryAction(event);
}

void KisToolSmartPatch::endPrimaryAction(KoPointerEvent *event)
{
    CHECK_MODE_SANITY_OR_RETURN(KisTool::PAINT_MODE);
    addPoint(event);
    KisToolPaint::endPrimaryAction(event);
    setMode(KisTool::HOVER_MODE);
    requestUpdateOutline(event->point, event);

    KisImageSP image = this->image();
    KisNodeSP node = currentNode();
    const Private::Stroke stroke = m_d->stroke;
    m_d->stroke = {};
    if (!image || !node || !node->paintDevice() || stroke.points.isEmpty()) return;
    m_d->healing << stroke;

    KisResourcesSnapshotSP resources = new KisResourcesSnapshot(image, node, canvas()->resourceManager());
    KisStrokeId id = image->startStroke(new KisStrokeStrategyUndoCommandBased(kundo2_i18n("Heal"), false, image.data()));
    image->addJob(id, new KisStrokeStrategyUndoCommandBased::Data(
                          KUndo2CommandSP(new HealCommand(node->paintDevice(), stroke.points, resources->activeSelection())),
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
    if (canvas() && currentImage()) canvas()->updateCanvas(currentImage()->pixelToDocument(Private::rectOf(stroke.covered)));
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
    if (!currentImage()) return QPainterPath();

    QPointF imagePos = currentImage()->documentToPixel(documentPos);
    QPainterPath path = brushOutline();

    KisCanvas2 *canvas2 = dynamic_cast<KisCanvas2 *>(canvas());
    KIS_SAFE_ASSERT_RECOVER_RETURN_VALUE(canvas2, QPainterPath());
    const KisCoordinatesConverter *converter = canvas2->coordinatesConverter();

    return path.translated(KisAlgebra2D::alignForZoom(imagePos, converter->effectivePhysicalZoom()));
}

void KisToolSmartPatch::requestUpdateOutline(const QPointF &outlineDocPoint, const KoPointerEvent *event)
{
    if (!currentImage()) return;
    m_outlineDocPoint = outlineDocPoint;

    // as wide as the pen presses while it draws, else the brush's whole size
    const KisPaintOpPresetSP brush = currentPaintOpPreset();
    if (mode() != KisTool::PAINT_MODE && brush && brush->settings()) m_d->diameter = brush->settings()->paintOpSize();
    m_d->brushOutline = isOutlineVisible() ? getBrushOutlinePath(m_outlineDocPoint, event) : QPainterPath();

    QRectF outlinePixelRect = m_d->brushOutline.boundingRect();
    QRectF outlineDocRect = outlinePixelRect.isEmpty() ? QRectF() : currentImage()->pixelToDocument(outlinePixelRect);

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
        if (!stroke.points.isEmpty()) painter.fillPath(pixelToView(stroke.covered), QColor(255, 0, 170, 110));
    };
    for (const Private::Stroke &stroke : qAsConst(m_d->healing)) mark(stroke);
    mark(m_d->stroke);
    painter.restore();
}
