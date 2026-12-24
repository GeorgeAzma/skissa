/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisGlassInk.h"

#include <QGuiApplication>
#include <QPalette>

#include <cmath>

namespace
{
/// The least contrast text of this size reads at (WCAG AA)
constexpr qreal leastContrast = 4.5;

qreal tintOverDark = 1;
qreal tintOverBright = 1;

qreal toLinear(qreal value)
{
    return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
}

qreal luminance(qreal r, qreal g, qreal b)
{
    return 0.2126 * toLinear(r) + 0.7152 * toLinear(g) + 0.0722 * toLinear(b);
}
}

void KisGlassInk::setTint(qreal overDark, qreal overBright)
{
    tintOverDark = overDark;
    tintOverBright = overBright;
}

QColor KisGlassInk::readable(QColor ink, QColor window)
{
    if (tintOverDark >= 1 && tintOverBright >= 1) return ink;
    if (!window.isValid()) window = QGuiApplication::palette().color(QPalette::Window);
    // every row of a list asks for the same few
    struct Answer {
        QRgb ink {0}, window {0};
        qreal overDark {-1}, overBright {-1}, alpha {1};
    };
    thread_local Answer last[2];
    const bool light = ink.lightnessF() >= 0.5;
    Answer &answer = last[light];
    if (answer.ink != ink.rgba() || answer.window != window.rgb() || answer.overDark != tintOverDark || answer.overBright != tintOverBright) {
        // the glass mixes the theme's color and the picture in perceived lightness, the cube root of light
        const qreal tint = std::cbrt(luminance(window.redF(), window.greenF(), window.blueF()));
        const qreal picture = light ? 1 : 0;
        const qreal strength = tintOverDark + (tintOverBright - tintOverDark) * qAbs(picture - tint);
        const qreal ground = std::pow(picture + (tint - picture) * strength, 3);
        const qreal gray = ground <= 0.0031308 ? ground * 12.92 : 1.055 * std::pow(ground, 1 / 2.4) - 0.055;
        auto contrast = [&](qreal alpha) {
            auto over = [&](qreal value) { return gray + (value - gray) * alpha; };
            const qreal text = luminance(over(ink.redF()), over(ink.greenF()), over(ink.blueF()));
            return (qMax(text, ground) + 0.05) / (qMin(text, ground) + 0.05);
        };
        qreal alpha = ink.alphaF();
        while (alpha < 1 && contrast(alpha) < leastContrast) alpha = qMin(1.0, alpha + 0.02);
        answer = {ink.rgba(), window.rgb(), tintOverDark, tintOverBright, alpha};
    }
    ink.setAlphaF(answer.alpha);
    return ink;
}
