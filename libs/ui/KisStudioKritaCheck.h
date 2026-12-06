/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef KISSTUDIOKRITACHECK_H
#define KISSTUDIOKRITACHECK_H

#include "kritaui_export.h"

#include <QPoint>
#include <QString>
#include <QVector>

#include <kis_types.h>

class KisViewManager;

/**
 * What of an image upstream Krita shows differently, asked for on purpose: Skissa's effects (lost, or kept by baking),
 * its blend modes (read as Normal, or mixed in gamma) and the modes Krita names otherwise. Each with Krita's fallback,
 * a fix where there is one, and a picture of the image as Krita would show it.
 */
namespace KisStudioKritaCheck
{
enum class Level { Error, Warning, Info };

struct Issue {
    KisNodeSP node;
    Level level {Level::Info};
    /// What it is here and what it becomes in Krita, as "Hue (OKLCH) → Normal"
    QString what;
    /// Krita leaves the node out: an effect it doesn't have
    bool lost {false};
    /// The blend mode Krita draws the node with, when it isn't the node's own
    QString kritaMode;
    /// The node's mode after a fix; empty with a fix name: the fix bakes the effect
    QString fixMode;
    /// The fix's button; empty: no fix
    QString fixName;
};

KRITAUI_EXPORT QVector<Issue> issuesOf(KisImageSP image);

/// Opens the check of \p view's image; at \p at (global, its top left) when given, else in the window's middle
KRITAUI_EXPORT void show(KisViewManager *view, const QPoint &at = QPoint());
}

#endif // KISSTUDIOKRITACHECK_H
