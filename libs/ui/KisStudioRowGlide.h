/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOROWGLIDE_H
#define KISSTUDIOROWGLIDE_H

#include <functional>

#include "kritaui_export.h"

class QAbstractItemView;
class QModelIndex;
class QString;

/**
 * The rows (or tiles) of a list glide to where they go as others come, go or are reordered, and one that is new fades
 * in. It compares what each paint shows with what the last one did, so any model works, however it tells of a change,
 * and the view knows nothing of it: a click, a drop or a scroll finds the rows where they are going.
 */
namespace KisStudioRowGlide
{
/// \p keyOf: what tells a row from the others, wherever it goes; its text if not given
KRITAUI_EXPORT void watch(QAbstractItemView *view, const std::function<QString(const QModelIndex &)> &keyOf = nullptr);
}

#endif // KISSTUDIOROWGLIDE_H
