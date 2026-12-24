/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include <kis_assistant_tool.h>

#include <kactioncollection.h>
#include <klocalizedstring.h>

#include <KisModernStyle.h>
#include <KoViewConverter.h>
#include <canvas/kis_canvas2.h>
#include <kis_coordinates_converter.h>
#include <kis_painting_assistants_decoration.h>
#include <kis_undo_adapter.h>
#include <KisViewManager.h>

#include "EditAssistantsCommand.h"

// A guide's own commands on its right click, over one of its handles or its box: what the box's buttons did
QMenu *KisAssistantTool::popupActionsMenu()
{
    if (!m_canvas || !m_canvas->paintingAssistantsDecoration()) return nullptr;
    KisPaintingAssistantsDecorationSP decoration = m_canvas->paintingAssistantsDecoration();
    const AssistantEditorData &editor = decoration->globalEditorWidgetData;
    const KisCoordinatesConverter *converter = m_canvas->coordinatesConverter();
    const QTransform toWidget = converter->documentToWidgetTransform();
    const QPointF at = toWidget.map(m_hoverPoint);

    KisPaintingAssistantSP hit;
    double nearest = m_handleMaxDist;
    Q_FOREACH (KisPaintingAssistantSP assistant, decoration->assistants()) {
        QList<KisPaintingAssistantHandleSP> handles = assistant->handles();
        handles.append(assistant->sideHandles());
        Q_FOREACH (const KisPaintingAssistantHandleSP handle, handles) {
            const double distance = KisPaintingAssistant::norm2(at - toWidget.map(QPointF(*handle)));
            if (distance < nearest) {
                nearest = distance;
                hit = assistant;
            }
        }
        if (!assistant->isAssistantComplete() || !editor.widgetActivated || assistant != decoration->selectedAssistant()) continue;
        const QPointF box = toWidget.map(assistant->viewportConstrainedEditorPosition(converter, editor.boundingSize))
            + QPointF(editor.widgetOffset, editor.widgetOffset);
        if (QRectF(box, editor.boundingSize).contains(at)) hit = assistant;
    }
    // or on its lines
    if (!hit) {
        const QList<KisPaintingAssistantSP> all = decoration->assistants();
        for (int i = all.size() - 1; i >= 0 && !hit; i--) {
            if (all[i]->isAssistantComplete() && all[i]->isOnLines(at, 5)) hit = all[i];
        }
    }
    if (!hit) return nullptr;
    assistantSelected(hit);

    m_popupMenu.reset(new QMenu());
    QMenu *menu = m_popupMenu.data();
    QAction *snap = menu->addAction(i18nc("a guide lines are pulled onto", "Snap"));
    snap->setCheckable(true);
    snap->setChecked(hit->isSnappingActive());
    connect(snap, &QAction::toggled, this, [this, hit](bool on) {
        hit->setSnappingActive(on);
        hit->uncache();
        m_canvas->updateCanvas();
    });
    QAction *lock = menu->addAction(i18nc("a guide kept from being moved", "Lock"));
    lock->setCheckable(true);
    lock->setChecked(hit->isLocked());
    connect(lock, &QAction::toggled, this, [this, hit](bool on) {
        hit->setLocked(on);
        m_canvas->updateCanvas();
    });
    menu->addSeparator();
    connect(menu->addAction(i18nc("make a copy of the guide", "Duplicate")), &QAction::triggered, this, [this, hit]() {
        KisPaintingAssistantsDecorationSP decoration = m_canvas->paintingAssistantsDecoration();
        const QList<KisPaintingAssistantSP> before = KisPaintingAssistant::cloneAssistantList(decoration->assistants());
        QMap<KisPaintingAssistantHandleSP, KisPaintingAssistantHandleSP> handleMap;
        KisPaintingAssistantSP copy = hit->clone(handleMap);
        copy->copySharedData(hit);
        // beside the original, a little down and to the right on the screen
        const QPointF step = m_canvas->viewConverter()->viewToDocument(QPointF(24, 24))
            - m_canvas->viewConverter()->viewToDocument(QPointF(0, 0));
        QList<KisPaintingAssistantHandleSP> handles = copy->handles();
        handles.append(copy->sideHandles());
        Q_FOREACH (KisPaintingAssistantHandleSP handle, handles) *handle = QPointF(*handle) + step;
        copy->uncache();
        decoration->addAssistant(copy);
        const QList<KisPaintingAssistantSP> after = decoration->assistants();
        m_canvas->viewManager()->undoAdapter()->addCommand(new EditAssistantsCommand(
            m_canvas, before, KisPaintingAssistant::cloneAssistantList(after), EditAssistantsCommand::ADD, after.indexOf(copy)));
        m_handles = decoration->handles();
        assistantSelected(copy);
        m_canvas->updateCanvas();
    });
    connect(menu->addAction(i18nc("a color for this guide alone", "Own color…")), &QAction::triggered, this, [this, hit]() {
        assistantSelected(hit);
        if (!m_options.useCustomAssistantColor->isChecked()) m_options.useCustomAssistantColor->click();
        m_options.customAssistantColorButton->click();
    });
    QAction *remove = menu->addAction(i18nc("remove the guide", "Delete"));
    remove->setEnabled(!hit->isLocked());
    connect(remove, &QAction::triggered, this, [this, hit]() {
        m_origAssistantList = KisPaintingAssistant::cloneAssistantList(m_canvas->paintingAssistantsDecoration()->assistants());
        removeAssistant(hit);
        m_canvas->updateCanvas();
    });
    return menu;
}

