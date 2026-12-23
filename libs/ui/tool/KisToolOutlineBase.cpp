/*
 *  SPDX-FileCopyrightText: 2000 John Califf <jcaliff@compuzone.net>
 *  SPDX-FileCopyrightText: 2002 Patrick Julien <freak@codepimps.org>
 *  SPDX-FileCopyrightText: 2004 Boudewijn Rempt <boud@valdyas.org>
 *  SPDX-FileCopyrightText: 2007 Sven Langkamp <sven.langkamp@gmail.com>
 *  SPDX-FileCopyrightText: 2015 Michael Abrahams <miabraha@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <QAction>

#include <KoPointerEvent.h>
#include <KoShapeController.h>
#include <KoViewConverter.h>
#include <KisViewManager.h>
#include <KoCanvasBase.h>
#include <kis_icon.h>
#include <kis_canvas2.h>
#include <input/kis_input_manager.h>

#include "KisToolOutlineBase.h"
#include "KisSelectionGestures.h"
#include "KisStrokeSmoother.h"
#include <kis_image.h>
#include "input/KisInputActionGroup.h"

KisToolOutlineBase::KisToolOutlineBase(KoCanvasBase * canvas, ToolType type, const QCursor & cursor)
    : KisToolShape(canvas, cursor)
    , m_continuedMode(false)
    , m_type(type)
    , m_numberOfContinuedModePoints(0)
    , m_hasUserInteractionRunning(false)
{
    connect(&m_poll, &QTimer::timeout, this, [this]() {
        if (m_smoother && mode() == KisTool::PAINT_MODE) appendLine(m_smoother->poll());
    });
    m_hold.setSingleShot(true);
    connect(&m_hold, &QTimer::timeout, this, [this]() {
        if (mode() != KisTool::PAINT_MODE || m_continuedMode) return;
        m_snapped = KisSelectionGestures::cleanShape(m_points);
        if (!m_snapped.isEmpty()) this->canvas()->updateCanvas(this->canvas()->canvasWidget()->rect());
    });
}

KisToolOutlineBase::~KisToolOutlineBase()
{}

void KisToolOutlineBase::keyPressEvent(QKeyEvent *event)
{
    // Allow to enter continued mode only if we started drawing the shape
    if (mode() == PAINT_MODE && event->key() == Qt::Key_Control) {
        m_continuedMode = true;
        installBlockActionGuard();
    }
    KisToolShape::keyPressEvent(event);
}

void KisToolOutlineBase::keyReleaseEvent(QKeyEvent *event)
{
    if (m_clickMode) {
        KisToolShape::keyReleaseEvent(event);
        return;
    }
    if (event->key() == Qt::Key_Control ||
        !(event->modifiers() & Qt::ControlModifier)) {
        m_continuedMode = false;
        if (mode() != PAINT_MODE) {
            endStroke();
        }
    }
    KisToolShape::keyReleaseEvent(event);
}

void KisToolOutlineBase::mouseMoveEvent(KoPointerEvent *event)
{
    if (m_continuedMode && mode() != PAINT_MODE) {
        updateContinuedMode();
        m_lastCursorPos = convertToPixelCoordAndSnap(event);
    } else {
        m_lastCursorPos = convertToPixelCoord(event);
    }
    if (mode() == PAINT_MODE) {
        KisToolShape::requestUpdateOutline(event->point, event);
    }

    KisToolShape::mouseMoveEvent(event);
}

void KisToolOutlineBase::activate(const QSet<KoShape *> &shapes)
{
    KisToolShape::activate(shapes);
    connect(action("undo_polygon_selection"), SIGNAL(triggered()), SLOT(undoLastPoint()), Qt::UniqueConnection);

    KisInputManager *inputManager = (static_cast<KisCanvas2*>(canvas()))->globalInputManager();
    if (inputManager) {
        inputManager->attachPriorityEventFilter(this);
    }
}

void KisToolOutlineBase::deactivate()
{
    cancelStroke();
    
    KisCanvas2 * kisCanvas = dynamic_cast<KisCanvas2*>(canvas());
    KIS_ASSERT_RECOVER_RETURN(kisCanvas);
    kisCanvas->updateCanvas();

    m_continuedMode = false;

    KisInputManager *inputManager = kisCanvas->globalInputManager();
    if (inputManager) {
        inputManager->detachPriorityEventFilter(this);
    }

    KisToolShape::deactivate();
}

KisPopupWidgetInterface* KisToolOutlineBase::popupWidget()
{
    return !m_points.isEmpty() || m_type == SELECT ? nullptr : KisToolShape::popupWidget();
}

// Install an event filter to catch right-click events.
// The simplest way to accommodate the popup palette binding.
bool KisToolOutlineBase::eventFilter(QObject *obj, QEvent *event)
{
    Q_UNUSED(obj);

    if (m_points.isEmpty()) {
        return false;
    }
    if (event->type() == QEvent::MouseButtonPress ||
        event->type() == QEvent::MouseButtonDblClick) {
        QMouseEvent *mouseEvent = static_cast<QMouseEvent*>(event);
        if (mouseEvent->button() == Qt::RightButton) {
            undoLastPoint();
            return true;
        }
    } else if (event->type() == QEvent::TabletPress) {
        QTabletEvent *tabletEvent = static_cast<QTabletEvent*>(event);
        if (tabletEvent->button() == Qt::RightButton) {
            undoLastPoint();
            return true;
        }
    }
    return false;
}

void KisToolOutlineBase::undoLastPoint()
{
    if(!m_points.isEmpty() && m_continuedMode && mode() != PAINT_MODE && m_numberOfContinuedModePoints > 0) {
        // Initialize with the dragging segment's rect
        QRectF updateRect = dragBoundingRect();

        if (m_points.size() > 1) {
            // Add the rect for the last segment
            const QRectF lastSegmentRect =
                pixelToView(QRectF(m_points.last(), m_points.at(m_points.size() - 2)).normalized())
                .adjusted(-FEEDBACK_LINE_WIDTH, -FEEDBACK_LINE_WIDTH, FEEDBACK_LINE_WIDTH, FEEDBACK_LINE_WIDTH);
            updateRect = updateRect.united(lastSegmentRect);

            m_points.pop_back();
            --m_numberOfContinuedModePoints;
        }

        // Add the new dragging segment's rect
        updateRect = updateRect.united(dragBoundingRect());
        updateCanvasViewRect(updateRect);
    }
}

void KisToolOutlineBase::beginPrimaryAction(KoPointerEvent *event)
{
    NodePaintAbility paintability = nodePaintAbility();
    if ((m_type == PAINT && (!nodeEditable() || paintability == UNPAINTABLE || paintability  == KisToolPaint::CLONE || paintability == KisToolPaint::MYPAINTBRUSH_UNPAINTABLE)) || (m_type == SELECT && !selectionEditable())) {

        if (paintability == KisToolPaint::CLONE){
            KisCanvas2 * kiscanvas = static_cast<KisCanvas2*>(canvas());
            QString message = i18n("This tool cannot paint on clone layers.  Please select a paint or vector layer or mask.");
            kiscanvas->viewManager()->showFloatingMessage(message, koIcon("object-locked"));
        }

        if (paintability == KisToolPaint::MYPAINTBRUSH_UNPAINTABLE) {
            KisCanvas2 * kiscanvas = static_cast<KisCanvas2*>(canvas());
            QString message = i18n("The MyPaint Brush Engine is not available for this colorspace");
            kiscanvas->viewManager()->showFloatingMessage(message, koIcon("object-locked"));
        }

        event->ignore();
        return;
    }

    if (m_clickMode && !m_points.isEmpty()) {
        // a click on the first corner closes it
        const QPointF at = convertToPixelCoord(event);
        const QPointF seen = pixelToView(at);
        if (m_points.size() > 2 && QLineF(seen, pixelToView(m_points.first())).length() < 8) {
            endStroke();
            return;
        }
        // a press on a corner moves it, on a line between two bends it there with a new corner
        m_movedCorner = -1;
        for (int i = 1; i < m_points.size(); i++) {
            if (QLineF(seen, pixelToView(m_points[i])).length() < 8) {
                m_movedCorner = i;
                break;
            }
        }
        for (int i = 0; m_movedCorner < 0 && i + 1 < m_points.size(); i++) {
            const QPointF a = pixelToView(m_points[i]);
            const QPointF b = pixelToView(m_points[i + 1]);
            const QPointF ab = b - a;
            const qreal length2 = QPointF::dotProduct(ab, ab);
            if (length2 < 1) continue;
            const qreal t = QPointF::dotProduct(seen - a, ab) / length2;
            if (t <= 0 || t >= 1 || QLineF(seen, a + t * ab).length() >= 6) continue;
            m_points.insert(i + 1, at);
            ++m_numberOfContinuedModePoints;
            m_movedCorner = i + 1;
        }
        if (m_movedCorner >= 0) {
            setMode(KisTool::PAINT_MODE);
            canvas()->updateCanvas(canvas()->canvasWidget()->rect());
            return;
        }
    }

    setMode(KisTool::PAINT_MODE);

    if (!m_continuedMode || m_points.isEmpty()) {
        m_hasUserInteractionRunning = true;
        beginShape();
    }

    if (m_continuedMode) {
        m_points.append(convertToPixelCoordAndSnap(event));
        ++m_numberOfContinuedModePoints;
    } else {
        m_numberOfContinuedModePoints = 0;
        m_points.append(convertToPixelCoord(event));
        m_strayed = false;
    }
    m_smoother.reset();
    m_poll.stop();
    if (m_type == SELECT) {
        KisCanvas2 *kisCanvas = dynamic_cast<KisCanvas2 *>(canvas());
        const qreal zoom = kisCanvas ? kisCanvas->coordinatesConverter()->effectiveZoom() : 1.0;
        m_smoother.reset(new KisStrokeSmoother(KisStrokeSmoother::brushOptions(canvas()), zoom));
        m_penTrail = {m_points.last()};
        m_strokeStart = m_points.size() - 1;
        m_smoother->begin(m_points.last(), event->pressure(), event->pos(), event->time());
        if (m_smoother->stabilizes()) m_poll.start(m_smoother->pollInterval());
    }
}

void KisToolOutlineBase::appendLine(const QVector<QPointF> &points)
{
    if (points.isEmpty()) return;
    const qreal zoom = QLineF(pixelToView(QPointF(0, 0)), pixelToView(QPointF(1, 0))).length();
    for (QPointF point : points) {
        if (!m_points.isEmpty() && KisSelectionGestures::followsEdges() && image()) {
            point = KisSelectionGestures::onEdge(image()->projection(), m_points.last(), point, KisSelectionGestures::edgeBand / qMax(zoom, 0.01));
        }
        m_points.append(point);
        updateFeedback();
    }
}

void KisToolOutlineBase::continuePrimaryAction(KoPointerEvent *event)
{
    CHECK_MODE_SANITY_OR_RETURN(KisTool::PAINT_MODE);

    if (m_movedCorner >= 0 && m_movedCorner < m_points.size()) {
        m_points[m_movedCorner] = convertToPixelCoordAndSnap(event);
        canvas()->updateCanvas(canvas()->canvasWidget()->rect());
        return;
    }

    const QPointF point = convertToPixelCoord(event);
    if (m_type == SELECT && !m_continuedMode && !m_points.isEmpty()) {
        if (QLineF(pixelToView(point), pixelToView(m_points.first())).length() > 4) m_strayed = true;
        // a rough box or ellipse held still at its end snaps clean
        if (QLineF(pixelToView(point), pixelToView(m_stillAt)).length() > 4) {
            m_stillAt = point;
            if (!m_snapped.isEmpty()) {
                m_snapped.clear();
                canvas()->updateCanvas(canvas()->canvasWidget()->rect());
            }
            m_hold.start(KisSelectionGestures::holdMs);
        }
    }
    if (m_smoother) {
        m_penTrail.append(point);
        appendLine(m_smoother->add(point, event->pressure(), event->pos(), event->time()));
        return;
    }
    m_points.append(point);
    updateFeedback();
}

void KisToolOutlineBase::endPrimaryAction(KoPointerEvent *event)
{
    CHECK_MODE_SANITY_OR_RETURN(KisTool::PAINT_MODE);
    setMode(KisTool::HOVER_MODE);
    m_poll.stop();
    if (m_smoother) {
        if (m_movedCorner < 0) {
            // the line that trailed the pen settles onto the pen's own path, steadied without trailing it,
            // so a quick loop keeps all it went around
            m_penTrail.append(convertToPixelCoord(event));
            m_points.resize(qBound(0, m_strokeStart, m_points.size()));
            appendLine(m_smoother->settle(m_penTrail));
            canvas()->updateCanvas(canvas()->canvasWidget()->rect());
        }
        m_smoother.reset();
    }
    if (m_movedCorner >= 0) {
        m_movedCorner = -1;
        canvas()->updateCanvas(canvas()->canvasWidget()->rect());
        event->accept();
        return;
    }
    if (m_clickMode && m_strokeStart == 1 && m_points.size() > 2 && event->spontaneous()) {
        // a whole loop drawn after a single click is the lasso; the click was a stray one
        QPolygonF loop;
        for (int i = 1; i < m_points.size(); i++) loop << pixelToView(m_points[i]);
        const QRectF box = loop.boundingRect();
        const qreal across = qMax(box.width(), box.height());
        if (across > 24 && QLineF(loop.first(), loop.last()).length() < 0.3 * across) {
            m_points.removeFirst();
            endStroke();
            event->accept();
            return;
        }
    }
    if (m_type == SELECT && !m_continuedMode && event->spontaneous()) {
        // a click, not a drag: the selection goes on as corners
        bool still = !m_strayed;
        for (const QPointF &p : qAsConst(m_points)) {
            if (QLineF(pixelToView(p), pixelToView(m_points.first())).length() > 4) still = false;
        }
        if (still && !m_points.isEmpty()) {
            m_hold.stop();
            if (clickEnds()) {
                m_points = {m_points.first()};
                endStroke();
                event->accept();
                return;
            }
            m_points = {m_points.first()};
            m_clickMode = true;
            m_continuedMode = true;
            installBlockActionGuard();
            updateContinuedMode();
            event->accept();
            return;
        }
    }
    if (!m_continuedMode) {
        // If the event was not originated by the user releasing the button
        // (for example due to the canvas loosing focus), then we just cancel
        // the operation. This prevents some issues with shapes being added
        // after the image was closed while the shape was being made
        if (event->spontaneous()) {
            endStroke();
        } else {
            cancelStroke();
        }
        event->accept();
    }
}

void KisToolOutlineBase::paintLassoLine(QPainter &gc, const QPainterPath &outline)
{
    // a light line over a soft dark one reads on any picture without the outline's flicker or color
    gc.save();
    gc.setRenderHint(QPainter::Antialiasing);
    const qreal width = decorationThickness();
    QPen dark(QColor(0, 0, 0, 110), width + 2);
    dark.setCosmetic(true);
    dark.setJoinStyle(Qt::RoundJoin);
    dark.setCapStyle(Qt::RoundCap);
    gc.strokePath(outline, dark);
    QPen light(QColor(255, 255, 255, 235), width);
    light.setCosmetic(true);
    light.setJoinStyle(Qt::RoundJoin);
    light.setCapStyle(Qt::RoundCap);
    gc.strokePath(outline, light);
    gc.restore();
}

void KisToolOutlineBase::paint(QPainter& gc, const KoViewConverter &converter)
{
    if (mode() == KisTool::PAINT_MODE && !m_snapped.isEmpty()) {
        QPainterPath outline;
        outline.addPolygon(pixelToView(QPolygonF(m_snapped)));
        outline.closeSubpath();
        paintLassoLine(gc, outline);
    } else if ((mode() == KisTool::PAINT_MODE || m_continuedMode) && !m_points.isEmpty()) {
        QPainterPath outline;
        outline.moveTo(pixelToView(m_points.first()));
        for (qint32 i = 1; i < m_points.size(); ++i) {
            outline.lineTo(pixelToView(m_points[i]));
        }
        if (m_continuedMode && mode() != KisTool::PAINT_MODE) {
            outline.lineTo(pixelToView(m_lastCursorPos));
        }
        // corners placed by clicks can be grabbed
        if (m_clickMode) {
            for (const QPointF &corner : qAsConst(m_points)) outline.addEllipse(pixelToView(corner), 3, 3);
        }
        paintLassoLine(gc, outline);
    }

    KisToolShape::paint(gc, converter);
}

void KisToolOutlineBase::updateFeedback()
{
    if (m_points.count() > 1) {
        qint32 lastPointIndex = m_points.count() - 1;

        QRectF updateRect = QRectF(m_points[lastPointIndex - 1], m_points[lastPointIndex]).normalized();
        updateRect = kisGrowRect(updateRect, FEEDBACK_LINE_WIDTH);

        updateCanvasPixelRect(updateRect);
    }
}

QRectF KisToolOutlineBase::dragBoundingRect()
{
    QRectF updateRect = pixelToView(QRectF(m_points.last(), m_lastCursorPos).normalized());
    updateRect = kisGrowRect(updateRect, FEEDBACK_LINE_WIDTH);
    return updateRect;
}

void KisToolOutlineBase::beginPrimaryDoubleClickAction(KoPointerEvent *event)
{
    if (m_clickMode) {
        endStroke();
        return;
    }
    KisToolShape::beginPrimaryDoubleClickAction(event);
}

void KisToolOutlineBase::updateContinuedMode()
{
    if (!m_points.isEmpty()) {
        updateCanvasViewRect(dragBoundingRect());
    }
}

bool KisToolOutlineBase::hasUserInteractionRunning() const
{
    return m_hasUserInteractionRunning;
}

void KisToolOutlineBase::endStroke()
{
    if (!hasUserInteractionRunning()) {
        return;
    }
    m_clickMode = false;
    m_continuedMode = false;
    uninstallBlockActionGuard();
    setMode(KisTool::HOVER_MODE);
    m_hasUserInteractionRunning = false;

    m_hold.stop();
    m_poll.stop();
    m_smoother.reset();
    if (!m_snapped.isEmpty()) m_points = m_snapped;
    m_snapped.clear();
    finishOutline(m_points);
    m_points.clear();
    endShape();
}

void KisToolOutlineBase::cancelStroke()
{
    if (!hasUserInteractionRunning()) {
        return;
    }
    m_clickMode = false;
    m_continuedMode = false;
    uninstallBlockActionGuard();
    setMode(KisTool::HOVER_MODE);
    m_hasUserInteractionRunning = false;

    m_hold.stop();
    m_poll.stop();
    m_smoother.reset();
    m_snapped.clear();
    m_points.clear();
    endShape();
}

void KisToolOutlineBase::requestStrokeEnd()
{
    endStroke();
}

void KisToolOutlineBase::requestStrokeCancellation()
{
    cancelStroke();
}

void KisToolOutlineBase::installBlockActionGuard()
{
    if (m_blockModifyingActionsGuard)
        return;
    m_blockModifyingActionsGuard.reset(new KisInputActionGroupsMaskGuard(
        static_cast<KisCanvas2*>(canvas())->inputActionGroupsMaskInterface(),
                                 ViewTransformActionGroup | ToolInvoactionActionGroup
                                ));
}

void KisToolOutlineBase::uninstallBlockActionGuard()
{
    m_blockModifyingActionsGuard.reset();
}
