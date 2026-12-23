/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioMouseKeys.h"

#include <QAction>
#include <QApplication>
#include <QDateTime>
#include <QMouseEvent>
#include <QPointer>
#include <QTimer>
#include <QWheelEvent>

#include <KisModernStyle.h>

#include "KisMainWindow.h"
#include "KisPart.h"
#include "KisStudioItemCard.h"
#include "KisViewManager.h"
#include "kis_canvas2.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace
{

/// The buttons that can be held for more: those a hand doesn't paint or pan with
bool leads(Qt::MouseButton button)
{
    return button == Qt::XButton1 || button == Qt::XButton2 || button == Qt::ExtraButton3 || button == Qt::ExtraButton4;
}

int keyOf(Qt::MouseButton button)
{
    switch (button) {
    case Qt::XButton1: return Qt::Key_Back;
    case Qt::XButton2: return Qt::Key_Forward;
    case Qt::ExtraButton3: return Qt::Key_LaunchG;
    case Qt::ExtraButton4: return Qt::Key_LaunchH;
    case Qt::MiddleButton: return Qt::Key_Context1;
    case Qt::RightButton: return Qt::Key_Context2;
    default: return 0;
    }
}

int wheelKey(int delta)
{
    return delta > 0 ? Qt::Key_ChannelUp : Qt::Key_ChannelDown;
}

int leadOf(const QMouseEvent *event)
{
    return int(event->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier)) | keyOf(event->button());
}

bool isPress(QEvent::Type type)
{
    return type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick;
}

QAction *actionFor(const QKeySequence &sequence)
{
    KisMainWindow *window = KisPart::instance()->currentMainwindow();
    if (!window) return nullptr;
    QAction *found = nullptr;
    Q_FOREACH (QAction *action, KisStudioShortcuts::allActions(window)) {
        if (!action->isEnabled() || !action->shortcuts().contains(sequence)) continue;
        // a key someone chose wins over a default on the same button
        if (KisStudioShortcuts::savedShortcutsHave(action->objectName())) return action;
        if (!found) found = action;
    }
    return found;
}

class SideButtons : public QObject
{
public:
    using QObject::QObject;

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseButtonRelease:
        case QEvent::Wheel:
            break;
        case QEvent::TabletPress:
            m_used = true;
            return false;
        default:
            return false;
        }
        auto *widget = qobject_cast<QWidget *>(watched);
        // a card recording a shortcut takes the buttons itself
        if (!widget || qobject_cast<KisStudioItemCard *>(widget->window())) return false;
        if (event->type() == QEvent::Wheel) return wheel(static_cast<QWheelEvent *>(event));
        auto *mouse = static_cast<QMouseEvent *>(event);
        return isPress(event->type()) ? press(widget, mouse) : release(mouse);
    }

