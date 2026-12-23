/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOMOUSEKEYS_H
#define KISSTUDIOMOUSEKEYS_H

#include <QKeySequence>
#include <QString>

class QEvent;
class QMouseEvent;
class QWidget;

/**
 * Commands on the mouse, by one rule: a button, a key or a modifier is held, and the wheel or a click meanwhile runs a
 * command. A button alone has what lasts (the eraser, a tool) for as long as it is held, and runs any other command
 * when tapped; both can be on one button.
 *
 * Qt's shortcuts hold keys only, so a button is written as a key, and what is done while it is held as a second key
 * after it. With a key held it is the other way round ("Channel Up, B"): Qt waits for a second key after a sequence's
 * first, so B would no longer be a shortcut of its own.
 */
namespace KisStudioMouseKeys
{
/// Runs the commands: a tap on its release, anything done with something held at once
void install();

/// The setting that has the mouse's shortcuts on
QString settingKey();
bool isOn();

/// Whether a press of the right or middle button on \p widget is a command's, not the canvas's or the ring's
bool takes(const QWidget *widget, const QMouseEvent *event);

/// Whether the key held last ran a command with the wheel or a click: letting it go takes nothing back
bool keyUsed();

/// Whether \p sequence is made with the mouse
bool isMouse(const QKeySequence &sequence);

/// Takes a button or a key and what is done while it is held, for whoever records a shortcut
class Recorder
{
public:
    /// Whether \p event is part of one; \p sequence is set when it is complete
    bool take(const QEvent *event, QKeySequence *sequence);
    /// \p key went down: complete when it is let go, unless the wheel or a click comes first
    void hold(const QKeySequence &key) { m_key = key.isEmpty() ? 0 : key[0]; }
    void reset() { m_lead = m_key = 0; }

private:
    int m_lead {0};
    int m_key {0};
};
}

#endif // KISSTUDIOMOUSEKEYS_H
