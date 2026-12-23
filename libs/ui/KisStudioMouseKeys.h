/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOMOUSEKEYS_H
#define KISSTUDIOMOUSEKEYS_H

#include <QKeySequence>

class QEvent;

/**
 * Commands on a mouse's side buttons. Qt's shortcuts hold keys only, so a side button is written as the Back or
 * Forward key, and what is done while it is held (the wheel, a click, the other side button) as a second key after it.
 */
namespace KisStudioMouseKeys
{
/// Runs the commands: a tap of a side button on its release, anything done with it held at once
void install();

/// Whether \p sequence is made with the mouse
bool isMouse(const QKeySequence &sequence);

/// Takes a side button and what is done while it is held, for whoever records a shortcut
class Recorder
{
public:
    /// Whether \p event is part of one; \p sequence is set when it is complete
    bool take(const QEvent *event, QKeySequence *sequence);
    void reset() { m_lead = 0; }

private:
    int m_lead {0};
};
}

#endif // KISSTUDIOMOUSEKEYS_H
