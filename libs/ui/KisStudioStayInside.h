/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOSTAYINSIDE_H
#define KISSTUDIOSTAYINSIDE_H

#include <QString>

class KisMainWindow;
class QHBoxLayout;
class QWidget;

/**
 * What a stroke stays inside of: the lines around it (`stroke_inside_lines`), what is already painted
 * (`preserve_alpha`), both or nothing. One button for the two, `studio_stay_inside`: lit while either is on, a click
 * puts back the last choice or lets go of it, and its card shows the two as pictures.
 */
namespace KisStudioStayInside
{
QString itemKey();
/// Gives \p mainWindow the button's action, once the two it stands for exist
void watch(KisMainWindow *mainWindow);
/// The two choices, for the button's card
QWidget *makeChoices(KisMainWindow *mainWindow, QWidget *parent);
/// The two as switches with icons alone, at the end of \p layout
void addSwitches(KisMainWindow *mainWindow, QHBoxLayout *layout);
}

#endif // KISSTUDIOSTAYINSIDE_H
