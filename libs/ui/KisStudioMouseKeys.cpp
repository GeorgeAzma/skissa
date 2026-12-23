/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioMouseKeys.h"

#include <QAction>
#include <QApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPointer>
#include <QTabletEvent>
#include <QTimer>
#include <QWheelEvent>

#include <KisModernStyle.h>
#include <KoToolRegistry.h>
#include <kactioncollection.h>

#include "KisMainWindow.h"
#include "KisPart.h"
#include "KisSettingsRegistry.h"
#include "KisStudioBrushPicker.h"
#include "KisStudioItemCard.h"
#include "KisStudioRings.h"
#include "KisStudioTools.h"
#include "KisViewManager.h"
#include "kis_canvas2.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace
{

/// The buttons a hand doesn't paint or pan with
bool isSide(Qt::MouseButton button)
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

int modifiersOf(Qt::KeyboardModifiers modifiers)
{
    return int(modifiers & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier));
}

int leadOf(const QMouseEvent *event)
{
    return modifiersOf(event->modifiers()) | keyOf(event->button());
}

bool isPress(QEvent::Type type)
{
    return type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick;
}

KisMainWindow *currentWindow()
{
    return KisPart::instance()->currentMainwindow();
}

QWidget *canvasWidget()
{
    KisMainWindow *window = currentWindow();
    KisCanvas2 *canvas = window && window->viewManager() ? window->viewManager()->canvasBase() : nullptr;
    return canvas ? canvas->canvasWidget() : nullptr;
}

/// Something that is on or in use (the eraser, a tool): a button has it for as long as it is held
bool lasts(const QAction *action)
{
    return action->isCheckable() || action->objectName().startsWith(QLatin1String("studio_rail_"))
        || KoToolRegistry::instance()->contains(action->objectName());
}

bool any(const QAction *) { return true; }
bool passes(const QAction *action) { return !lasts(action); }

QAction *actionFor(const QKeySequence &sequence, bool (*wanted)(const QAction *) = any)
{
    KisMainWindow *window = currentWindow();
    if (!window) return nullptr;
    QAction *found = nullptr;
    Q_FOREACH (QAction *action, KisStudioShortcuts::allActions(window)) {
        if (!action->isEnabled() || !action->shortcuts().contains(sequence) || !wanted(action)) continue;
        // a key someone chose wins over a default on the same button
        if (KisStudioShortcuts::savedShortcutsHave(action->objectName())) return action;
        if (!found) found = action;
    }
    return found;
}

/// Whether a command is on \p lead, alone or with something done while it is held
bool isLead(int lead)
{
    KisMainWindow *window = currentWindow();
    if (!window) return false;
    Q_FOREACH (QAction *action, KisStudioShortcuts::allActions(window)) {
        Q_FOREACH (const QKeySequence &sequence, action->shortcuts()) {
            if (!sequence.isEmpty() && sequence[0] == lead) return true;
        }
    }
    return false;
}

bool s_keyUsed = false;

class SideButtons : public QObject
{
public:
    using QObject::QObject;

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (m_handing) return false;
        switch (event->type()) {
        case QEvent::MouseMove:
            if (m_held == Qt::RightButton && m_kept) handToView(static_cast<QMouseEvent *>(event));
            return false;
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::MouseButtonRelease:
        case QEvent::Wheel:
            break;
        case QEvent::TabletPress:
            penPressed(static_cast<QTabletEvent *>(event)->button());
            return false;
        case QEvent::TabletMove:
            m_penNear = true;
            return false;
        case QEvent::TabletRelease:
            m_penDown = false;
            endPending();
            return false;
        case QEvent::TabletLeaveProximity:
            m_penNear = m_penDown = false;
            return false;
        case QEvent::ShortcutOverride: {
            auto *key = static_cast<QKeyEvent *>(event);
            QKeySequence sequence;
            if (!key->isAutoRepeat() && KisStudioShortcuts::recordKey(key, &sequence) == KisStudioShortcuts::KeyPress::Shortcut) {
                m_key = sequence[0];
                m_scanCode = key->nativeScanCode();
                s_keyUsed = false;
            }
            return false;
        }
        case QEvent::KeyRelease: {
            auto *key = static_cast<QKeyEvent *>(event);
            if (!key->isAutoRepeat() && key->nativeScanCode() == m_scanCode) m_key = 0;
            return false;
        }
        case QEvent::ApplicationDeactivate:
            // what is let go now goes to another program
            m_key = 0;
            m_held = Qt::NoButton;
            endState(true);
            return false;
        default:
            return false;
        }
        auto *widget = qobject_cast<QWidget *>(watched);
        // a card recording a shortcut takes the buttons itself
        if (!widget || qobject_cast<KisStudioItemCard *>(widget->window())) return false;
        if (!KisStudioMouseKeys::isOn() && !m_held && !m_eaten) {
            // the canvas has tools on the side buttons too
            return event->type() != QEvent::Wheel && isSide(static_cast<QMouseEvent *>(event)->button());
        }
        if (event->type() == QEvent::Wheel) return wheel(widget, static_cast<QWheelEvent *>(event));
        auto *mouse = static_cast<QMouseEvent *>(event);
        return isPress(event->type()) ? press(widget, mouse) : release(mouse);
    }

