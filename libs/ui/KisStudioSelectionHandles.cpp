/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioSelectionHandles.h"

#include <QApplication>
#include <QKeyEvent>
#include <QPointer>
#include <QTimer>

#include <cmath>

#include "KisStudioCanvasHandles.h"
#include "KisStudioSelectionAdjust.h"
#include "KisViewManager.h"
#include "canvas/kis_canvas2.h"
#include "kis_selection.h"

namespace
{
/// How long Ctrl is held before the grip shows: not at every shortcut
constexpr int heldMs = 300;

/// The grip at the corner of a selection, there while Ctrl is held: it sizes the outline, not the pixels
class Grip : public QObject
{
public:
    QPointer<KisViewManager> viewManager;
    QPointer<KisStudioSelectionAdjust> adjust;
    QPointer<KisStudioCanvasHandles> handles;
    QRectF box;
    bool dragging {false};
    QTimer held;

    Grip()
    {
        held.setSingleShot(true);
        held.setInterval(heldMs);
        connect(&held, &QTimer::timeout, this, [this]() { show(); });
        qApp->installEventFilter(this);
    }

    ~Grip() override
    {
        // the handles may outlive this: nothing of theirs calls back here once gone
        if (!handles) return;
        handles->ended = nullptr;
        handles->moved = nullptr;
        handles->released = nullptr;
        handles->end();
    }

    bool eventFilter(QObject *, QEvent *event) override
    {
        const QEvent::Type type = event->type();
        if (type == QEvent::KeyPress || type == QEvent::ShortcutOverride) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->isAutoRepeat()) return false;
            if (key->key() == Qt::Key_Control && !(key->modifiers() & (Qt::ShiftModifier | Qt::AltModifier))) held.start();
            else held.stop();
        } else if ((type == QEvent::KeyRelease && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Control) || type == QEvent::ApplicationDeactivate) {
            held.stop();
            if (!dragging) hide();
        }
        return false;
    }

    void hide()
    {
        if (handles) handles->end();
    }

    void show()
    {
        KisSelectionSP selection = viewManager && !dragging ? viewManager->selection() : nullptr;
        box = selection ? QRectF(selection->selectedExactRect()) : QRectF();
        if (box.isEmpty()) {
            hide();
            return;
        }
        if (!handles) {
            handles = KisStudioCanvasHandles::start(viewManager->canvasBase());
            if (!handles) return;
            QPointer<Grip> self(this);
            handles->ended = [this, self]() {
                if (!self) return;
                handles = nullptr;
                if (dragging && adjust) adjust->end();
                dragging = false;
            };
            handles->moved = [this, self](int, const QPointF &at, Qt::KeyboardModifiers modifiers) {
                if (!self || !handles || !adjust) return;
                if (!dragging) {
                    dragging = true;
                    adjust->begin();
                }
                // sized from the corner across; Shift keeps its proportions
                QSizeF scale(qMax(1.0, at.x() - box.left()) / box.width(), qMax(1.0, at.y() - box.top()) / box.height());
                if (modifiers & Qt::ShiftModifier) scale = QSizeF(1, 1) * std::sqrt(scale.width() * scale.height());
                adjust->resize(scale, box.topLeft());
                handles->setHandles({{QPointF(box.left() + box.width() * scale.width(), box.top() + box.height() * scale.height()), QColor()}});
            };
            handles->released = [this, self](int) {
                if (!self || !adjust) return;
                adjust->end();
                dragging = false;
                if (QGuiApplication::queryKeyboardModifiers() & Qt::ControlModifier) held.start();
                else QTimer::singleShot(0, this, [this]() { hide(); });
            };
        }
        handles->setHandles({{box.bottomRight(), QColor()}});
    }
};
}

void KisStudioSelectionHandles::attach(QObject *owner, KisViewManager *viewManager, KisStudioSelectionAdjust *adjust)
{
    if (!owner || !viewManager || !adjust) return;
    auto *grip = new Grip;
    grip->viewManager = viewManager;
    grip->adjust = adjust;
    // the strip goes with its tool
    QObject::connect(owner, &QObject::destroyed, grip, [grip]() {
        grip->hide();
        grip->deleteLater();
    });
}
