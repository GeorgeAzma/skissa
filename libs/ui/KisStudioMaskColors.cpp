/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioMaskColors.h"

#include <cmath>

#include <KoColorSpaceRegistry.h>

#include <kis_filter_mask.h>
#include <kis_selection_based_layer.h>
#include <kis_selection_mask.h>
#include <kis_transparency_mask.h>

#include "KisColorMath.h"
#include "KisMainWindow.h"
#include "KisViewManager.h"
#include "kis_canvas_resource_provider.h"
#include "kis_node_manager.h"

namespace {
bool isMask(KisNodeSP node)
{
    return dynamic_cast<KisTransparencyMask *>(node.data()) || dynamic_cast<KisFilterMask *>(node.data())
        || dynamic_cast<KisSelectionMask *>(node.data()) || dynamic_cast<KisSelectionBasedLayer *>(node.data());
}

KoColor rgb8(const QColor &color)
{
    return KoColor(color, KoColorSpaceRegistry::instance()->rgb8());
}
}

KisStudioMaskColors *KisStudioMaskColors::of(KisMainWindow *mainWindow)
{
    if (!mainWindow || !mainWindow->viewManager()) return nullptr;
    auto *colors = mainWindow->findChild<KisStudioMaskColors *>(QString(), Qt::FindDirectChildrenOnly);
    return colors ? colors : new KisStudioMaskColors(mainWindow);
}

KisStudioMaskColors::KisStudioMaskColors(KisMainWindow *mainWindow)
    : QObject(mainWindow)
    , m_mainWindow(mainWindow)
{
    KisViewManager *view = mainWindow->viewManager();
    connect(view->nodeManager(), &KisNodeManager::sigNodeActivated, this, &KisStudioMaskColors::update);
    connect(mainWindow, &KisMainWindow::activeViewChanged, this, &KisStudioMaskColors::update);
    KisCanvasResourceProvider *resources = view->canvasResourceProvider();
    connect(resources, &KisCanvasResourceProvider::sigFGColorChanged, this, [this, resources](const KoColor &color) {
        if (!m_on || m_swapping) return;
        const QColor picked = color.toQColor();
        if (picked.red() == picked.green() && picked.green() == picked.blue()) return;
        KoColor gray = rgb8(grayOf(picked));
        gray.setOpacity(color.opacityF());
        resources->setFGColor(gray);
    });
    update();
}

QColor KisStudioMaskColors::grayOf(const QColor &color)
{
    const int level = qRound(255 * KisColorMath::toSrgb(std::pow(KisColorMath::oklabOf(color).l, 3)));
    return QColor(level, level, level);
}

void KisStudioMaskColors::update()
{
    KisViewManager *view = m_mainWindow ? m_mainWindow->viewManager() : nullptr;
    KisCanvasResourceProvider *resources = view ? view->canvasResourceProvider() : nullptr;
    if (!resources) return;
    KisNodeSP node = view->activeNode();
    const bool on = isMask(node);
    if (on && m_on && m_mask.isValid() && m_mask.data() == node.data()) return;
    if (!on && !m_on) return;

    if (on && !m_on) {
        m_color = resources->fgColor();
        m_lastColor = resources->bgColor();
    }
    m_on = on;
    m_mask = on ? node : KisNodeSP();
    // each mask starts with white, so the first stroke on it shows
    if (on) set(resources, rgb8(Qt::white), rgb8(Qt::black));
    else set(resources, m_color, m_lastColor);
    Q_EMIT changed(on);
}

void KisStudioMaskColors::set(KisCanvasResourceProvider *resources, const KoColor &now, const KoColor &before)
{
    m_swapping = true;
    resources->setFGColor(now);
    resources->setBGColor(before);
    m_swapping = false;
}