private:
    bool press(QWidget *widget, QMouseEvent *event)
    {
        const Qt::MouseButton button = event->button();
        // its release went to another program
        if (m_held && (button == m_held || !(event->buttons() & m_held))) {
            // the same press again, on the parent of a widget that left it
            if (button == m_held && event->timestamp() == m_pressedAt) return false;
            m_held = Qt::NoButton;
        }
        if (m_held) {
            m_used = true;
            QAction *action = keyOf(button) ? actionFor(QKeySequence(m_lead, keyOf(button))) : nullptr;
            if (!action) return false;
            m_eaten = button;
            run(action);
            return true;
        }
        // not in the middle of a stroke or a drag
        if (!leads(button) || (event->buttons() & ~Qt::MouseButtons(button))) return false;
        m_held = button;
        m_lead = leadOf(event);
        m_pressedAt = event->timestamp();
        m_since = inputTime();
        m_used = false;
        m_turned = 0;
        // the canvas may have a tool on it for as long as it is held
        return !isCanvas(widget) && actionFor(QKeySequence(m_lead));
    }

    bool release(QMouseEvent *event)
    {
        const Qt::MouseButton button = event->button();
        if (button == m_eaten) {
            m_eaten = Qt::NoButton;
            return true;
        }
        if (!m_held || button != m_held) return false;
        m_held = Qt::NoButton;
        if (!m_used && inputTime() - m_since < KisModernStyle::holdInterval()) run(actionFor(QKeySequence(m_lead)));
        return false;
    }

    bool wheel(QWheelEvent *event)
    {
        if (!m_held) return false;
        if (!(event->buttons() & m_held)) {
            m_held = Qt::NoButton;
            return false;
        }
        const int delta = event->angleDelta().y() ? event->angleDelta().y() : event->angleDelta().x();
        if (!delta) return false;
        QAction *action = actionFor(QKeySequence(m_lead, wheelKey(delta)));
        if (!action) return false;
        // or it goes on to the parents, once for each
        event->accept();
        m_used = true;
        if ((delta > 0) != (m_turned > 0)) m_turned = 0;
        m_turned += delta;
        for (; qAbs(m_turned) >= QWheelEvent::DefaultDeltasPerStep; m_turned -= delta > 0 ? QWheelEvent::DefaultDeltasPerStep : -QWheelEvent::DefaultDeltasPerStep) {
            run(action);
        }
        return true;
    }

    /// Once the event is through: the canvas first lets go of what the button held
    void run(QAction *action)
    {
        if (action) QTimer::singleShot(0, action, &QAction::trigger);
    }

    /// When the button itself moved, in ms: a busy moment before the program gets to it must not make a tap a hold
    static qint64 inputTime()
    {
#ifdef Q_OS_WIN
        return qint64(quint32(GetMessageTime()));
#else
        return QDateTime::currentMSecsSinceEpoch();
#endif
    }

    static bool isCanvas(QWidget *widget)
    {
        KisMainWindow *window = KisPart::instance()->currentMainwindow();
        KisCanvas2 *canvas = window && window->viewManager() ? window->viewManager()->canvasBase() : nullptr;
        return canvas && canvas->canvasWidget() == widget;
    }

    Qt::MouseButton m_held {Qt::NoButton};
    /// The key it is written as, with the modifiers it was pressed with
    int m_lead {0};
    ulong m_pressedAt {0};
    qint64 m_since {0};
    /// Something was done with it held, so letting it go isn't a tap
    bool m_used {false};
    /// A button whose press ran a command: its release is no one else's
    Qt::MouseButton m_eaten {Qt::NoButton};
    int m_turned {0};
};

} // namespace

void KisStudioMouseKeys::install()
{
    qApp->installEventFilter(new SideButtons(qApp));
}

bool KisStudioMouseKeys::isMouse(const QKeySequence &sequence)
{
    if (sequence.isEmpty()) return false;
    const int key = sequence[0] & ~int(Qt::KeyboardModifierMask);
    return key == Qt::Key_Back || key == Qt::Key_Forward || key == Qt::Key_LaunchG || key == Qt::Key_LaunchH;
}

bool KisStudioMouseKeys::Recorder::take(const QEvent *event, QKeySequence *sequence)
{
    *sequence = QKeySequence();
    if (event->type() == QEvent::Wheel) {
        if (!m_lead) return false;
        const QPoint delta = static_cast<const QWheelEvent *>(event)->angleDelta();
        const int turn = delta.y() ? delta.y() : delta.x();
        if (turn) *sequence = QKeySequence(m_lead, wheelKey(turn));
    } else if (isPress(event->type())) {
        auto *mouse = static_cast<const QMouseEvent *>(event);
        if (m_lead) {
            if (!keyOf(mouse->button())) return false;
            *sequence = QKeySequence(m_lead, keyOf(mouse->button()));
        } else {
            if (!leads(mouse->button())) return false;
            m_lead = leadOf(mouse);
        }
    } else if (event->type() == QEvent::MouseButtonRelease) {
        if (!m_lead || !leads(static_cast<const QMouseEvent *>(event)->button())) return false;
        *sequence = QKeySequence(m_lead);
    } else {
        return false;
    }
    if (!sequence->isEmpty()) m_lead = 0;
    return true;
}