private:
    void penPressed(Qt::MouseButton button)
    {
        m_penNear = true;
        m_used = true;
        if (button == Qt::LeftButton) {
            m_penDown = true;
            return;
        }
        m_penButton = button;
        m_penSince.start();
        // the pen's own button came as the mouse's first
        if (button == m_held) {
            m_held = Qt::NoButton;
            endState(true);
        }
    }

    bool press(QWidget *widget, QMouseEvent *event)
    {
        const Qt::MouseButton button = event->button();
        // or after it
        if (button == m_penButton && m_penSince.elapsed() < QApplication::doubleClickInterval()) return false;
        // its release went to another program
        if (m_held && (button == m_held || !(event->buttons() & m_held))) {
            // the same press again, on the parent of a widget that left it
            if (button == m_held && event->timestamp() == m_pressedAt) return false;
            m_held = Qt::NoButton;
            endState(true);
        }
        if (m_held) {
            m_used = true;
            return runOnPress(button, keyOf(button) ? QKeySequence(m_lead, keyOf(button)) : QKeySequence());
        }
        // a click while a key is held
        if (m_key && keyOf(button) && canvasWidget() == widget && runOnPress(button, QKeySequence(keyOf(button), m_key))) {
            s_keyUsed = true;
            return true;
        }
        // not in the middle of a stroke or a drag
        if (m_penDown || event->buttons() & ~Qt::MouseButtons(button)) return false;
        const bool side = isSide(button);
        if (!side && !KisStudioMouseKeys::takes(widget, event)) return false;
        endState(true);
        m_held = button;
        m_lead = leadOf(event);
        m_pressedAt = event->timestamp();
        m_since = inputTime();
        m_used = false;
        m_turned = 0;
        startState(actionFor(QKeySequence(m_lead), lasts));
        // the canvas may have a tool on a side button for as long as it is held, and pans with the middle one
        if (button == Qt::MiddleButton) m_kept = m_state;
        else if (side) m_kept = canvasWidget() != widget && actionFor(QKeySequence(m_lead));
        else m_kept = true;
        m_canvas = widget;
        m_pressedPos = event->pos();
        return m_kept;
    }

    bool release(QMouseEvent *event)
    {
        const Qt::MouseButton button = event->button();
        if (button == m_eaten) {
            m_eaten = Qt::NoButton;
            return true;
        }
        if (button == Qt::LeftButton) endPending();
        if (!m_held || button != m_held) return false;
        m_held = Qt::NoButton;
        const bool tap = !m_used && inputTime() - m_since < KisModernStyle::holdInterval();
        QAction *tapped = tap ? actionFor(QKeySequence(m_lead), passes) : nullptr;
        const bool plainRight = m_lead == Qt::Key_Context2;
        // tapped with nothing else on it, it stays on, as with a key
        const bool stays = tap && !tapped && !plainRight;
        if (m_state && !stays && (m_penDown || event->buttons() & Qt::LeftButton || KisModernStyle::pointerHeld())) m_ending = true;
        else endState(!stays);
        if (tapped) run(tapped);
        else if (tap && plainRight) rightTap(event->globalPos());
        return !isSide(button) && m_kept;
    }

    /**
     * A mouse that only moves the view turns it with a right drag. The canvas gets the press once it is one, not
     * before: with a pen near, the button is held for the pen.
     */
    void handToView(const QMouseEvent *event)
    {
        if (!m_canvas || !penOnlyPaints() || m_penNear || (m_lead & int(Qt::KeyboardModifierMask))) return;
        const QPoint pos = m_canvas->mapFromGlobal(event->globalPos());
        if ((pos - m_pressedPos).manhattanLength() < 8) return;
        m_kept = false;
        m_used = true;
        endState(true);
        QMouseEvent press(QEvent::MouseButtonPress, m_pressedPos, m_canvas->mapToGlobal(m_pressedPos), Qt::RightButton,
                          Qt::RightButton, event->modifiers());
        m_handing = true;
        QApplication::sendEvent(m_canvas, &press);
        m_handing = false;
    }

    bool wheel(QWidget *widget, QWheelEvent *event)
    {
        const int delta = event->angleDelta().y() ? event->angleDelta().y() : event->angleDelta().x();
        if (m_held && !(event->buttons() & m_held)) {
            m_held = Qt::NoButton;
            endState(true);
        }
        if (!delta) return false;
        QKeySequence sequence;
        if (m_held) {
            sequence = QKeySequence(m_lead, wheelKey(delta));
        } else if (canvasWidget() == widget) {
            if (m_key) sequence = QKeySequence(wheelKey(delta), m_key);
            else if (const int modifiers = modifiersOf(event->modifiers())) sequence = QKeySequence(modifiers | wheelKey(delta));
        }
        QAction *action = sequence.isEmpty() ? nullptr : actionFor(sequence);
        if (!action) return false;
        // or it goes on to the parents, once for each
        event->accept();
        m_used = true;
        if (!m_held && m_key) s_keyUsed = true;
        if ((delta > 0) != (m_turned > 0)) m_turned = 0;
        m_turned += delta;
        for (; qAbs(m_turned) >= QWheelEvent::DefaultDeltasPerStep; m_turned -= delta > 0 ? QWheelEvent::DefaultDeltasPerStep : -QWheelEvent::DefaultDeltasPerStep) {
            run(action);
        }
        return true;
    }

    bool runOnPress(Qt::MouseButton button, const QKeySequence &sequence)
    {
        QAction *action = sequence.isEmpty() ? nullptr : actionFor(sequence);
        if (!action) return false;
        m_eaten = button;
        run(action);
        return true;
    }

    /// Once the event is through: the canvas first lets go of what the button held
    void run(QAction *action)
    {
        if (action) QTimer::singleShot(0, action, &QAction::trigger);
    }

    void startState(QAction *action)
    {
        m_state = action;
        if (!action) return;
        m_wasOn = action->isChecked();
        m_toolBefore = KisStudioTools::activeToolId();
        m_toolGiven.clear();
        // one already on stays as it is
        if (action->isCheckable() && m_wasOn) {
            m_state = nullptr;
            return;
        }
        QTimer::singleShot(0, this, [this, held = m_state]() {
            if (!held) return;
            held->trigger();
            if (m_state == held) m_toolGiven = KisStudioTools::activeToolId();
        });
    }

    /// Lets go of what the button had on: \p back turns it off again, or returns to the tool before
    void endState(bool back)
    {
        m_ending = false;
        QPointer<QAction> held = m_state;
        m_state = nullptr;
        if (!held || !back) return;
        QTimer::singleShot(0, this, [held, wasOn = m_wasOn, before = m_toolBefore, given = m_toolGiven]() {
            const QString tool = KisStudioTools::activeToolId();
            if (!before.isEmpty() && tool != before) {
                // one picked some other way meanwhile stays
                if (given.isEmpty() || tool == given) KisStudioTools::switchTo(before);
            } else if (held && held->isCheckable() && held->isChecked() != wasOn) {
                held->trigger();
            }
        });
    }

    /// The stroke that outlasted the button is done
    void endPending()
    {
        if (m_ending) endState(true);
    }

    static bool penOnlyPaints()
    {
        return KisSettingsRegistry::instance()->value(QStringLiteral("PenOnlyPaints")).toBool();
    }

    /// The right button's own tap: the ring, or undo for a mouse that only moves the view
    static void rightTap(const QPoint &global)
    {
        KisMainWindow *window = currentWindow();
        if (!window) return;
        if (penOnlyPaints()) {
            QAction *undo = window->actionCollection()->action(QStringLiteral("edit_undo"));
            if (undo) QTimer::singleShot(0, undo, &QAction::trigger);
        } else if (KisStudioRings *rings = window->studioRings()) {
            QTimer::singleShot(0, rings, [rings, global]() { rings->rightTap(global); });
        }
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

    Qt::MouseButton m_held {Qt::NoButton};
    /// The key it is written as, with the modifiers it was pressed with
    int m_lead {0};
    ulong m_pressedAt {0};
    qint64 m_since {0};
    /// Something was done with it held, so letting it go isn't a tap
    bool m_used {false};
    /// Its press was not passed on, so its release isn't either
    bool m_kept {false};
    /// A button whose press ran a command: its release is no one else's
    Qt::MouseButton m_eaten {Qt::NoButton};
    int m_turned {0};
    /// The key held, with its modifiers
    int m_key {0};
    quint32 m_scanCode {0};
    /// What the button has on while it is held, and what was before
    QPointer<QAction> m_state;
    bool m_wasOn {false};
    QString m_toolBefore;
    QString m_toolGiven;
    /// The button is up, the stroke made with it isn't
    bool m_ending {false};
    /// Where it was pressed, and whether that press is on its way to the canvas after all
    QPointer<QWidget> m_canvas;
    QPoint m_pressedPos;
    bool m_handing {false};
    bool m_penNear {false};
    bool m_penDown {false};
    /// The pen's side button pressed last, which comes as the mouse's too
    Qt::MouseButton m_penButton {Qt::NoButton};
    QElapsedTimer m_penSince;
};

} // namespace

