/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISLAYERCOLORNAMES_H
#define KISLAYERCOLORNAMES_H

#include <QMap>
#include <QString>

#include <kis_types.h>

#include "kritaui_export.h"

/// Settings → Layers → Color by name: a word in a layer's name gives it a color label,
/// when it is made or renamed, unless its color was picked by hand
class KRITAUI_EXPORT KisLayerColorNames
{
public:
    static const QString &key();

    /// label index → its words as typed
    static QMap<int, QString> rules();
    static void setWords(int label, const QString &words);

    /// the label a name earns, 0 when no word matches
    static int labelFor(const QString &name);

    /// a new layer: colored by its name if it has no color yet
    static void applyToNew(KisNodeSP node);
    /// a renamed layer: recolored if its color came from its old name
    static void applyToRenamed(KisNodeSP node, const QString &oldName);
};

#endif
