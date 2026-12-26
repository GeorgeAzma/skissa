/* This file is part of the KDE project
 * SPDX-FileCopyrightText: 2010 Matus Talcik <matus.talcik@gmail.com>
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "HistoryDock.h"
#include <KoDocumentResourceManager.h>
#include <kis_config.h>
#include <kis_icon_utils.h>

#include "KisStudioHistoryModel.h"

#include <QDebug>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QSpacerItem>

HistoryDock::HistoryDock()
    : QDockWidget()
    , m_list(new KisStudioHistoryList(this))
{
    setWidget(m_list);
    setWindowTitle(i18n("Undo History"));
}

void HistoryDock::setCanvas(KoCanvasBase *canvas)
{
    setEnabled(canvas != 0);
    KisCanvas2 *myCanvas = dynamic_cast<KisCanvas2*>(canvas);
    KUndo2Stack *undoStack = nullptr;
    if (myCanvas
            && myCanvas->shapeController()
            && myCanvas->shapeController()->resourceManager()) {
        undoStack = myCanvas->shapeController()->resourceManager()->undoStack();
    }
    m_list->steps()->setCanvas(myCanvas, undoStack);
}

void HistoryDock::unsetCanvas()
{
    setEnabled(false);
    m_list->steps()->setCanvas(nullptr, nullptr);
}