void KisStudioMouseKeys::install()
{
    qApp->installEventFilter(new SideButtons(qApp));
}

bool KisStudioMouseKeys::keyUsed()
{
    return s_keyUsed;
}

QString KisStudioMouseKeys::settingKey()
{
    return QStringLiteral("StudioMouseKeys");
}

bool KisStudioMouseKeys::isOn()
{
    return KisSettingsRegistry::instance()->value(settingKey()).toBool();
}

bool KisStudioMouseKeys::takes(const QWidget *widget, const QMouseEvent *event)
{
    if (!isOn()) return false;
    const Qt::MouseButton button = event->button();
    if ((button != Qt::RightButton && button != Qt::MiddleButton) || event->buttons() != button) return false;
    // a pen's side buttons come as these too, and are the input profile's
    if (event->source() != Qt::MouseEventNotSynthesized || !widget || widget != canvasWidget()) return false;
    if (button == Qt::RightButton && !KisStudioBrushPicker::paintToolActive()) return false;
    return isLead(leadOf(event));
}

bool KisStudioMouseKeys::isMouse(const QKeySequence &sequence)
{
    if (sequence.isEmpty()) return false;
    switch (sequence[0] & ~int(Qt::KeyboardModifierMask)) {
    case Qt::Key_Back:
    case Qt::Key_Forward:
    case Qt::Key_LaunchG:
    case Qt::Key_LaunchH:
    case Qt::Key_Context1:
    case Qt::Key_Context2:
    case Qt::Key_ChannelUp:
    case Qt::Key_ChannelDown:
        return true;
    default:
        return false;
    }
}

