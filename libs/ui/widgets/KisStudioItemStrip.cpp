/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioItemStrip.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDrag>
#include <QHelpEvent>
#include <QMimeData>
#include <QPainter>
#include <QTimer>
#include <QToolTip>

#include <kis_icon_utils.h>
#include <klocalizedstring.h>

#include <KisModernStyle.h>
#include <KisResourceOrder.h>
#include <KisResourceTypes.h>
#include <KisTagModel.h>

#include "KisMainWindow.h"
#include "KisPart.h"
#include "KisPopupCloser.h"
#include "KisSettingsRegistry.h"
#include "KisStudioItemCard.h"
#include "KisStudioTints.h"
#include "KisStudioToolRail.h"

namespace
{
const int tileSide = 32;
const int iconSide = 20;

QString keyOf(const QMimeData *mime)
{
    return mime ? QString::fromUtf8(mime->data(KisStudioShortcuts::itemMimeType())) : QString();
}

/// The keys of the items in the tag \p url; in the tag of all, every tag's
QStringList keysIn(const QString &url)
{
    const QString type = ResourceType::PaintOpPresets;
    QStringList keys = KisResourceOrder::itemsInTag(type, url);
    if (url != KisAllTagsModel::urlAll()) return keys;
    KisTagModel tags(type);
    for (int row = 0; row < tags.rowCount(); row++) {
        const KisTagSP tag = tags.tagForIndex(tags.index(row, 0));
        if (tag && tag->id() >= 0) keys << KisResourceOrder::itemsInTag(type, tag->url());
    }
    keys.removeDuplicates();
    return keys;
}
} // namespace

KisStudioItemStrip::KisStudioItemStrip(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setAcceptDrops(true);
    KisPopupCloser::markDragSource(this);
    connect(KisResourceOrder::instance(), &KisResourceOrder::changed, this, &KisStudioItemStrip::refresh);
    connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, this, [this](const QString &id) {
        if (id == KisStudioTints::settingId()) update();
    });
}

KisMainWindow *KisStudioItemStrip::mainWindow() const
{
    auto *own = qobject_cast<KisMainWindow *>(window());
    return own ? own : KisPart::instance()->currentMainwindow();
}

KisStudioFind *KisStudioItemStrip::find() const
{
    KisMainWindow *window = mainWindow();
    return window ? window->studioFind() : nullptr;
}

void KisStudioItemStrip::setTag(const QString &url)
{
    if (m_tag == url) return;
    m_tag = url;
    refresh();
}

void KisStudioItemStrip::setSearch(const QString &text)
{
    if (m_search == text.trimmed()) return;
    m_search = text.trimmed();
    refresh();
}

void KisStudioItemStrip::refresh()
{
    m_items.clear();
    m_hovered = m_pressed = -1;
    const QStringList keys = m_tag.isEmpty() ? QStringList() : keysIn(m_tag);
    KisStudioFind *known = keys.isEmpty() ? nullptr : find();
    Q_FOREACH (const QString &key, keys) {
        KisStudioFind::Item item;
        if (!known || !known->item(key, &item)) continue;
        bool matches = m_search.isEmpty() || item.title.contains(m_search, Qt::CaseInsensitive);
        Q_FOREACH (const QString &alias, item.aliases) matches = matches || alias.contains(m_search, Qt::CaseInsensitive);
        if (!matches) continue;
        // a command that is on is lit
        if (item.action) connect(item.action, &QAction::changed, this, qOverload<>(&QWidget::update), Qt::UniqueConnection);
        m_items << item;
    }
    update();
    Q_EMIT resized();
}

void KisStudioItemStrip::complete()
{
    // the tile of the tool in use is lit
    KisMainWindow *window = mainWindow();
    if (auto *rail = window ? window->findChild<KisStudioToolRail *>() : nullptr) {
        connect(rail, &KisStudioToolRail::toolInUseChanged, this, qOverload<>(&QWidget::update), Qt::UniqueConnection);
    }
    if (!m_tag.isEmpty() && m_search.isEmpty() && keysIn(m_tag).size() > m_items.size()) refresh();
}

