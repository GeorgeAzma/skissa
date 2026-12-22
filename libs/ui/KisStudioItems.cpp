/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioItems.h"

#include <QAction>
#include <QPainter>
#include <QPainterPath>

#include <KoColor.h>
#include <KoColorSpaceRegistry.h>
#include <kis_icon_utils.h>

#include <KisModernStyle.h>

#include "KisMainWindow.h"
#include "KisStudioTints.h"
#include "KisStudioToolRail.h"
#include "KisViewManager.h"
#include "kis_canvas_resource_provider.h"

namespace
{
const QString colorPrefix = QStringLiteral("color:");
constexpr int iconSide = 20;
}

bool KisStudioItems::find(KisMainWindow *window, const QString &key, KisStudioFind::Item *item)
{
    if (key.startsWith(colorPrefix)) {
        const QColor color(key.mid(colorPrefix.size()));
        if (item) *item = {key, color.name().toUpper(), QIcon(), nullptr, {}};
        return color.isValid();
    }
    KisStudioFind *known = window ? window->studioFind() : nullptr;
    return known && !key.isEmpty() && known->item(key, item);
}

void KisStudioItems::run(KisMainWindow *window, const QString &key)
{
    if (!window) return;
    if (key.startsWith(colorPrefix)) {
        KisViewManager *view = window->viewManager();
        if (view && view->canvasResourceProvider()) {
            view->canvasResourceProvider()->setFGColor(KoColor(QColor(key.mid(colorPrefix.size())), KoColorSpaceRegistry::instance()->rgb8()));
        }
    } else if (KisStudioFind *known = window->studioFind()) {
        known->run(key);
    }
}

bool KisStudioItems::isOn(KisMainWindow *window, const KisStudioFind::Item &item)
{
    if (item.action && item.action->isCheckable() && item.key.startsWith(QLatin1String("action:"))) return item.action->isChecked();
    auto *rail = window ? window->findChild<KisStudioToolRail *>() : nullptr;
    return rail && rail->isInUse(item.key);
}

void KisStudioItems::paintDrop(QPainter &painter, const QPainterPath &shape, const QColor &color, const QColor &ink)
{
    const QRectF r = shape.boundingRect();
    QColor edge = ink;
    edge.setAlphaF(0.25);
    painter.setPen(QPen(edge, 1));
    painter.setBrush(color);
    painter.drawEllipse(r.center(), r.width() * 0.3, r.width() * 0.3);
}

void KisStudioItems::paint(QPainter &painter, const KisStudioFind::Item &item, const QPainterPath &shape, const QColor &ink, int state)
{
    const QColor tint = KisStudioTints::of(item.key);
    if (tint.isValid()) {
        QColor fill = tint;
        fill.setAlphaF(state & On ? 0.75 : 0.5);
        painter.fillPath(shape, fill);
    }
    QColor ground = ink;
    ground.setAlphaF((state & On ? 0.16 : state & Hovered ? 0.08 : 0.05) + (state & Pressed ? 0.07 : 0.0));
    painter.fillPath(shape, ground);
    if (item.key.startsWith(colorPrefix)) {
        paintDrop(painter, shape, QColor(item.key.mid(colorPrefix.size())), ink);
        return;
    }
    // pictures of their own (a stroke, a pattern, a gradient) show larger than an icon
    const bool picture = item.key.startsWith(QLatin1String("brush:")) || item.key.startsWith(QLatin1String("pattern:"))
        || item.key.startsWith(QLatin1String("gradient:"));
    const QRectF tile = shape.boundingRect();
    const QIcon icon = item.icon.isNull() ? KisIconUtils::loadIcon(QStringLiteral("studio_more")) : item.icon;
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    qreal side = iconSide;
    if (picture) {
        // cut to the tile's own shape, its ground left showing around it
        side = tile.width() - 2 * KisModernStyle::hairline;
        QTransform inset;
        inset.translate(tile.center().x(), tile.center().y());
        inset.scale(side / tile.width(), side / tile.height());
        inset.translate(-tile.center().x(), -tile.center().y());
        painter.setClipPath(inset.map(shape));
    }
    icon.paint(&painter, QRectF(tile.center() - QPointF(side, side) / 2, QSizeF(side, side)).toRect());
    painter.restore();
}
