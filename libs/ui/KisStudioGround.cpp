/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioGround.h"

#include <QDockWidget>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>

#include "KisModernStyle.h"

namespace
{
/// How deep the ground lies: the one number to change for more or less depth
const qreal depth = 1.0;
}

QColor KisStudioGround::fill(const QPalette &palette)
{
    const QColor window = palette.color(QPalette::Window);
    const qreal lightness = window.lightnessF();
    // eyes see ratios: a dark panel needs far more shade than a light one for the same step
    const qreal shade = 0.36 + (0.06 - 0.36) * qBound(0.0, lightness / 0.8, 1.0);
    // nothing is deeper than black, so a nearly black panel's ground is lifted instead
    if (lightness < 0.05) return QColor(255, 255, 255, qRound(255 * 0.05 * depth));
    // the panel's own hue, so a tinted light theme's ground isn't gray
    QColor fill = QColor::fromHslF(qMax<qreal>(0, window.hslHueF()), window.hslSaturationF() * 0.6, 0.06);
    fill.setAlphaF(qMin(1.0, shade * depth));
    return fill;
}

void KisStudioGround::paint(QPainter &painter, const QRectF &rect, const QPalette &palette)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.fillPath(KisModernStyle::squircle(rect, KisModernStyle::cardRadius), fill(palette));
    painter.restore();
}

void KisStudioGround::paintDocks(QPainter &painter, const QWidget *container)
{
    Q_FOREACH (const QDockWidget *dock, container->findChildren<QDockWidget *>()) {
        if (!dock->isVisibleTo(container)) continue;
        paint(painter, QRectF(dock->mapTo(container, QPoint()), dock->size()), container->palette());
    }
}