QVector<KisStudioFind::Item> KisStudioItemStrip::shown() const
{
    QVector<KisStudioFind::Item> items = m_items;
    const QString moved = m_incomingAt >= 0 ? m_incoming.key : m_dragging;
    for (int i = items.size() - 1; i >= 0 && !moved.isEmpty(); i--) {
        if (items[i].key == moved) items.removeAt(i);
    }
    if (m_incomingAt >= 0) items.insert(qBound(0, m_incomingAt, items.size()), m_incoming);
    return items;
}

bool KisStudioItemStrip::wanted() const
{
    return !m_items.isEmpty() || m_incomingAt >= 0 || isDragging();
}

int KisStudioItemStrip::columns(int width) const
{
    return qMax(1, (width + KisModernStyle::space1) / (tileSide + KisModernStyle::space1));
}

int KisStudioItemStrip::heightForWidth(int width) const
{
    const int count = qMax(1, shown().size());
    const int rows = (count + columns(width) - 1) / columns(width);
    return rows * (tileSide + KisModernStyle::space1) - KisModernStyle::space1;
}

QRect KisStudioItemStrip::tileRect(int index, int width) const
{
    const int across = columns(width);
    const int step = tileSide + KisModernStyle::space1;
    return QRect(index % across * step, index / across * step, tileSide, tileSide);
}

int KisStudioItemStrip::tileAt(const QPoint &pos) const
{
    for (int i = 0; i < m_items.size(); i++) {
        if (tileRect(i, width()).contains(pos)) return i;
    }
    return -1;
}

int KisStudioItemStrip::dropIndex(const QPoint &pos) const
{
    const int step = tileSide + KisModernStyle::space1;
    const int row = qMax(0, pos.y()) / step;
    const int column = qBound(0, pos.x() / step, columns(width()) - 1);
    int count = m_items.size();
    Q_FOREACH (const KisStudioFind::Item &item, m_items) {
        if (item.key == m_incoming.key) count--;
    }
    return qBound(0, row * columns(width()) + column, count);
}

bool KisStudioItemStrip::isOn(const KisStudioFind::Item &item) const
{
    if (item.action && item.action->isCheckable() && item.key.startsWith(QLatin1String("action:"))) return item.action->isChecked();
    KisMainWindow *window = mainWindow();
    auto *rail = window ? window->findChild<KisStudioToolRail *>() : nullptr;
    return rail && rail->isInUse(item.key);
}

void KisStudioItemStrip::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QColor ink = palette().color(QPalette::WindowText);
    const QVector<KisStudioFind::Item> items = shown();
    for (int i = 0; i < items.size(); i++) {
        const KisStudioFind::Item &item = items[i];
        const QRect tile = tileRect(i, width());
        const bool on = isOn(item);
        const QPainterPath shape = KisModernStyle::squircle(QRectF(tile), KisModernStyle::tileRadius);
        const QColor tint = KisStudioTints::of(item.key);
        painter.setOpacity(i == m_incomingAt ? 0.5 : 1.0);
        if (tint.isValid()) {
            QColor fill = tint;
            fill.setAlphaF(on ? 0.75 : 0.5);
            painter.fillPath(shape, fill);
        }
        QColor ground = ink;
        ground.setAlphaF((on ? 0.16 : i == m_hovered ? 0.08 : 0.05) + (i == m_pressed ? 0.07 : 0.0));
        painter.fillPath(shape, ground);
        // pictures of their own (a pattern, a gradient) show larger than an icon
        const bool picture = item.key.startsWith(QLatin1String("pattern:")) || item.key.startsWith(QLatin1String("gradient:"));
        const int side = picture ? tileSide - 2 * KisModernStyle::hairline : iconSide;
        const QIcon icon = item.icon.isNull() ? KisIconUtils::loadIcon(QStringLiteral("studio_more")) : item.icon;
        icon.paint(&painter, QRect(tile.center() - QPoint(side, side) / 2 + QPoint(1, 1), QSize(side, side)));
    }
}