void KisAssistantTool::setHandlesOnly(bool on)
{
    if (!m_canvas || !m_canvas->paintingAssistantsDecoration() || m_handlesOnly == on) return;
    KisPaintingAssistantsDecorationSP decoration = m_canvas->paintingAssistantsDecoration();
    m_handlesOnly = on;
    if (on) {
        // its options hold the guides' settings, and are made only when asked for
        optionWidgets();
        // the chosen guide's box is its grip and its eye; the rest is on its right click
        for (QCheckBox *hidden : {m_options.showLock, m_options.showDuplicate, m_options.showDelete}) hidden->setChecked(false);
        for (QCheckBox *shown : {m_options.showMove, m_options.showSnap}) shown->setChecked(true);
        m_newAssistant.clear();
        m_internalMode = MODE_EDITING;
        decoration->activateAssistantsEditor();
        decoration->setHandleSize(m_handleSize);
        m_handles = decoration->handles();
        updateToolOptionsUI();
    } else {
        decoration->deactivateAssistantsEditor();
    }
    m_canvas->updateCanvas();
}

bool KisAssistantTool::isOnGuide(const QPointF &documentPoint, bool linesToo)
{
    if (!m_canvas || !m_canvas->paintingAssistantsDecoration()) return false;
    KisPaintingAssistantsDecorationSP decoration = m_canvas->paintingAssistantsDecoration();
    m_hoverPoint = documentPoint;
    const KisCoordinatesConverter *converter = m_canvas->coordinatesConverter();
    const QTransform toWidget = converter->documentToWidgetTransform();
    const QPointF at = toWidget.map(documentPoint);
    const AssistantEditorData &editor = decoration->globalEditorWidgetData;
    Q_FOREACH (KisPaintingAssistantSP assistant, decoration->assistants()) {
        if (!assistant->isAssistantComplete()) continue;
        if (assistant == decoration->selectedAssistant()) {
            const QPointF box = toWidget.map(assistant->viewportConstrainedEditorPosition(converter, editor.boundingSize))
                + QPointF(editor.widgetOffset, editor.widgetOffset);
            if (QRectF(box, editor.boundingSize).contains(at)) return true;
        }
        if (linesToo && assistant->isOnLines(at, 5)) return true;
        if (assistant->isLocked()) continue;
        Q_FOREACH (const KisPaintingAssistantHandleSP handle, assistant->handles() + assistant->sideHandles()) {
            if (KisPaintingAssistant::norm2(at - toWidget.map(QPointF(*handle))) < m_handleMaxDist) return true;
        }
    }
    return false;
}

void KisAssistantTool::layGuide(const QString &type, bool replace)
{
    KisPaintingAssistantFactory *factory = KisPaintingAssistantFactoryRegistry::instance()->get(type);
    if (!factory || !m_canvas || !m_canvas->paintingAssistantsDecoration()) return;
    optionWidgets();
    KisPaintingAssistantsDecorationSP decoration = m_canvas->paintingAssistantsDecoration();
    m_origAssistantList = KisPaintingAssistant::cloneAssistantList(decoration->assistants());
    KisPaintingAssistantSP old = replace ? decoration->selectedAssistant() : KisPaintingAssistantSP();

    const QTransform toDocument = m_canvas->coordinatesConverter()->documentToWidgetTransform().inverted();
    const QRectF view(m_canvas->canvasWidget()->rect());
    const qreal side = qMin(view.width(), view.height()) / 4;
    QPointF middle = view.center();
    // beside the ones laid there before
    Q_FOREACH (KisPaintingAssistantSP other, decoration->assistants()) {
        if (other != old && other->id() == type) middle += QPointF(KisModernStyle::space4, 2 * KisModernStyle::space4);
    }
    const bool boxed = type != QLatin1String("spline") && type != QLatin1String("two point") && !type.endsWith(QLatin1String("ruler"));
    const QPointF reach(side, boxed ? side * 0.7 : 0);

    m_newAssistant = toQShared(factory->createPaintingAssistant());
    if (m_newAssistant->canBeLocal()) m_newAssistant->setLocal(m_options.localAssistantCheckbox->isChecked());
    m_newAssistant->setAssistantGlobalColorCache(decoration->globalAssistantsColor());
    if (m_newAssistant->numHandles() <= 1) {
        m_newAssistant->addHandle(new KisPaintingAssistantHandle(toDocument.map(middle)), HandleType::NORMAL);
    } else {
        m_newAssistant->addHandle(new KisPaintingAssistantHandle(toDocument.map(middle - reach)), HandleType::NORMAL);
        m_newAssistant->addHandle(new KisPaintingAssistantHandle(toDocument.map(middle + reach)), HandleType::NORMAL);
        completeNewAssistant(m_newAssistant);
    }
    // the guides are seen when one is laid
    if (!decoration->assistantVisibility()) {
        if (QAction *show = m_canvas->viewManager()->actionCollection()->action(QStringLiteral("view_toggle_painting_assistants"))) show->trigger();
    }
    decoration->setVisible(true);
    if (old) decoration->removeAssistant(old);
    addAssistant(bool(old));
    m_canvas->updateCanvas();
}

void KisAssistantTool::removeChosenGuide()
{
    if (!m_canvas || !m_canvas->paintingAssistantsDecoration()) return;
    KisPaintingAssistantSP chosen = m_canvas->paintingAssistantsDecoration()->selectedAssistant();
    if (!chosen) return;
    m_origAssistantList = KisPaintingAssistant::cloneAssistantList(m_canvas->paintingAssistantsDecoration()->assistants());
    removeAssistant(chosen);
    m_canvas->updateCanvas();
}
