/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioUnderLines.h"
#include "widgets/KisStudioChips.h"

#include <QFuture>
#include <QtConcurrent>

#include <klocalizedstring.h>

#include "KisColorDrop.h"
#include "KisMainWindow.h"
#include "KisViewManager.h"
#include "commands/kis_image_layer_add_command.h"
#include "kis_canvas_resource_provider.h"
#include "kis_image.h"
#include "kis_node.h"
#include "kis_selection.h"
#include "kis_paintop_preset.h"
#include "kis_processing_applicator.h"
#include <KisUsageLogger.h>
#include <brushengine/kis_paintop_settings.h>

QString KisStudioUnderLines::settingName()
{
    return QStringLiteral("SkissaBehindLines");
}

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

bool behind(KisPaintOpPresetSP preset)
{
    return preset && preset->settings()->getBool(KisStudioUnderLines::settingName(), false);
}
} // namespace

void KisStudioUnderLines::prepare(KisImageSP image, KisPaintOpPresetSP preset, KisNodeSP current, const QPoint &point)
{
    if (!image || !current || !behind(preset)) return;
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
            KisUsageLogger::log(QString("Behind lines threw %1: %2").arg(typeid(e).name(), e.what()));
        } catch (...) {
            KisUsageLogger::log(QStringLiteral("Behind lines threw an unknown exception"));
        }
        return KisColorDrop::FillTarget{current, {}, {}, {}};
    });
}

KisNodeSP KisStudioUnderLines::target(KisImageSP image, KisPaintOpPresetSP preset, KisNodeSP current, const QPoint &point)
{
    if (!image || !current || !behind(preset)) return nullptr;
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

QWidget *KisStudioUnderLines::chooser(KisMainWindow *mainWindow, QWidget *parent)
{
    KisViewManager *view = mainWindow ? mainWindow->viewManager() : nullptr;
    KisCanvasResourceProvider *resources = view ? view->canvasResourceProvider() : nullptr;
    if (!resources) return nullptr;
    // a switch row, as the editor's other on-or-off settings are
    auto *row = new KisStudioChips(parent);
    row->setSwitches(true);
    const QString name = i18nc("@option:check a brush paints the colors under line art, not the lines' layer", "Behind lines");
    const QString tip = i18nc("@info:tooltip", "On line art, paints the colors layer under it");
    auto refresh = [row, resources, name, tip]() {
        const KisPaintOpPresetSP preset = resources->currentPreset();
        KisStudioChips::Chip chip;
        chip.text = name;
        chip.toolTip = tip;
        chip.on = preset && preset->settings()->getBool(settingName(), false);
        row->setChips({chip});
    };
    refresh();
    QObject::connect(row, &KisStudioChips::clicked, row, [resources, refresh](int) {
        const KisPaintOpPresetSP preset = resources->currentPreset();
        if (!preset) return;
        preset->settings()->setProperty(settingName(), !preset->settings()->getBool(settingName(), false));
        refresh();
    });
    QObject::connect(resources->resourceManager(), &KoCanvasResourceProvider::canvasResourceChanged, row, [refresh](int key) {
        if (key == KoCanvasResource::CurrentPaintOpPreset) refresh();
    });
    return row;
}
