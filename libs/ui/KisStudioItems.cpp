/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioItems.h"

#include <QCursor>
#include <QAction>
#include <QApplication>
#include <QDrag>
#include <QDropEvent>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>

#include <KoColor.h>
#include <KoColorSpaceRegistry.h>
#include <KoPattern.h>
#include <kactioncollection.h>
#include <kis_icon_utils.h>
#include <klocalizedstring.h>

#include <KisModernStyle.h>

#include "KisColorDrop.h"
#include "KisMainWindow.h"
#include "KisStudioItemCard.h"
#include "KisStudioPatternDrag.h"
#include "KisStudioSymmetry.h"
#include "KisStudioTints.h"
#include "KisStudioToolRail.h"
#include "KisViewManager.h"
#include "kis_canvas_resource_provider.h"

namespace
{
constexpr int iconSide = 20;

QColor colorIn(const QString &key)
{
    return QColor(key.mid(KisStudioItems::colorPrefix().size()));
}
}

bool KisStudioItems::isPicked(const QString &key)
{
    return key == colorsKey() || key.startsWith(colorPrefix()) || key.startsWith(QLatin1String("pattern:")) || key.startsWith(QLatin1String("gradient:"));
}

bool KisStudioItems::hasPicture(const QString &key)
{
    return key.startsWith(QLatin1String("brush:")) || key.startsWith(QLatin1String("pattern:")) || key.startsWith(QLatin1String("gradient:"));
}

bool KisStudioItems::inPalette(const QStringList &items, int index)
{
    constexpr int fewColors = 3;
    int first = index;
    int last = index;
    while (first > 0 && items[first - 1].startsWith(colorPrefix())) first--;
    while (last + 1 < items.size() && items[last + 1].startsWith(colorPrefix())) last++;
    return items[index].startsWith(colorPrefix()) && last - first + 1 >= fewColors;
}

