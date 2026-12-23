/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioBrushMemory.h"

#include <QAction>
#include <QPointer>

#include <KConfigGroup>
#include <KSharedConfig>

#include <KoCanvasController.h>
#include <KoToolManager.h>
#include <kactioncollection.h>
#include <brushengine/kis_paintop_preset.h>

#include "KisMainWindow.h"
#include "KisResourceServerProvider.h"
#include "KisSettingsRegistry.h"
#include "KisStudioBrushPicker.h"
#include "KisStudioSmoothing.h"
#include "KisStudioTools.h"
#include "KisViewManager.h"
#include "kis_canvas_resource_provider.h"
#include <brushengine/kis_paintop_settings.h>

namespace
{
const QString settingKey = QStringLiteral("StrokeInsideLines");

QStringList kept()
{
    return KSharedConfig::openConfig()->group(QString()).readEntry(KisStudioBrushMemory::insideLinesKey(), QStringList());
}

/// The entry of \p preset's file, up to its value
QString prefixOf(const KisPaintOpPresetSP &preset)
{
    return (preset->filename().isEmpty() ? preset->name() : preset->filename()) + QLatin1Char('\t');
}

bool setting()
{
    return KisSettingsRegistry::instance()->value(settingKey).toBool();
}

/// What \p preset does until it is given a choice of its own: the setting's, or on for one saved to paint behind lines
bool savedInsideLines(const KisPaintOpPresetSP &preset)
{
    return (preset && preset->settings() && preset->settings()->getBool(QStringLiteral("SkissaBehindLines"), false)) || setting();
}

/// Gives \p preset a choice of its own, or takes it away when it is the one it has anyway
void keepInsideLines(const KisPaintOpPresetSP &preset, bool on)
{
    const QString prefix = prefixOf(preset);
    const QStringList before = kept();
    QStringList entries;
    Q_FOREACH (const QString &entry, before) {
        if (!entry.startsWith(prefix)) entries << entry;
    }
    if (on != savedInsideLines(preset)) entries << prefix + QLatin1Char(on ? '1' : '0');
    if (entries != before) KisSettingsRegistry::writeList(KisStudioBrushMemory::insideLinesKey(), entries);
}

KisPaintOpPresetSP brushInUse(KisMainWindow *mainWindow)
{
    KisViewManager *view = mainWindow ? mainWindow->viewManager() : nullptr;
    KisCanvasResourceProvider *resources = view ? view->canvasResourceProvider() : nullptr;
    return resources ? resources->currentPreset() : nullptr;
}

bool fillToolActive(KisMainWindow *mainWindow)
{
    // a gradient is a fill too
    const QString tool = KisStudioTools::activeToolId(mainWindow);
    return tool == QLatin1String("KritaFill/KisToolFill") || tool == QLatin1String("KritaFill/KisToolGradient");
}
} // namespace

QString KisStudioBrushMemory::insideLinesKey()
{
    return QStringLiteral("StudioBrushInsideLines");
}

QString KisStudioBrushMemory::fillInsideLinesKey()
{
    return QStringLiteral("FillInsideLines");
}

bool KisStudioBrushMemory::fillInsideLines()
{
    return KisSettingsRegistry::instance()->value(fillInsideLinesKey()).toBool();
}

bool KisStudioBrushMemory::insideLines(KisPaintOpPresetSP preset)
{
    if (preset) {
        const QString prefix = prefixOf(preset);
        Q_FOREACH (const QString &entry, kept()) {
            if (entry.startsWith(prefix)) return entry.mid(prefix.size()) == QLatin1String("1");
        }
    }
    return savedInsideLines(preset);
}

void KisStudioBrushMemory::watch(KisMainWindow *mainWindow)
{
    KisViewManager *view = mainWindow ? mainWindow->viewManager() : nullptr;
    QAction *inside = mainWindow ? mainWindow->actionCollection()->action(QStringLiteral("stroke_inside_lines")) : nullptr;
    if (!view || !inside) return;
    const QPointer<KisMainWindow> window = mainWindow;
    auto showing = QSharedPointer<bool>::create(false);
    auto show = [window, inside, showing]() {
        if (!window) return;
        *showing = true;
        inside->setChecked(fillToolActive(window)                       ? fillInsideLines()
                           : KisStudioBrushPicker::paintToolActive() ? insideLines(brushInUse(window))
                                                                     : setting());
        *showing = false;
    };
    QObject::connect(inside, &QAction::toggled, inside, [window, showing](bool on) {
        if (*showing || !window) return;
        if (fillToolActive(window)) {
            KisSettingsRegistry::instance()->setValue(fillInsideLinesKey(), on);
            return;
        }
        const KisPaintOpPresetSP brush = KisStudioBrushPicker::paintToolActive() ? brushInUse(window) : nullptr;
        if (brush) keepInsideLines(brush, on);
        else KisSettingsRegistry::instance()->setValue(settingKey, on);
    });
    QObject::connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, inside, [show](const QString &id) {
        if (id == settingKey || id == insideLinesKey() || id == fillInsideLinesKey()) show();
    });
    if (KisCanvasResourceProvider *resources = view->canvasResourceProvider()) {
        QObject::connect(resources, &KisCanvasResourceProvider::sigPaintOpPresetChanged, inside, show);
    }
    if (KoToolManager *tools = KisStudioTools::manager(mainWindow)) {
        QObject::connect(tools, &KoToolManager::changedTool, inside, show);
    }
    // Krita's reload takes back the whole brush
    if (QAction *reload = mainWindow->actionCollection()->action(QStringLiteral("reload_preset_action"))) {
        QObject::connect(reload, &QAction::triggered, inside, [window]() {
            const KisPaintOpPresetSP brush = brushInUse(window);
            if (!brush) return;
            keepInsideLines(brush, savedInsideLines(brush));
            KisStudioSmoothing::forget(brush);
        });
    }
    show();
}

bool KisStudioBrushMemory::isChanged(KisPaintOpPresetSP preset)
{
    return preset && (preset->isDirty() || insideLines(preset) != savedInsideLines(preset) || KisStudioSmoothing::hasOwn(preset));
}

void KisStudioBrushMemory::reset(KisMainWindow *mainWindow, KisPaintOpPresetSP preset)
{
    if (!preset) return;
    if (mainWindow && preset == brushInUse(mainWindow)) {
        if (QAction *reload = mainWindow->actionCollection()->action(QStringLiteral("reload_preset_action"))) {
            reload->trigger();
            return;
        }
    }
    keepInsideLines(preset, setting());
    KisStudioSmoothing::forget(preset);
    // one not saved yet has nothing to go back to
    KisPaintOpPresetResourceServer *server = KisResourceServerProvider::instance()->paintOpPresetServer();
    if (server && preset->isDirty() && preset->resourceId() > -1) server->reloadResource(preset);
}
