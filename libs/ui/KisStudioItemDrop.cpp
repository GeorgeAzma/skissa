/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioItemDrop.h"

#include "KisStudioLayerStyles.h"

#include <QMimeData>
#include <QPointer>
#include <QTimer>

#include "KisMainWindow.h"
#include "KisPart.h"
#include "KisStudioAimedLayer.h"
#include "KisStudioFind.h"
#include "KisStudioItemCard.h"
#include "KisView.h"
#include "KisViewManager.h"
#include "kis_canvas2.h"
#include "kis_coordinates_converter.h"
#include "kis_node.h"
#include "kis_node_manager.h"

namespace
{
const QString effectPrefix = QStringLiteral("effect:");
const QString brushPrefix = QStringLiteral("brush:");

QString keyOf(const QMimeData *data)
{
    return data ? QString::fromUtf8(data->data(KisStudioShortcuts::itemMimeType())) : QString();
}

void runLater(const QString &key)
{
    QPointer<KisMainWindow> window = KisPart::instance()->currentMainwindow();
    if (!window) return;
    // after the drag has finished, so what opens takes the focus
    QTimer::singleShot(0, window, [window, key]() {
        if (KisStudioFind *find = window ? window->studioFind() : nullptr) find->run(key);
    });
}
}

bool KisStudioItemDrop::carries(const QMimeData *data)
{
    const QString key = keyOf(data);
    return key.startsWith(effectPrefix) || key.startsWith(brushPrefix);
}

QString KisStudioItemDrop::effectOf(const QMimeData *data)
{
    const QString key = keyOf(data);
    return key.startsWith(effectPrefix) ? key.mid(effectPrefix.size()) : QString();
}

bool KisStudioItemDrop::takesEffect(KisNodeSP node)
{
    return node && node->hasEditablePaintDevice();
}

void KisStudioItemDrop::dropOnCanvas(KisView *view, const QMimeData *data, const QPoint &canvasPos)
{
    const QString effect = effectOf(data);
    if (effect.isEmpty()) {
        runLater(keyOf(data));
        return;
    }
    KisCanvas2 *canvas = view->canvasBase();
    const KisNodeSP current = view->viewManager() ? view->viewManager()->activeNode() : nullptr;
    const QPointF spot = canvas->coordinatesConverter()->widgetToImage(canvasPos);
    // a style lies on whatever the layer in use holds
    if (KisStudioLayerStyles::kindOf(effect) >= 0) {
        runLater(effectPrefix + effect);
        return;
    }
    const KisNodeSP target = KisStudioAimedLayer::at(canvas, current, QPoint(qFloor(spot.x()), qFloor(spot.y())), 1, takesEffect);
    // the layer in use says why when it can't take one
    if (takesEffect(target)) applyEffect(target, effect);
    else runLater(effectPrefix + effect);
}

void KisStudioItemDrop::applyEffect(KisNodeSP node, const QString &id)
{
    KisMainWindow *window = KisPart::instance()->currentMainwindow();
    KisViewManager *viewManager = window ? window->viewManager() : nullptr;
    if (!viewManager || !node) return;
    if (viewManager->activeNode() != node) viewManager->nodeManager()->slotNonUiActivatedNode(node);
    runLater(effectPrefix + id);
}