bool KisStudioItemStrip::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        const int index = tileAt(help->pos());
        if (index < 0) QToolTip::hideText();
        else QToolTip::showText(help->globalPos(), m_items[index].title, this, tileRect(index, width()));
        return true;
    }
    return QWidget::event(event);
}

void KisStudioItemStrip::mousePressEvent(QMouseEvent *event)
{
    m_pressed = event->button() == Qt::LeftButton ? tileAt(event->pos()) : -1;
    m_pressPos = event->pos();
    update();
}

void KisStudioItemStrip::mouseMoveEvent(QMouseEvent *event)
{
    if (m_pressed >= 0 && (event->buttons() & Qt::LeftButton)) {
        if (QLineF(event->pos(), m_pressPos).length() > KisModernStyle::dragDistance(event)) startDrag(m_pressed);
        return;
    }
    const int hovered = tileAt(event->pos());
    if (hovered == m_hovered) return;
    m_hovered = hovered;
    update();
}

void KisStudioItemStrip::mouseReleaseEvent(QMouseEvent *event)
{
    const int pressed = m_pressed;
    m_pressed = -1;
    update();
    if (event->button() != Qt::LeftButton || pressed < 0 || tileAt(event->pos()) != pressed) return;
    const QString key = m_items[pressed].key;
    if (KisStudioFind *known = find()) known->run(key);
}

void KisStudioItemStrip::leaveEvent(QEvent *event)
{
    m_hovered = -1;
    update();
    QWidget::leaveEvent(event);
}

void KisStudioItemStrip::contextMenuEvent(QContextMenuEvent *event)
{
    const int index = tileAt(event->pos());
    if (index >= 0) showCard(index);
    event->setAccepted(index >= 0);
}

void KisStudioItemStrip::showCard(int index)
{
    KisMainWindow *window = mainWindow();
    if (!window) return;
    const KisStudioFind::Item item = m_items[index];
    auto *card = new KisStudioItemCard(window, item.icon, item.title, item.action);
    QPointer<KisStudioItemCard> closing = card;
    card->addRow(KisStudioTints::makeRow(card, item.key, [closing]() { if (closing) closing->close(); }));
    card->addHeaderCommand({KisIconUtils::loadIcon(QStringLiteral("edit-delete")), i18nc("@info:tooltip", "Remove"),
                            [self = QPointer<KisStudioItemStrip>(this), key = item.key]() { if (self) self->remove(key); }});
    auto *anchor = new QWidget(this);
    anchor->setGeometry(tileRect(index, width()));
    card->popupBeside(anchor);
    anchor->deleteLater();
}

void KisStudioItemStrip::remove(const QString &key)
{
    const QString type = ResourceType::PaintOpPresets;
    QStringList urls {m_tag};
    if (m_tag == KisAllTagsModel::urlAll()) {
        KisTagModel tags(type);
        for (int row = 0; row < tags.rowCount(); row++) {
            const KisTagSP tag = tags.tagForIndex(tags.index(row, 0));
            if (tag && tag->id() >= 0) urls << tag->url();
        }
    }
    Q_FOREACH (const QString &url, urls) {
        QStringList keys = KisResourceOrder::itemsInTag(type, url);
        if (keys.removeAll(key)) KisResourceOrder::setItemsInTag(type, url, keys);
    }
}

