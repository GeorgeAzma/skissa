/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOGIVEWAY_H
#define KISSTUDIOGIVEWAY_H

class QWidget;

/**
 * A stroke isn't stopped by what lies over the canvas: a bar or panel it reaches turns nearly clear until the stroke
 * ends. Only how it looks changes, so neither the view nor the arrangement moves.
 */
namespace KisStudioGiveWay
{

/// A tool started (\p on) or ended a stroke on \p canvasWidget
void stroke(QWidget *canvasWidget, bool on);

}

#endif
