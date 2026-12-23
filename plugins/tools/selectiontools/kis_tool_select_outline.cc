/*
 *  kis_tool_select_freehand.h - part of Krayon^WKrita
 *
 *  SPDX-FileCopyrightText: 2000 John Califf <jcaliff@compuzone.net>
 *  SPDX-FileCopyrightText: 2002 Patrick Julien <freak@codepimps.org>
 *  SPDX-FileCopyrightText: 2004 Boudewijn Rempt <boud@valdyas.org>
 *  SPDX-FileCopyrightText: 2007 Sven Langkamp <sven.langkamp@gmail.com>
 *  SPDX-FileCopyrightText: 2015 Michael Abrahams <miabraha@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "kis_tool_select_outline.h"

#include <kis_debug.h>
#include <klocalizedstring.h>

#include <KoPointerEvent.h>
#include <KoShapeController.h>
#include <KoPathShape.h>
#include <KoColorSpace.h>
#include <KoCompositeOp.h>
#include <KoViewConverter.h>

#include <kis_layer.h>
#include <kis_selection_options.h>
#include <kis_cursor.h>
#include <kis_image.h>
#include <kis_default_bounds.h>

#include "canvas/kis_canvas2.h"
#include "kis_painter.h"
#include "kis_pixel_selection.h"
#include "kis_selection_tool_helper.h"
#include <brushengine/kis_paintop_registry.h>
#include <kis_command_utils.h>
#include <kis_selection_filters.h>
#include <KisCursorOverrideLock.h>

#include "kis_algebra_2d.h"
#include "kis_fill_painter.h"
#include "kis_processing_applicator.h"
#include "kis_selection.h"
#include "kis_selection_manager.h"
#include "kis_slider_spin_box.h"
#include <KisOptionCollectionWidget.h>
#include <KisColorDrop.h>
#include <KisSelectionGestures.h>
#include <kconfiggroup.h>
#include <ksharedconfig.h>
#include <QtMath>

__KisToolSelectOutlineLocal::__KisToolSelectOutlineLocal(KoCanvasBase * canvas)
    : KisToolOutlineBase(canvas, KisToolOutlineBase::SELECT,
                         KisCursor::loadWithSize("tool_outline_selection_cursor.svg", 32, 32, 5, 5))
{
    setObjectName("tool_select_outline");
}


KisToolSelectOutline::KisToolSelectOutline(KoCanvasBase * canvas)
    : KisToolSelectBase<__KisToolSelectOutlineLocal>(canvas, i18n("Freehand Selection"))
{}

namespace
{
/// The area selection's own settings: a tap here selects what it does
KConfigGroup areaSettings()
{
    return KSharedConfig::openConfig()->group(QStringLiteral("KisToolSelectContiguous"));
}
constexpr int defaultThreshold = 8;
}

QWidget *KisToolSelectOutline::createOptionWidget()
{
    KisToolSelectBase::createOptionWidget();
    KisSliderSpinBox *threshold = new KisSliderSpinBox;
    threshold->setPrefix(i18nc("The 'threshold' spinbox prefix in contiguous selection tool options", "Threshold: "));
    threshold->setRange(1, 100);
    threshold->setValue(areaSettings().readEntry("threshold", defaultThreshold));
    KisOptionCollectionWidgetWithHeader *section = new KisOptionCollectionWidgetWithHeader(
        i18nc("The 'selection extent' section label in contiguous selection tool options", "Selection extent"));
    section->appendWidget("sliderThreshold", threshold);
    selectionOptionWidget()->insertWidget(3, "sectionSelectionExtent", section);
    connect(threshold, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int value) {
        areaSettings().writeEntry("threshold", value);
        m_redoLast.settingChanged();
    });
    return selectionOptionWidget();
}

void KisToolSelectOutline::selectArea(const QPoint &pos, SelectionAction action)
{
    KisCanvas2 *kisCanvas = dynamic_cast<KisCanvas2 *>(canvas());
    KisImageSP image = currentImage();
    if (!kisCanvas || !image || !currentNode() || !selectionEditable() || !image->bounds().contains(pos)) return;

    KisCursorOverrideLock cursorLock(KisCursor::waitCursor());
    const KUndo2MagicString name = kundo2_i18n("Select Contiguous Area");
    KisProcessingApplicator applicator(image, currentNode(), KisProcessingApplicator::NONE, KisImageSignalVector(), name);

    const bool everywhere = KisSelectionGestures::takesEverywhere();
    const bool byRegions = !everywhere && KisColorDrop::linesAt(image, pos, currentNode());
    const int threshold = areaSettings().readEntry("threshold", defaultThreshold);
    const int spread = areaSettings().readEntry("opacitySpread", 100);
    const bool antiAlias = antiAliasSelection();
    const int grow = growSelection();
    const int feather = featherSelection();
    KisPixelSelectionSP selection = new KisPixelSelection(new KisSelectionDefaultBounds(image->projection()));

    applicator.applyCommand(new KisCommandUtils::LambdaCommand([=, image = KisImageWSP(image)]() mutable -> KUndo2Command * {
        KisImageSP strong = image;
        if (!strong) return nullptr;
        if (byRegions) {
            if (KisSelectionSP inside = KisColorDrop::insideLines(strong, nullptr, pos, nullptr)) {
                selection->applySelection(inside->pixelSelection(), SELECTION_REPLACE);
                selection->invalidateOutlineCache();
                return nullptr;
            }
        }
        const QRect bounds = strong->bounds();
        KisPaintDeviceSP picture = strong->projection();
        KisFillPainter painter(picture);
        painter.setWidth(bounds.width());
        painter.setHeight(bounds.height());
        painter.setFillThreshold(threshold);
        painter.setOpacitySpread(spread);
        painter.setAntiAlias(antiAlias);
        painter.setSizemod(grow);
        painter.setFeather(feather);
        painter.setUseCompositing(true);
        if (everywhere) {
            painter.createSimilarColorsSelection(selection, picture->pixel(pos), picture, bounds, nullptr);
        } else {
            painter.setCloseGap(KisColorDrop::autoGap(picture, pos, bounds));
            painter.createFloodSelection(selection, pos.x(), pos.y(), picture, nullptr);
        }
        selection->invalidateOutlineCache();
        return nullptr;
    }), KisStrokeJobData::BARRIER);

    KisSelectionToolHelper helper(kisCanvas, name);
    helper.selectPixelSelection(applicator, selection, action);
    applicator.end();
}

void KisToolSelectOutline::finishOutline(const QVector<QPointF>& points)
{
    KisCanvas2 * kisCanvas = dynamic_cast<KisCanvas2*>(canvas());
    KIS_ASSERT_RECOVER_RETURN(kisCanvas);
    kisCanvas->updateCanvas();

    const QRectF boundingRect = KisAlgebra2D::accumulateBounds(points);
    const QRectF boundingViewRect = pixelToView(boundingRect);

    KisSelectionToolHelper helper(kisCanvas, kundo2_i18n("Freehand Selection"));

    if (points.count() == 1) {
        const QPoint pos = QPoint(qFloor(points.first().x()), qFloor(points.first().y()));
        const SelectionAction action = selectionAction();
        KisSelectionSP selection = kisCanvas->viewManager()->selection();
        const quint8 selected = selection ? *selection->projection()->pixel(pos).data() : MIN_SELECTED;
        endSelectInteraction();
        // what is selected, tapped, no longer is; anywhere else, the area there is taken
        if (action == SELECTION_REPLACE && selected > MIN_SELECTED) {
            kisCanvas->viewManager()->selectionManager()->deselect();
            return;
        }
        selectArea(pos, action);
        m_redoLast.made(kisCanvas, kundo2_i18n("Select Contiguous Area"), [this, pos, action]() { selectArea(pos, action); });
        return;
    }
    if (helper.tryDeselectCurrentSelection(boundingViewRect, selectionAction())) {
        endSelectInteraction();
        return;
    }
    if (points.count() < 3) {
        return;
    }

    KisCursorOverrideLock cursorLock(Qt::WaitCursor);

    const SelectionMode drawnMode =
        helper.tryOverrideSelectionMode(kisCanvas->viewManager()->selection(),
                                        selectionMode(),
                                        selectionAction());
    // following the line art takes pixels
    const bool followLines = KisSelectionToolHelper::followsLines();
    const SelectionMode mode = followLines ? PIXEL_SELECTION : drawnMode;

    if (mode == PIXEL_SELECTION) {
        KisProcessingApplicator applicator(currentImage(),
                                           currentNode(),
                                           KisProcessingApplicator::NONE,
                                           KisImageSignalVector(),
                                           kundo2_i18n("Freehand Selection"));

        KisPixelSelectionSP tmpSel =
            new KisPixelSelection(new KisDefaultBounds(currentImage()));

        const bool antiAlias = antiAliasSelection();
        const int grow = growSelection();
        const int feather = featherSelection();

        QPainterPath path;
        path.addPolygon(points);
        path.closeSubpath();

        KUndo2Command *cmd = new KisCommandUtils::LambdaCommand(
            [tmpSel, antiAlias, grow, feather, path, followLines, image = KisImageWSP(currentImage())]() mutable
            -> KUndo2Command * {
                KisPainter painter(tmpSel);
                painter.setPaintColor(KoColor(Qt::black, tmpSel->colorSpace()));
                // Since the feathering already smooths the selection, the
                // antiAlias is not applied if we must feather
                painter.setAntiAliasPolygonFill(antiAlias && feather == 0);
                painter.setFillStyle(KisPainter::FillStyleForegroundColor);
                painter.setStrokeStyle(KisPainter::StrokeStyleNone);

                painter.paintPainterPath(path);
                const bool followed = followLines && KisSelectionToolHelper::followLines(image, tmpSel);

                if (grow > 0) {
                    KisGrowSelectionFilter biggy(grow, grow);
                    biggy.process(tmpSel,
                                  tmpSel->selectedRect().adjusted(-grow,
                                                                  -grow,
                                                                  grow,
                                                                  grow));
                } else if (grow < 0) {
                    KisShrinkSelectionFilter tiny(-grow, -grow, false);
                    tiny.process(tmpSel, tmpSel->selectedRect());
                }
                if (feather > 0) {
                    KisFeatherSelectionFilter feathery(feather);
                    feathery.process(tmpSel,
                                     tmpSel->selectedRect().adjusted(-feather,
                                                                     -feather,
                                                                     feather,
                                                                     feather));
                }

                if (grow == 0 && feather == 0 && !followed) {
                    tmpSel->setOutlineCache(path);
                } else {
                    tmpSel->invalidateOutlineCache();
                }

                return 0;
            });

        applicator.applyCommand(cmd, KisStrokeJobData::SEQUENTIAL);
        helper.selectPixelSelection(applicator, tmpSel, selectionAction());
        applicator.end();

    } else {
        KoPathShape *path = new KoPathShape();
        path->setShapeId(KoPathShapeId);

        QTransform resolutionMatrix;
        resolutionMatrix.scale(1 / currentImage()->xRes(),
                               1 / currentImage()->yRes());
        path->moveTo(resolutionMatrix.map(points[0]));
        for (int i = 1; i < points.count(); i++)
            path->lineTo(resolutionMatrix.map(points[i]));
        path->close();
        path->normalize();

        helper.addSelectionShape(path, selectionAction());
    }
}

void KisToolSelectOutline::beginShape()
{
    beginSelectInteraction();
}

void KisToolSelectOutline::endShape()
{
    endSelectInteraction();
}

bool KisToolSelectOutline::primaryActionSupportsHiResEvents() const
{
    return !isMovingSelection();
}

bool KisToolSelectOutline::alternateActionSupportsHiResEvents(AlternateAction action) const
{
    /**
     * In selection tools we abuse alternate actions to switch different
     * selection modes. So we should notify input manager that we need a
     * good precision for them
     */

    Q_UNUSED(action);
    return !isMovingSelection();
}

void KisToolSelectOutline::resetCursorStyle()
{
    if (selectionAction() == SELECTION_ADD) {
        useCursor(KisCursor::loadWithSize("tool_outline_selection_cursor_add.svg", 32, 32, 5, 5));
    } else if (selectionAction() == SELECTION_SUBTRACT) {
        useCursor(KisCursor::loadWithSize("tool_outline_selection_cursor_sub.svg", 32, 32, 5, 5));
    } else if (selectionAction() == SELECTION_INTERSECT) {
        useCursor(KisCursor::loadWithSize("tool_outline_selection_cursor_inter.svg", 32, 32, 5, 5));
    } else if (selectionAction() == SELECTION_SYMMETRICDIFFERENCE) {
        useCursor(KisCursor::loadWithSize("tool_outline_selection_cursor_symdiff.svg", 32, 32, 5, 5));
    } else {
        KisToolSelectBase<__KisToolSelectOutlineLocal>::resetCursorStyle();
    }
}

