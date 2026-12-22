/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOREACH_H
#define KISSTUDIOREACH_H

#include <QApplication>
#include <QGuiApplication>
#include <QScreen>
#include <QWidget>

/// How near is near enough, for a thing dragged to a place and a press meant for a handle: about 3 mm on the screen,
/// whatever its density, since hands aim roughly
inline int snapReach(const QWidget *widget = nullptr)
{
    const QWidget *window = widget ? widget->window() : QApplication::activeWindow();
    const QScreen *screen = window && window->screen() ? window->screen() : QGuiApplication::primaryScreen();
    // some screens report a wrong size
    return qBound(8, qRound((screen ? screen->physicalDotsPerInch() : 96) * 3 / 25.4), 24);
}

#endif