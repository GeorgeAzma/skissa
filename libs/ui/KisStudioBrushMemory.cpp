/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioBrushMemory.h"
#include "KisStudioFlash.h"

#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisSettingsRegistry.h"
#include "KisStrokeLog.h"
#include "KisStudioBrushPicker.h"
#include "KisViewManager.h"
#include "kis_canvas_resource_provider.h"
#include "kis_config.h"
#include "kis_floating_message.h"
#include "kis_icon_utils.h"
#include "kis_node.h"
#include "kis_node_manager.h"
#include "kis_paintop_preset.h"

KisStudioBrushMemory::KisStudioBrushMemory(KisMainWindow *mainWindow)
    : QObject(mainWindow)
    , m_mainWindow(mainWindow)
{
    if (KisViewManager *view = mainWindow->viewManager()) {
        connect(view->nodeManager(), &KisNodeManager::sigUserActivatedNode, this, &KisStudioBrushMemory::layerChosen);
    }
}

bool KisStudioBrushMemory::layersRememberBrushes()
{
    return KisConfig(true).readEntry<bool>(QStringLiteral("StudioLayersRememberBrushes"), false);
}

void KisStudioBrushMemory::setLayersRememberBrushes(bool on)
{
    KisSettingsRegistry::instance()->setValue(QStringLiteral("StudioLayersRememberBrushes"), on);
}

void KisStudioBrushMemory::layerChosen(KisNodeSP node)
{
    KisViewManager *view = m_mainWindow->viewManager();
    if (!node || !view || !layersRememberBrushes() || !KisStudioBrushPicker::paintToolActive()) {
        return;
    }
    KisStrokeLog::Stroke stroke;
    KisCanvasResourceProvider *resources = view->canvasResourceProvider();
    // the layer remembers what painted it; an eraser in hand stays the eraser
    if (!resources || resources->eraserMode() || !node->strokeLog().lastBrush(&stroke) || !resources->currentPreset()) {
        return;
    }
    if (resources->currentPreset()->name() == stroke.brush) {
        return;
    }
    KisStudioBrushPicker::use(view, stroke.brush);
    // Krita keeps an eraser switch in the brush; it painted, so it paints
    if (resources->eraserMode()) resources->setEraserMode(false);
    if (resources->currentPreset() && resources->currentPreset()->name() == stroke.brush) {
        resources->setSize(stroke.brushSize);
        // the brush chip lights; with the bars away, a message says it
        if (!KisStudioFlash::flash(view->mainWindow(), "studioToolChip")) {
            view->showFloatingMessage(i18nc("@info a brush taken from the layer just chosen, %1 its name", "%1 · this layer's brush",
                                            KisStudioBrushPicker::title(stroke.brush)),
                                      KisIconUtils::loadIcon(QStringLiteral("paintop_settings_01")), 1600, KisFloatingMessage::Low);
        }
    }
}
