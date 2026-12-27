/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef KISSTARTFRAME_H
#define KISSTARTFRAME_H

#include <windows.h>

#include <cstdint>
#include <vector>

/**
 * The window seen while Skissa starts: a picture of what comes, soft at first and sharper the further the start is. It
 * runs on a thread of its own, so it moves, and can be moved, while the program loads and makes its window. Without
 * Qt: skissa.exe shows it before it loads anything (krita/skissa_main.cpp), KisStartWindow takes it off again.
 */
namespace KisStartFrame
{

struct Look {
    /// In the screen's own pixels
    int x {0};
    int y {0};
    int width {0};
    int height {0};
    /// How long the start is likely to take, in ms
    int expected {2500};
    /// 0x00RRGGBB, from the top left
    std::vector<uint32_t> pixels;
};

/// What the user did to it, as inquire() tells
enum Done { Moved = 1, Closed = 2 };

/// On screen when it returns; null if it can't be
HWND show(Look &&look);

/// The one this process shows
HWND current();

int inquire(HWND frame);

/// Sharp, and away
void finish(HWND frame);

} // namespace KisStartFrame

#endif // KISSTARTFRAME_H