void KisStudioItemStrip::startDrag(int index)
{
    const KisStudioFind::Item item = m_items[index];
    m_pressed = m_hovered = -1;
    m_dragging = item.key;
    // the tile's room stays while it is out, so the brushes under it don't jump
    update();
    auto *drag = new QDrag(qApp);
    auto *mime = new QMimeData();
    mime->setData(KisStudioShortcuts::itemMimeType(), item.key.toUtf8());
    drag->setMimeData(mime);
    drag->setPixmap(item.icon.pixmap(iconSide, iconSide));
    drag->setHotSpot(QPoint(iconSide, iconSide) / 2);
    QPointer<KisStudioItemStrip> self = this;
    const Qt::DropAction done = drag->exec(Qt::CopyAction | Qt::MoveAction, Qt::CopyAction);
    drag->deleteLater();
    if (!self) return;
    m_dragging.clear();
    endDrag();
    // dropped where nothing takes it: out of the tag, unless the drag was cancelled with Esc
    if (done == Qt::IgnoreAction && !KisModernStyle::pointerHeld()) remove(item.key);
}

bool KisStudioItemStrip::takes(const QMimeData *mime)
{
    const QString key = keyOf(mime);
    // brushes are the list's own
    if (m_tag.isEmpty() || key.isEmpty() || key.startsWith(QLatin1String("brush:"))) return false;
    if (m_incoming.key == key) return true;
    KisStudioFind *known = find();
    return known && known->item(key, nullptr);
}

void KisStudioItemStrip::dragOver(const QMimeData *mime, const QPoint &globalPos)
{
    m_dragSteps++;
    const QString key = keyOf(mime);
    if (m_incoming.key != key) {
        KisStudioFind *known = find();
        if (!known || !known->item(key, &m_incoming)) return;
    }
    const bool fresh = m_incomingAt < 0;
    const int at = dropIndex(mapFromGlobal(globalPos));
    if (at == m_incomingAt) return;
    m_incomingAt = at;
    update();
    if (fresh) Q_EMIT resized();
}

void KisStudioItemStrip::endDrag()
{
    m_incoming = KisStudioFind::Item();
    m_incomingAt = -1;
    update();
    Q_EMIT resized();
}

void KisStudioItemStrip::drop(const QMimeData *mime, const QPoint &globalPos)
{
    dragOver(mime, globalPos);
    QStringList keys;
    Q_FOREACH (const KisStudioFind::Item &item, shown()) keys << item.key;
    const QString key = m_incoming.key;
    const int at = m_incomingAt;
    endDrag();
    if (at < 0 || key.isEmpty()) return;
    // items a search hides, or whose command isn't there now, keep their places: only this one moves
    const QString before = keys.value(at + 1);
    QStringList kept = KisResourceOrder::itemsInTag(ResourceType::PaintOpPresets, m_tag);
    kept.removeAll(key);
    const int place = before.isEmpty() ? -1 : kept.indexOf(before);
    kept.insert(place < 0 ? kept.size() : place, key);
    KisResourceOrder::setItemsInTag(ResourceType::PaintOpPresets, m_tag, kept);
}

void KisStudioItemStrip::dragEnterEvent(QDragEnterEvent *event)
{
    dragMoveEvent(event);
}

void KisStudioItemStrip::dragMoveEvent(QDragMoveEvent *event)
{
    if (!takes(event->mimeData())) {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
    dragOver(event->mimeData(), mapToGlobal(event->pos()));
}

void KisStudioItemStrip::dragLeaveEvent(QDragLeaveEvent *)
{
    leaveDrag();
}

void KisStudioItemStrip::leaveDrag()
{
    // between it and the list, which shows the same, the room isn't given back
    QTimer::singleShot(60, this, [this, seen = m_dragSteps]() {
        if (m_dragSteps == seen && m_incomingAt >= 0) endDrag();
    });
}

void KisStudioItemStrip::dropEvent(QDropEvent *event)
{
    if (!takes(event->mimeData())) return;
    event->setDropAction(Qt::CopyAction);
    event->accept();
    drop(event->mimeData(), mapToGlobal(event->pos()));
}
