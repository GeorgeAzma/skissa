/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOPENPANEL_H
#define KISSTUDIOPENPANEL_H

#include <QObject>

#include "kritaui_export.h"

class KisMainWindow;

/**
 * The right-click radial: a right press on the canvas with a painting tool opens a ring of what the hand needs next
 * around the pointer (undo, redo, the color under the pointer, recent brushes, the eraser, and the selection's
 * commands while there is one). Press, drag toward a slot and release picks it; a tap leaves the ring open for a click.
 * A slot's right click changes it to anything Find knows or resets it. Kept as Find keys in `StudioRadialSlots`.
 */
class KRITAUI_EXPORT KisStudioPenPanel : public QObject
{
    Q_OBJECT
public:
    explicit KisStudioPenPanel(KisMainWindow *mainWindow);
    ~KisStudioPenPanel() override;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Private;
    Private *const d;
};

#endif // KISSTUDIOPENPANEL_H
