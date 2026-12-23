/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOKEYSETS_H
#define KISSTUDIOKEYSETS_H

#include <QHash>
#include <QKeySequence>
#include <QList>
#include <QMap>
#include <QString>

class KisMainWindow;
class KisShortcutConfiguration;

/**
 * The keys of another program, laid over the artist's own while they are on. A set gives a few commands the keys that
 * program has them on; a key it needs is borrowed from the command that had it, everything else stays. What is changed
 * while a set is on is kept with the set. Off, every key is as it was.
 *
 * The keys in use are always the ones in "Shortcuts" (kritashortcutsrc), so nothing else needs to know of sets; the
 * artist's own wait beside them.
 */
namespace KisStudioKeySets
{
/// Makes each set a switch of \p mainWindow (in Find, on a key, pinned), and puts on the one last in use
void install(KisMainWindow *mainWindow);

/// The sets, in the order they are listed
QStringList ids();
QString title(const QString &id);

/// The setting that holds the set in use; empty: none
QString settingKey();
QString active();
void setActive(const QString &id);

/// Whether the set in use changes the keys of \p command, and to what \p keys
bool gives(const QString &command, QList<QKeySequence> *keys);

/// Whether the set in use has \p key pick something: a brush's own key waits meanwhile
bool takes(const QKeySequence &key);

/// The artist's own keys, by command, without the set in use; and what they changed in set \p id
QMap<QString, QString> ownKeys();
QMap<QString, QString> changes(const QString &id);
/// Puts others in their place (an import), the set in use laid over them again
void replace(const QMap<QString, QString> &own, const QHash<QString, QMap<QString, QString>> &changes);

/// The set whose keys held on the canvas are in the input profile \p profile; empty: none
QString ofProfile(const QString &profile);
/// Makes \p held, one of \p action's keys held on the canvas, as set \p id has it; false: the set has no place for it
bool adaptHeld(const QString &id, const QString &action, KisShortcutConfiguration *held);
/// What set \p id has held for \p action besides
QList<KisShortcutConfiguration> heldBesides(const QString &id, const QString &action);
}

#endif // KISSTUDIOKEYSETS_H
