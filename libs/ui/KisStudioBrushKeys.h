/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOBRUSHKEYS_H
#define KISSTUDIOBRUSHKEYS_H

#include <QKeySequence>
#include <QString>

class KisMainWindow;
class QAction;
class QPoint;

/// A key of the artist's own for a brush: pressed, that brush is picked; held, only for as long (KisStudioHoldKeys). Set from the brush's right click.
class KisStudioBrushKeys
{
public:
    static const QString &key();
    static QKeySequence keyOf(const QString &presetName);
    static void setKey(const QString &presetName, const QKeySequence &sequence);
    /// Whether \p action is a brush's key
    static bool isKey(const QAction *action);
    /// The window's actions for the keys, kept in step with the setting (and its undo)
    static void install(KisMainWindow *window);
    /// A field beside \p at that takes the next key pressed; right click clears it
    static void edit(const QString &presetName, const QPoint &at, QWidget *parent);
};

#endif