bool KisStudioMouseKeys::Recorder::take(const QEvent *event, QKeySequence *sequence)
{
    *sequence = QKeySequence();
    if (event->type() == QEvent::Wheel) {
        auto *wheel = static_cast<const QWheelEvent *>(event);
        const int turn = wheel->angleDelta().y() ? wheel->angleDelta().y() : wheel->angleDelta().x();
        const int modifiers = modifiersOf(wheel->modifiers());
        if (!m_lead && !m_key && !modifiers) return false;
        if (!turn) return true;
        if (m_lead) *sequence = QKeySequence(m_lead, wheelKey(turn));
        else if (m_key) *sequence = QKeySequence(wheelKey(turn), m_key);
        else *sequence = QKeySequence(modifiers | wheelKey(turn));
    } else if (isPress(event->type())) {
        auto *mouse = static_cast<const QMouseEvent *>(event);
        const int button = keyOf(mouse->button());
        if (!button) return false;
        if (m_lead) *sequence = QKeySequence(m_lead, button);
        else if (m_key) *sequence = QKeySequence(button, m_key);
        else m_lead = leadOf(mouse);
    } else if (event->type() == QEvent::MouseButtonRelease) {
        const int button = keyOf(static_cast<const QMouseEvent *>(event)->button());
        if (!m_lead || button != (m_lead & ~int(Qt::KeyboardModifierMask))) return false;
        *sequence = QKeySequence(m_lead);
    } else if (event->type() == QEvent::KeyRelease) {
        auto *key = static_cast<const QKeyEvent *>(event);
        if (!m_key || key->isAutoRepeat() || KisStudioShortcuts::isModifierKey(key->key())) return false;
        *sequence = QKeySequence(m_key);
    } else {
        return false;
    }
    if (!sequence->isEmpty()) reset();
    return true;
}
