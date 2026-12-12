/* This file is part of the KDE project
 * SPDX-FileCopyrightText: 2012 Arjen Hiemstra <ahiemstra@heimr.nl>
 * SPDX-FileCopyrightText: 2021 Emmet O 'Neill <emmetoneill.pdx@gmail.com>
 * SPDX-FileCopyrightText: 2021 Eoin O 'Neill <eoinoneill1991@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "KisPopupWidgetAction.h"

#include <QCursor>
#include <QMenu>
#include <QTouchEvent>

#include <klocalizedstring.h>

#include <kis_favorite_resource_manager.h>
#include <kis_canvas2.h>
#include "kis_tool_proxy.h"
#include "kis_popup_palette.h"
#include "kis_input_manager.h"
#include "KisStudioCanvasRing.h"
#include <KoPointerEvent.h>

struct SinglePressEventEater : public QObject
{
    bool eventFilter(QObject *, QEvent *event) override {
        if (hungry && event->type() == QEvent::MouseButtonPress) {
            hungry = false;
            return true;
        }

        return false;
    }

private:
    bool hungry = true;
};


//=================================================================

KisPopupWidgetAction::KisPopupWidgetAction()
    : KisAbstractInputAction("Show Popup Widget")
{
    setName(i18n("Show Popup Widget"));
    setDescription(i18n("Show the current tool's popup widget."));
}

KisPopupWidgetAction::~KisPopupWidgetAction()
{
}

namespace {
QPoint globalOf(QEvent *event)
{
    const std::optional<QPointF> pos = KoPointerEvent::fetchGlobalPositionFromPointerEvent(event);
    return pos ? pos->toPoint() : QCursor::pos();
}
}

void KisPopupWidgetAction::begin(int shortcut, QEvent *event)
{
    KisAbstractInputAction::begin(shortcut, event);
    m_ringHeld = false;
    // the Studio's ring opens at the press: held, the release picks what the pointer went to
    if (inputManager()->toolProxy()->popupActionsMenu()) return;
    auto *ring = dynamic_cast<KisStudioCanvasRing *>(inputManager()->toolProxy()->popupWidget());
    if (!ring || ring->onScreen()) return;
    QPoint pos = eventPos(event);
    if (pos.isNull()) pos = inputManager()->canvas()->canvasWidget()->mapFromGlobal(QCursor::pos());
    inputManager()->registerPopupWidget(ring);
    ring->popup(pos);
    m_ringHeld = true;
    m_ringPress = globalOf(event);
}

void KisPopupWidgetAction::inputEvent(QEvent *event)
{
    if (!m_ringHeld) return;
    if (auto *ring = dynamic_cast<KisStudioCanvasRing *>(inputManager()->toolProxy()->popupWidget())) {
        if (ring->onScreen()) ring->hoverAt(globalOf(event));
    }
}

void KisPopupWidgetAction::end(QEvent *event)
{
    if (m_ringHeld) {
        m_ringHeld = false;
        auto *ring = dynamic_cast<KisStudioCanvasRing *>(inputManager()->toolProxy()->popupWidget());
        const QPoint at = globalOf(event);
        // a tap leaves it open for a click; a press moved away picks on release
        if (ring && ring->onScreen() && (at - m_ringPress).manhattanLength() > 12) ring->releaseAt(at);
        return;
    }
    if (QMenu *popupMenu = inputManager()->toolProxy()->popupActionsMenu()) { // Handle popup menus...
        QEvent::Type requestingEventType = event ? event->type() : QEvent::None;
        std::optional<QPointF> basePopupPos = KoPointerEvent::fetchGlobalPositionFromPointerEvent(event);

        /**
         * Opening a menu changes the focus of the windows, so we should not open it
         * inside the filtering loop. Just raise it using the timer.
         */
        QTimer::singleShot(0, this, [popupMenu, requestingEventType, basePopupPos](){
            if (popupMenu) {
                QPoint popupPos;
                QScopedPointer<SinglePressEventEater> eventEater;

                if (basePopupPos && requestingEventType == QEvent::TabletPress) {
                    eventEater.reset(new SinglePressEventEater());
                    popupMenu->installEventFilter(eventEater.data());
                    popupPos = basePopupPos->toPoint() + QPoint(10,10);
                } else if (basePopupPos) {
                    popupPos = basePopupPos->toPoint();
                } else {
                    popupPos = QCursor::pos();
                }

                popupMenu->exec(popupPos);
                popupMenu->clear();
            }
        });
    } else if (KisPopupWidgetInterface *popupWidget = inputManager()->toolProxy()->popupWidget()) { // Handle other popup widgets...
        if (!popupWidget->onScreen()) {
            QPoint pos = eventPos(event);
            if (pos.isNull()) {
                pos = inputManager()->canvas()->canvasWidget()->mapFromGlobal(QCursor::pos());
            }
            inputManager()->registerPopupWidget(popupWidget);

            /// the popup widget in not modal, so we shouldn't
            /// wrap it into a QTimer
            popupWidget->popup(pos);
        } else {
            popupWidget->dismiss();
        }
    }
}
