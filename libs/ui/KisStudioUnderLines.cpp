/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioUnderLines.h"

#include <QCoreApplication>
#include <QFuture>
#include <QTimer>
#include <QtConcurrent>

#include <KoCompositeOpRegistry.h>

#include "KisColorDrop.h"
#include "KisStudioBrushMemory.h"
#include "commands/kis_image_layer_add_command.h"
#include "kis_image.h"
#include "kis_node.h"
#include "kis_paint_layer.h"
#include "kis_selection.h"
#include "kis_paintop_preset.h"
#include "kis_processing_applicator.h"
#include <KisUsageLogger.h>
#include <brushengine/kis_paintop_settings.h>

namespace
{
/// Whether a layer is line art is read from a window of the picture around the pen: once for each layer and brush
/// picked, and while the pen hovers, off the window's thread, so a stroke starts at once
struct Decision {
    /// Weak: a layer added once this one is gone may take its address
    KisNodeWSP layer;
    const void *brush {nullptr};
    QFuture<KisColorDrop::FillTarget> found;
    /// The Colors layer used since, once added
    KisNodeWSP target;
    bool added {false};
};

Decision &decision()
{
    static Decision d;
    return d;
}

bool erases(KisPaintOpPresetSP preset)
{
    KisPaintOpSettingsSP settings = preset ? preset->settings() : nullptr;
    return settings && (settings->eraserMode() || settings->paintOpCompositeOp() == COMPOSITE_ERASE);
}

/// The areas a stroke may keep to, worked out in the background while the pen hovers and again once the picture changed
void prepareAreas(KisImageSP image)
{
    static KisImageWSP hovered;
    static QTimer *soon = []() {
        auto *timer = new QTimer(qApp);
        timer->setSingleShot(true);
        timer->setInterval(100);
        QObject::connect(timer, &QTimer::timeout, timer, [timer]() {
            KisImageSP image = hovered.toStrongRef();
            if (image && (!image->isIdle() || !KisColorDrop::prepareRegions(image))) timer->start();
        });
        return timer;
    }();
    hovered = image;
    if (!soon->isActive()) soon->start();
}
} // namespace

void KisStudioUnderLines::prepare(KisImageSP image, KisPaintOpPresetSP preset, KisNodeSP current, const QPoint &point)
{
    // a mask or a filter layer holds no line art: strokes on it are its own
    if (!image || !qobject_cast<KisPaintLayer *>(current.data()) || !KisStudioBrushMemory::insideLines(preset)) return;
    prepareAreas(image);
    Decision &d = decision();
    if (d.layer.toStrongRef() == current && d.brush == preset.data()) return;
    d = Decision();
    d.layer = current;
    d.brush = preset.data();
    d.found = QtConcurrent::run([image, current, point]() {
        // out of memory on a huge image paints on the current layer instead of leaving the thread
        try {
            return KisColorDrop::fillTarget(image, current, point);
        } catch (const std::exception &e) {
            KisUsageLogger::log(QString("Colors under lines threw %1: %2").arg(typeid(e).name(), e.what()));
        } catch (...) {
            KisUsageLogger::log(QStringLiteral("Colors under lines threw an unknown exception"));
        }
        return KisColorDrop::FillTarget{current, {}, {}, {}};
    });
}

KisNodeSP KisStudioUnderLines::target(KisImageSP image, KisPaintOpPresetSP preset, KisNodeSP current, const QPoint &point)
{
    if (!image || !qobject_cast<KisPaintLayer *>(current.data()) || !KisStudioBrushMemory::insideLines(preset)) return nullptr;
    prepare(image, preset, current, point);
    Decision &d = decision();
    if (d.added) {
        KisNodeSP kept = d.target.toStrongRef();
        // taken back (the layer's step undone): decided again
        if (kept && kept->parent()) return kept;
        d = Decision();
        prepare(image, preset, current, point);
    }
    // hovering first nearly always decided it already; a press without hover waits for it here
    const KisColorDrop::FillTarget found = d.found.result();
    if (found.filled() == current) return nullptr;
    // nothing to erase on a layer that isn't there
    if (found.newLayer && !d.added && erases(preset)) return nullptr;
    if (found.newLayer && !d.added) {
        KisProcessingApplicator applicator(image, nullptr, KisProcessingApplicator::NONE, KisImageSignalVector(),
                                           kundo2_i18n("Add colors layer"));
        applicator.applyCommand(new KisImageLayerAddCommand(image, found.newLayer, found.parent, found.above), KisStrokeJobData::SEQUENTIAL,
                                KisStrokeJobData::EXCLUSIVE);
        applicator.end();
    }
    d.added = true;
    d.target = found.filled();
    return found.filled();
}
