/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioTools.h"

#include <QTimer>

#include <KoToolManager.h>

#include "KisMainWindow.h"
#include "KisPart.h"
#include "KisViewManager.h"
#include "KisView.h"
#include "kis_canvas2.h"
#include "kis_config.h"
#include "kis_image.h"
#include "kis_selection.h"
#include "kis_selection_manager.h"

KoToolManager *KisStudioTools::manager(KisMainWindow *window)
{
    if (!window) window = KisPart::instance()->currentMainwindow();
    return window && window->viewManager() ? window->viewManager()->toolManager() : nullptr;
}

QString KisStudioTools::activeToolId(KisMainWindow *window)
{
    KoToolManager *tools = manager(window);
    return tools ? tools->activeToolId() : QString();
}

void KisStudioTools::switchTo(const QString &id, KisMainWindow *window)
{
    if (KoToolManager *tools = manager(window)) tools->switchToolRequested(id);
}

namespace
{
bool handingOver = false;
}

void KisStudioTools::handOver(const QString &id)
{
    handingOver = true;
    switchTo(id);
    handingOver = false;
}

void KisStudioTools::takeInHand(KisViewManager *manager)
{
    if (!manager || !manager->image() || !KisConfig(true).activateTransformToolAfterPaste()) return;
    // the box goes round all of it, not round what is selected of it
    if (manager->selection()) manager->selectionManager()->deselect();
    manager->image()->waitForDone();
    QTimer::singleShot(0, manager, &KisViewManager::slotActivateTransformTool);
}

bool KisStudioTools::isHandingOver()
{
    return handingOver;
}

void KisStudioTools::focusCanvas(QWidget *from)
{
    KisMainWindow *window = from ? qobject_cast<KisMainWindow *>(from->window()) : nullptr;
    if (!window) window = KisPart::instance()->currentMainwindow();
    KisView *view = window ? window->activeView() : nullptr;
    KisCanvas2 *canvas = view ? view->canvasBase() : nullptr;
    if (canvas && canvas->canvasWidget()) canvas->canvasWidget()->setFocus(Qt::OtherFocusReason);
}

void KisStudioTools::brushPicked(KisMainWindow *window)
{
    // Krita's painting tools (brush, shapes, lines, multibrush) are the ones it names KritaShape
    const QString active = activeToolId(window);
    if (active.isEmpty() || active.startsWith(QLatin1String("KritaShape/"))) return;
    switchTo(QStringLiteral("KritaShape/KisToolBrush"), window);
}
