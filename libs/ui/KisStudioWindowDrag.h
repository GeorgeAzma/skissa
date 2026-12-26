/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOWINDOWDRAG_H
#define KISSTUDIOWINDOWDRAG_H

#include <QPoint>
#include <QPointer>
#include <QRect>

class QMouseEvent;
class QWidget;

/**
 * Moves and sizes the window from something in it that is held. Dragged with the left button the window goes along, and
 * let go with the pointer at the screen's top it fills the screen, at a side that half of it (an outline shows which).
 * Dragged with the right button its far corner goes along, the pointer coming in again across the screen when it runs out of it.
 */
class KisStudioWindowDrag
{
public:
    /// \p held is what is pressed; \p corner when it lies at the window's top left, and stays under the pointer there
    KisStudioWindowDrag(QWidget *held, bool corner);
    ~KisStudioWindowDrag();

    void press(QMouseEvent *event);
    /// Whether the window is being dragged
    bool move(QMouseEvent *event);
    /// Lets go. Whether it was a drag, not a click
    bool release();

private:
    void begin();
    void moveTo(const QPoint &pos);
    void sizeTo(QMouseEvent *event);
    /// Leaves the maximized state for \p place, without showing the size it had before in between
    void restoreTo(const QRect &place);
    /// What letting go at \p pos fills; empty for nothing
    QRect target(const QPoint &pos) const;
    void showTarget(const QRect &place);

    QWidget *m_held;
    QPointer<QWidget> m_outline;
    bool m_corner;
    Qt::MouseButton m_button {Qt::NoButton};
    bool m_dragging {false};
    QPoint m_pressed;
    /// From the window's corner to the pointer
    QPoint m_offset;
    /// The window as it floats, for the way back from filling something
    QRect m_floating;
    QRect m_target;
    /// Sizing: the window as it was, how far it was pulled and where the pointer was
    QRect m_from;
    QPoint m_pulled;
    QPoint m_last;
};

#endif // KISSTUDIOWINDOWDRAG_H
