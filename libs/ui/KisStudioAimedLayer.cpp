/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioAimedLayer.h"

#include <KoColor.h>
#include <KoColorSpace.h>
#include <kis_image.h>
#include <kis_layer_utils.h>
#include <kis_paint_device.h>
#include <kis_paint_layer.h>
#include <kis_selection.h>
#include <kis_sequential_iterator.h>

#include "KisViewManager.h"
#include "canvas/kis_canvas2.h"
#include "input/kis_select_layer_action.h"
#include "kis_coordinates_converter.h"
#include "kis_node_manager.h"

KisNodeSP KisStudioAimedLayer::at(KisCanvas2 *canvas, KisNodeSP current, const QPoint &point, quint8 least,
                                  const std::function<bool(KisNodeSP)> &takes)
{
    if (!canvas || !current) return current;
    auto painted = [&](KisNodeSP node) {
        const KisPaintDeviceSP paint = node->paintDevice() ? node->paintDevice() : node->projection();
        return paint && paint->pixel(point).opacityU8() >= least;
    };
    if (painted(current)) return current;
    const QPointF where = canvas->coordinatesConverter()->imageToWidget(QPointF(point) + QPointF(0.5, 0.5));
    Q_FOREACH (KisNodeSP node, KisSelectLayerAction::layersAt(canvas, where)) {
        // a pick reaches a few pixels around: thin paint of the current layer counts there too
        if (node == current && least <= 1) return current;
        if (node != current && painted(node) && (!takes || takes(node))) return node;
    }
    return current;
}

KisPaintLayerSP KisStudioAimedLayer::in(KisImageSP image, KisNodeSP currentNode, KisSelectionSP selection)
{
    KisPaintLayerSP current = dynamic_cast<KisPaintLayer *>(currentNode.data());
    if (!selection || !image) return current;
    const QRect selected = selection->selectedExactRect();
    auto paintedIn = [&](KisPaintLayerSP layer) {
        KisPaintDeviceSP device = layer ? layer->paintDevice() : nullptr;
        if (!device || !layer->isEditable()) return false;
        const QRect area = device->exactBounds() & selected;
        if (area.isEmpty()) return false;
        const KoColorSpace *space = device->colorSpace();
        KisSequentialConstIterator pixel(device, area);
        KisSequentialConstIterator chosen(selection->projection(), area);
        while (pixel.nextPixel() && chosen.nextPixel()) {
            if (*chosen.rawDataConst() > MIN_SELECTED && space->opacityU8(pixel.rawDataConst()) > OPACITY_TRANSPARENT_U8) return true;
        }
        return false;
    };
    if (paintedIn(current)) return current;
    KisPaintLayerSP topmost;
    KisLayerUtils::recursiveApplyNodes(image->root(), [&](KisNodeSP node) {
        KisPaintLayerSP layer = dynamic_cast<KisPaintLayer *>(node.data());
        if (layer && layer != current && layer->visible(true) && paintedIn(layer)) topmost = layer;
    });
    return topmost ? topmost : current;
}

void KisStudioAimedLayer::makeCurrent(KisCanvas2 *canvas, KisNodeSP layer)
{
    KisNodeManager *nodes = canvas && canvas->viewManager() ? canvas->viewManager()->nodeManager() : nullptr;
    if (nodes && layer && nodes->activeNode() != layer) nodes->slotNonUiActivatedNode(layer);
}
