/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOSYMMETRYMENU_H
#define KISSTUDIOSYMMETRYMENU_H

class KisMainWindow;
class QMenu;

namespace KisStudioSymmetryMenu
{
/// The menu with the symmetry modes and their settings, one per window
QMenu *of(KisMainWindow *mainWindow);
}

#endif // KISSTUDIOSYMMETRYMENU_H
