/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioReopen.h"

#include <QVector>

#include <KisMainWindow.h>
#include <KisSentenceCase.h>
#include <KisViewManager.h>
#include <filter/kis_filter.h>
#include <filter/kis_filter_registry.h>
#include <kis_image.h>
#include <kis_node.h>
#include <kis_node_manager.h>
#include <kis_paint_device.h>
#include <kis_paint_device_frames_interface.h>
#include <kis_pixel_selection.h>
#include <kis_selection.h>

#include "KisStudioEffectOverlay.h"

namespace
{
constexpr int kept = 8;

QVector<KisStudioReopen::Applied> &all()
{
    static QVector<KisStudioReopen::Applied> applied;
    return applied;
}

int frameOf(KisPaintDeviceSP device)
{
    return device->framesInterface() ? device->framesInterface()->currentFrameId() : 0;
}

int sequenceOf(KisSelectionSP selection)
{
    return selection && selection->pixelSelection() ? selection->pixelSelection()->sequenceNumber() : 0;
}

/// The layer holds just what the effect made of it
bool holds(const KisStudioReopen::Applied &applied, KisNodeSP node)
{
    KisPaintDeviceSP device = node->paintDevice();
    return device && device->sequenceNumber() == applied.outcome->sequence.loadAcquire() && device->offset() == applied.offset
        && *device->colorSpace() == *applied.before->colorSpace() && frameOf(device) == applied.frame;
}
}

void KisStudioReopen::remember(const Applied &applied)
{
    KisNodeSP node = applied.node;
    if (!node || !node->paintDevice() || !applied.config || !applied.before || !applied.outcome) return;
    Applied entry = applied;
    entry.offset = node->paintDevice()->offset();
    entry.frame = frameOf(node->paintDevice());
    entry.selectionSequence = sequenceOf(entry.selection);
    QVector<Applied> &entries = all();
    for (int i = entries.size() - 1; i >= 0; i--) {
        KisNodeSP other = entries[i].node;
        if (!other || other == node) entries.removeAt(i);
    }
    entries.append(entry);
    if (entries.size() > kept) entries.removeFirst();
}

KisStudioReopen::Applied KisStudioReopen::on(KisNodeSP node)
{
    QVector<Applied> &entries = all();
    for (int i = entries.size() - 1; i >= 0; i--) {
        KisNodeSP other = entries[i].node;
        if (!other || !other->image()) {
            entries.removeAt(i);
            continue;
        }
        if (!node || other != node || !entries[i].outcome->over.loadAcquire()) continue;
        // changed since: over for good
        if (!holds(entries[i], node)) {
            entries.removeAt(i);
            return Applied();
        }
        // it covers what was selected then
        KisImageSP image = node->image();
        const KisSelectionSP selection = image->globalSelection();
        if (selection != entries[i].selection || sequenceOf(selection) != entries[i].selectionSequence || !node->isEditable()) return Applied();
        return entries[i];
    }
    return Applied();
}

QString KisStudioReopen::nameOn(KisNodeSP node)
{
    const Applied applied = on(node);
    KisFilterSP filter = applied.config ? KisFilterRegistry::instance()->value(applied.config->name()) : KisFilterSP();
    if (!filter) return QString();
    QString name = KisSentenceCase::of(filter->name()).remove(QLatin1Char('&'));
    while (name.endsWith(QLatin1Char('.')) || name.endsWith(QChar(0x2026))) name.chop(1);
    return name;
}

void KisStudioReopen::open(KisMainWindow *window, KisNodeSP node)
{
    KisViewManager *view = window ? window->viewManager() : nullptr;
    auto *overlay = window ? window->findChild<KisStudioEffectOverlay *>() : nullptr;
    if (!view || !overlay || !node || view->image() != node->image()) return;
    if (view->activeNode() != node) view->nodeManager()->slotNonUiActivatedNode(node);
    overlay->reopen(node);
}
