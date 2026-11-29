/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSETTINGSTRANSFER_H
#define KISSETTINGSTRANSFER_H

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVector>

#include "kritaui_export.h"

/**
 * Moves settings to and from a file, and to and from a regular Krita installation.
 * Only validated KisSettingsRegistry settings are transferred, never machine-specific
 * ones. A Plan lists every change before it is applied; Krita's kritarc is backed up
 * once and always replaced atomically.
 */
namespace KisSettingsTransfer
{

struct Change {
    QString id;
    QVariant from; ///< invalid if not set in the target
    QVariant to;
};

struct Plan {
    QVector<Change> changes;
    /// What is not transferred and why, one line each
    QStringList skipped;
    QString error;
    /// The user's sections and Quick from an imported file, empty if it has none
    QByteArray sections;
    /// What the user arranged from an imported file (panels, buttons, pinned items, curves, shortcuts), empty if it has
    /// none or it is the same here
    QByteArray arrangement;
};

/// The non-default, non-machine settings and the user's sections, as JSON
KRITAUI_EXPORT QByteArray exportSettings();
/// Writes \p data to \p path atomically
KRITAUI_EXPORT bool writeFile(const QString &path, const QByteArray &data, QString *error);
/// The changes importing \p data (from exportSettings()) would make here
KRITAUI_EXPORT Plan planImport(const QByteArray &data);
/// Replaces what the user arranged here with Plan::arrangement, after keeping the files it changes beside them; it takes
/// effect at the next start
KRITAUI_EXPORT bool applyArrangement(const QByteArray &data, QString *error);

/// The regular Krita installation's kritarc, or empty if there is none or it is this instance's own
KRITAUI_EXPORT QString kritaSettingsPath();
/// The changes taking Krita's settings would make here
KRITAUI_EXPORT Plan planFromKrita();

/// The regular Krita's resource folder (its brushes, bundles…), or empty if there is none or it is this one's own
KRITAUI_EXPORT QString kritaResourcesPath();
/// Copies the resources Krita has that aren't here yet into this one's resource folder: brushes, presets,
/// patterns, gradients, palettes, bundles and the like; Krita's are only read. How many files, or -1 on failure
KRITAUI_EXPORT int takeKritaResources(QString *error);
/// Tags resources here as Krita has tagged them, hides what Krita hides and turns bundles on or off as there; what
/// waits for resources just copied is done at the next start. How many changes
KRITAUI_EXPORT int takeKritaTags();
/// Does what takeKritaTags() left for the next start, once the resources are read
KRITAUI_EXPORT void takePendingKritaTags();
/// Everything the user made here in one zip at \p path: settings, what they arranged, shortcuts, resources and tags
KRITAUI_EXPORT bool backUp(const QString &path, QString *error);
/// The changes restoring the backup (or settings file) at \p path would make to the settings
KRITAUI_EXPORT Plan planRestore(const QString &path);
/// Copies the backup's resources that aren't here and tags them as in the backup; what waits for the files is done at
/// the next start. How many files, or -1 when it isn't a backup
KRITAUI_EXPORT int restoreResources(const QString &path, QString *error);
/// Where a backup is made each day, or empty for none
KRITAUI_EXPORT QString backupFolder();
KRITAUI_EXPORT void setBackupFolder(const QString &folder);
/// Today's backup's file name
KRITAUI_EXPORT QString backupFileName();
/// The day's backup into backupFolder(), if it isn't there yet; the newest few are kept
KRITAUI_EXPORT void backUpDaily();
/// Once per profile: the tags that came with the resources are put away, so the user starts from their own
KRITAUI_EXPORT void startWithoutTags();
/// Once per profile: Skissa's brush set is the one listed, the other brushes put away (the user's own kept)
KRITAUI_EXPORT void useSkissaBrushes();
/// Once: hides Krita's brushes made for one picture (stamps, texture fills, screentones, experiments), so
/// searching finds painting brushes; the brushes to add bring them back
KRITAUI_EXPORT void hideNicheBrushes();
/// The owner's pass over the shipped and imported brushes: better names, and the ones nobody needs hidden (once)
KRITAUI_EXPORT void curateBrushes();

} // namespace KisSettingsTransfer

#endif // KISSETTINGSTRANSFER_H
