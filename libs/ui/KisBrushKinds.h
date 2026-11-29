/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISBRUSHKINDS_H
#define KISBRUSHKINDS_H

#include <QPair>
#include <QSet>
#include <QStringList>
#include <QVector>

#include "kritaui_export.h"

/**
 * Brushes by what they are (Blend, Ink, Pencil…), worked out from their names: Krita's and Rakurri's sorting prefixes
 * ("k) Blender", "rbl) ") and words in the name. Every brush counts, hidden ones too; each kind is listed by
 * usefulness: the brushes used lately, then the ones in the user's tags, then the rest, hidden last.
 */
namespace KisBrushKinds
{
/// Each kind's key ("kind:blend") and name, in the order they are listed
KRITAUI_EXPORT QVector<QPair<QString, QString>> kinds();
/// The keys of the kinds a brush of this name is
KRITAUI_EXPORT QStringList kindsOf(const QString &name);
/// The names of the brushes of kind \p key
KRITAUI_EXPORT QSet<QString> brushes(const QString &key);
/// \p names from most to least useful
KRITAUI_EXPORT QStringList byUsefulness(const QSet<QString> &names);
}

#endif // KISBRUSHKINDS_H
