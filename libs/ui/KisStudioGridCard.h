/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOGRIDCARD_H
#define KISSTUDIOGRIDCARD_H

class KisViewManager;
class QWidget;

/// The grid's shape and size, set while looking at it: a small card above the pill's Grid button
namespace KisStudioGridCard
{
void show(KisViewManager *manager, QWidget *anchor);
}

#endif
