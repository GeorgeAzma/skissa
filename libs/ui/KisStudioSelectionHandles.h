/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KIS_STUDIO_SELECTION_HANDLES_H
#define KIS_STUDIO_SELECTION_HANDLES_H

class QObject;
class KisViewManager;
class KisStudioSelectionAdjust;

/// While a selection tool is in use, nothing lies on the picture; Ctrl held shows a grip at the selection's corner that
/// sizes the outline alone. Gone with \p owner.
namespace KisStudioSelectionHandles
{
void attach(QObject *owner, KisViewManager *viewManager, KisStudioSelectionAdjust *adjust);
}

#endif