QIcon KisStudioItems::dropIcon(const QColor &color)
{
    QIcon icon;
    for (qreal ratio : {1.0, 1.5, 2.0}) {
        QPixmap pixmap(QSize(28, 28) * ratio);
        pixmap.setDevicePixelRatio(ratio);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(QPen(QColor(128, 128, 128, 120), 1));
        painter.setBrush(color);
        painter.drawEllipse(QRectF(3.5, 3.5, 21, 21));
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

QIcon KisStudioItems::tileIcon(const QIcon &picture, int side)
{
    const qreal ratio = qApp->devicePixelRatio();
    QPixmap tile(QSize(side, side) * ratio);
    tile.setDevicePixelRatio(ratio);
    tile.fill(Qt::transparent);
    QPainter painter(&tile);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.setClipPath(KisModernStyle::squircle(QRectF(0, 0, side, side), KisModernStyle::cornerRadius + 1));
    picture.paint(&painter, QRect(0, 0, side, side));
    return QIcon(tile);
}

QString KisStudioItems::keyOf(const QMimeData *mime)
{
    if (!mime) return QString();
    const QString key = QString::fromUtf8(mime->data(KisStudioShortcuts::itemMimeType()));
    if (!key.isEmpty()) return key;
    if (KoPatternSP pattern = KisStudioPatternDrag::patternOf(mime)) return QStringLiteral("pattern:") + pattern->name();
    KoColor color;
    if (KisColorDrop::carriesColor(mime) && KisColorDrop::colorOf(mime, &color)) return colorPrefix() + color.toQColor().name();
    return QString();
}

bool KisStudioItems::isPaint(const QMimeData *mime)
{
    return mime && !mime->hasFormat(KisStudioShortcuts::itemMimeType()) && !KisStudioPatternDrag::carries(mime) && KisColorDrop::carriesColor(mime);
}

KisStudioItems::Carried &KisStudioItems::carried()
{
    static Carried carried;
    return carried;
}

QStringList KisStudioItems::dropped(const QWidget *strip, const QStringList &items, const QString &carriedKey, int to, QDropEvent *event)
{
    Carried &item = carried();
    // the current colors left where they are: a copy is the color carried, pinned
    const bool pins = carriedKey == colorsKey() && item.from && event->keyboardModifiers() & (Qt::AltModifier | Qt::ControlModifier);
    const QString key = pins ? colorPrefix() + event->mimeData()->colorData().value<QColor>().name() : carriedKey;
    const bool gap = key.startsWith(gapPrefix());
    const bool own = item.from == strip && items.value(item.index) == key;
    const bool copy = item.from && event->keyboardModifiers() & (Qt::AltModifier | Qt::ControlModifier);
    QStringList next = items;
    // gaps may repeat; everything else is in a strip once
    const int from = own && !(gap && copy) ? item.index : gap ? -1 : int(items.indexOf(key));
    if (from >= 0) {
        next.removeAt(from);
        if (to > from) to--;
    }
    next.insert(qBound(0, to, int(next.size())), key);
    item.landed = strip;
    item.copied = copy && (pins || item.from != strip);
    event->setDropAction(item.from && !item.copied ? Qt::MoveAction : Qt::CopyAction);
    event->accept();
    return next;
}

QStringList KisStudioItems::joined(const QStringList &items, const QStringList &more, int to)
{
    QStringList next = items;
    int at = qBound(0, to, int(next.size()));
    for (const QString &item : more) {
        if (item.startsWith(gapPrefix()) || !next.contains(item)) next.insert(at++, item);
    }
    return next;
}

bool KisStudioItems::leaves(const QWidget *strip, Qt::DropAction done)
{
    const Carried item = carried();
    if (item.landed) return item.landed != strip && !item.copied;
    // carried out of the window and let go there, not cancelled with Esc; let go on anything in it that takes nothing,
    // it goes back: a slip never loses an item
    return done == Qt::IgnoreAction && !KisModernStyle::pointerHeld() && !strip->window()->frameGeometry().contains(QCursor::pos());
}

Qt::DropAction KisStudioItems::carry(QDrag *drag)
{
    return carryInstead() ? carryInstead()(drag) : drag->exec(Qt::MoveAction | Qt::CopyAction, Qt::MoveAction);
}

std::function<Qt::DropAction(QDrag *)> &KisStudioItems::carryInstead()
{
    static std::function<Qt::DropAction(QDrag *)> run;
    return run;
}

QPixmap KisStudioItems::lifted(QWidget *source)
{
    const qreal ratio = source->devicePixelRatioF();
    QPixmap picture(source->size() * ratio);
    picture.setDevicePixelRatio(ratio);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QColor ground = source->palette().color(QPalette::Window);
    ground.setAlphaF(0.9);
    painter.fillPath(KisModernStyle::squircle(QRectF(source->rect()), qMin<qreal>(KisModernStyle::tileRadius, source->height() / 3.0)), ground);
    source->render(&painter, QPoint(), QRegion(), QWidget::DrawChildren);
    return picture;
}

bool KisStudioItems::find(KisMainWindow *window, const QString &key, KisStudioFind::Item *item)
{
    if (key.startsWith(colorPrefix())) {
        const QColor color = colorIn(key);
        if (item) *item = {key, color.name().toUpper(), QIcon(), nullptr, {}};
        return color.isValid();
    }
    if (key == colorsKey()) {
        if (item) *item = {key, i18nc("@info:tooltip the current colors, as an item", "Colors"), KisIconUtils::loadIcon(QStringLiteral("studio_color")), nullptr, {}};
        return window;
    }
    if (key == symmetryKey()) {
        if (item) *item = {key, i18nc("@info:tooltip", "Symmetry"), KisIconUtils::loadIcon(QStringLiteral("studio_symmetry")), nullptr, {}};
        return window;
    }
    KisStudioFind *known = window ? window->studioFind() : nullptr;
    return known && !key.isEmpty() && known->item(key, item);
}

void KisStudioItems::run(KisMainWindow *window, const QString &key)
{
    if (!window) return;
    if (key == symmetryKey()) {
        KisStudioSymmetry::setOn(window->actionCollection(), !KisStudioSymmetry::isOn(window->actionCollection()));
    } else if (key.startsWith(colorPrefix())) {
        KisViewManager *view = window->viewManager();
        if (view && view->canvasResourceProvider()) {
            view->canvasResourceProvider()->setFGColor(KoColor(colorIn(key), KoColorSpaceRegistry::instance()->rgb8()));
        }
    } else if (KisStudioFind *known = window->studioFind()) {
        known->run(key);
    }
}

bool KisStudioItems::isOn(KisMainWindow *window, const KisStudioFind::Item &item)
{
    if (item.key == symmetryKey()) return window && KisStudioSymmetry::isOn(window->actionCollection());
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
    if (item.key.startsWith(colorPrefix())) {
        paintDrop(painter, shape, colorIn(item.key), ink);
        return;
    }
    // pictures of their own show larger than an icon
    const bool picture = hasPicture(item.key);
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
