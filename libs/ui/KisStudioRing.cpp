/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioRing.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDropEvent>
#include <QLineEdit>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QTabletEvent>
#include <QTimer>
#include <QtMath>

#include <kis_icon_utils.h>
#include <klocalizedstring.h>

#include <KisModernStyle.h>

#include "KisMainWindow.h"
#include "KisSettingsRegistry.h"
#include "KisStudioBrushEditor.h"
#include "KisStudioBrushPicker.h"
#include "KisStudioGlass.h"
#include "KisStudioItemCard.h"
#include "KisStudioItems.h"
#include "KisStudioRings.h"
#include "KisStudioTints.h"
#include "KisViewManager.h"
#include "kis_canvas_resource_provider.h"
#include "kis_paintop_preset.h"
#include "widgets/KisStudioInlineEdit.h"

namespace
{
constexpr int slotSize = 40;
constexpr qreal ringRadius = 70;
/// The commands over the ring
constexpr qreal outerRadius = ringRadius + slotSize + KisModernStyle::space2;
/// The pointer this close to the middle aims at nothing
constexpr qreal hubRadius = 22;
} // namespace

/// The ring itself, over the round pane of glass
class KisStudioRing::Face : public QWidget
{
public:
    explicit Face(KisStudioRing *ring)
        : QWidget(ring)
        , r(ring)
    {
        setMouseTracking(true);
        setAcceptDrops(true);
    }

    QRect nameRect() const
    {
        const int half = int(ringRadius) - slotSize / 2 - KisModernStyle::space1;
        return QRect(r->m_middle.toPoint() - QPoint(half, 10), QSize(2 * half, 20));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QColor ink = palette().color(QPalette::WindowText);
        const bool out = m_dragging && r->isOutside(m_at);
        for (int i = 0; i < r->count(); i++) {
            const Slot &slot = r->m_slots[i];
            const bool hovered = i == r->m_hover;
            if (slot.item.key.isEmpty()) {
                paintEmpty(painter, r->centerOf(i), slot.kept.isEmpty(), hovered);
                continue;
            }
            painter.setOpacity(m_dragging && i == m_pressed ? 0.35 : 1.0);
            paintSlot(painter, slot, r->centerOf(i), hovered ? slotSize + KisModernStyle::space1 : slotSize,
                      (hovered ? KisStudioItems::Hovered | KisStudioItems::Pressed : 0)
                          | (KisStudioItems::isOn(r->m_mainWindow, slot.item) ? KisStudioItems::On : 0));
        }
        painter.setOpacity(1.0);
        if (m_dragging && !out) paintSlot(painter, r->m_slots[m_pressed], m_at, slotSize, KisStudioItems::Hovered);

        // in the middle, the name of what the pointer is on; else the ring's own, or the point it opened at
        if (m_renaming) return;
        const bool named = r->m_hover >= 0 && !r->m_slots[r->m_hover].item.key.isEmpty();
        QString name = named ? r->m_slots[r->m_hover].item.title : QString();
        if (name.isEmpty() && !r->m_held && (r->m_id != KisStudioRings::mainRing() || m_onMiddle)) name = r->m_rings->name(r->m_id);
        if (name.isEmpty()) {
            painter.setPen(QPen(KisModernStyle::secondaryInk(ink), 1.5));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(r->m_middle, 3, 3);
        } else {
            painter.setPen(named || m_onMiddle ? ink : KisModernStyle::secondaryInk(ink));
            const QRect at = nameRect();
            painter.drawText(at, Qt::AlignCenter, fontMetrics().elidedText(name, Qt::ElideRight, at.width()));
        }
    }

    void paintSlot(QPainter &painter, const Slot &slot, const QPointF &center, qreal size, int state)
    {
        const QColor ink = palette().color(QPalette::WindowText);
        const QPainterPath shape = KisModernStyle::squircle(QRectF(center - QPointF(size, size) / 2, QSizeF(size, size)), size / 2);
        if (slot.item.key != KisStudioRings::colorHere()) {
            KisStudioItems::paint(painter, slot.item, shape, ink, state);
            return;
        }
        QColor ground = ink;
        ground.setAlphaF(state & KisStudioItems::Hovered ? 0.15 : 0.05);
        painter.fillPath(shape, ground);
        KisStudioItems::paintDrop(painter, shape, r->m_here.color.toQColor(), ink);
    }

    /// A place with nothing in it: free to fill (a plus, once the ring stays open), or a recent brush not there yet
    void paintEmpty(QPainter &painter, const QPointF &center, bool free, bool hovered)
    {
        QColor ink = palette().color(QPalette::WindowText);
        QColor ground = ink;
        ground.setAlphaF(free && hovered && !r->m_held ? 0.08 : 0.03);
        painter.fillPath(KisModernStyle::squircle(QRectF(center - QPointF(slotSize, slotSize) / 2, QSizeF(slotSize, slotSize)), slotSize / 2), ground);
        if (!free || r->m_held) return;
        ink.setAlphaF(hovered ? 0.7 : 0.25);
        painter.setPen(QPen(ink, 1.6, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(center - QPointF(5, 0), center + QPointF(5, 0));
        painter.drawLine(center - QPointF(0, 5), center + QPointF(0, 5));
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        event->accept();
        // the copy of the pen press that opened it lands here
        if (r->m_penOpened.isValid() && r->m_penOpened.elapsed() < QApplication::doubleClickInterval()) return;
        if (event->button() != Qt::LeftButton) return;
        m_pressed = r->slotAt(event->localPos());
        m_pressedAt = m_at = event->localPos();
        m_dragging = false;
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && r->isMiddle(event->localPos())) r->rename();
        else mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        m_at = event->localPos();
        const bool full = m_pressed >= 0 && !r->m_slots[m_pressed].item.key.isEmpty();
        if (full && !m_dragging && QLineF(m_at, m_pressedAt).length() > KisModernStyle::dragDistance(event)) m_dragging = true;
        r->m_hover = r->slotAt(m_at);
        m_onMiddle = r->isMiddle(m_at);
        update();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || m_pressed < 0) return;
        const int from = m_pressed;
        const bool dragged = m_dragging;
        m_pressed = -1;
        m_dragging = false;
        update();
        const int to = r->slotAt(event->localPos());
        if (dragged) {
            if (to >= 0) r->move(from, to);
            else if (r->isOutside(event->localPos())) r->put(from, QString());
        } else if (to == from) {
            if (r->m_slots[from].kept.isEmpty()) r->fill(from);
            else r->use(from);
        }
    }

    void leaveEvent(QEvent *) override
    {
        m_onMiddle = false;
        if (!r->m_held) r->m_hover = -1;
        update();
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->accept();
        if (r->m_held || (r->m_letGo.isValid() && r->m_letGo.elapsed() < 300)) return;
        // a finger held on an item: its press uses nothing once the card has taken the release
        m_pressed = -1;
        m_dragging = false;
        const int at = r->slotAt(event->pos());
        if (at >= 0 && r->m_slots[at].kept.isEmpty()) r->fill(at);
        else if (at >= 0) r->showCard(at);
        else if (r->isMiddle(event->pos())) r->showRingCard();
    }

    static QString draggedKey(const QMimeData *mime)
    {
        return QString::fromUtf8(mime->data(KisStudioShortcuts::itemMimeType()));
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        dragMoveEvent(event);
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        r->m_hover = KisStudioItems::find(r->m_mainWindow, draggedKey(event->mimeData()), nullptr) ? r->slotAt(event->pos()) : -1;
        update();
        event->setDropAction(Qt::CopyAction);
        event->setAccepted(r->m_hover >= 0);
    }

    void dragLeaveEvent(QDragLeaveEvent *) override
    {
        r->m_hover = -1;
        update();
    }

    void dropEvent(QDropEvent *event) override
    {
        const int at = r->slotAt(event->pos());
        if (at < 0) return;
        event->setDropAction(Qt::CopyAction);
        event->accept();
        r->put(at, draggedKey(event->mimeData()));
    }

public:
    bool m_renaming {false};

private:
    KisStudioRing *const r;
    int m_pressed {-1};
    QPointF m_pressedAt;
    QPointF m_at;
    bool m_dragging {false};
    bool m_onMiddle {false};
};

KisStudioRing::KisStudioRing(KisStudioRings *rings, KisMainWindow *mainWindow, const QString &id)
    : KisStudioPopup(mainWindow)
    , m_rings(rings)
    , m_mainWindow(mainWindow)
    , m_id(id)
{
    m_face = new Face(this);
    connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, this, [this](const QString &setting) {
        if (KisStudioRings::isSetting(setting) || setting == KisStudioTints::settingId()) load();
    });
    qApp->installEventFilter(this);
}

KisStudioRing::~KisStudioRing()
{
    qApp->removeEventFilter(this);
}

void KisStudioRing::openAt(const QPoint &global, const Here &here, QWidget *anchor)
{
    m_here = here;
    m_global = global;
    m_anchor = anchor;
    load();
    const int margin = shadowMargin();
    const int half = qCeil((count() > m_rings->places(m_id) ? outerRadius : ringRadius) + slotSize / 2.0 + KisModernStyle::space3);
    setFixedSize(2 * (half + margin), 2 * (half + margin));
    m_face->setGeometry(rect());
    popupAt(global - QPoint(half, half), anchor);
    // near an edge of the screen it opens beside the pointer, whole
    m_middle = QPointF(width(), height()) / 2;
    m_face->update();
}

void KisStudioRing::hold(int key, bool pen)
{
    m_held = true;
    m_heldKey = key;
    m_aimed = false;
    if (pen) m_penOpened.start();
}

void KisStudioRing::load()
{
    KisViewManager *view = m_mainWindow->viewManager();
    KisCanvasResourceProvider *resources = view ? view->canvasResourceProvider() : nullptr;
    const QString current = resources && resources->currentPreset() ? resources->currentPreset()->name() : QString();
    QStringList recent = KisStudioBrushPicker::recentBrushes();
    recent.removeAll(current);

    m_slots.clear();
    Q_FOREACH (const QString &kept, m_rings->items(m_id)) {
        Slot slot;
        slot.kept = kept;
        if (kept == KisStudioRings::colorHere()) {
            if (m_here.hasColor) slot.item = {kept, i18nc("@info the ring's color slot: the color under the pointer", "Color here"), QIcon(), nullptr, {}};
        } else {
            const int nth = KisStudioRings::recentBrush(kept);
            const QString key = nth < 0 ? kept : nth < recent.size() ? QStringLiteral("brush:") + recent[nth] : QString();
            if (!KisStudioItems::find(m_mainWindow, key, &slot.item)) slot.item = KisStudioFind::Item();
        }
        m_slots << slot;
    }
    if (m_hover >= m_slots.size()) m_hover = -1;
    m_face->update();
}

int KisStudioRing::count() const
{
    return m_here.selection ? m_slots.size() : qMin(m_rings->places(m_id), m_slots.size());
}

QPointF KisStudioRing::centerOf(int index) const
{
    const int places = m_rings->places(m_id);
    if (index < places) {
        const qreal angle = qDegreesToRadians(-90.0 + 360.0 * index / places);
        return m_middle + ringRadius * QPointF(qCos(angle), qSin(angle));
    }
    // the selection's commands in an arc over the top of the ring
    const qreal step = qRadiansToDegrees(2 * qAsin((slotSize + KisModernStyle::space1) / (2 * outerRadius)));
    const qreal angle = qDegreesToRadians(-90.0 + (index - places - (m_slots.size() - places - 1) / 2.0) * step);
    return m_middle + outerRadius * QPointF(qCos(angle), qSin(angle));
}

int KisStudioRing::nearest(const QPointF &pos) const
{
    int found = -1;
    qreal best = 0;
    for (int i = 0; i < count(); i++) {
        const qreal distance = QLineF(pos, centerOf(i)).length();
        if (found >= 0 && distance >= best) continue;
        found = i;
        best = distance;
    }
    return found;
}

int KisStudioRing::slotAt(const QPointF &pos) const
{
    const int at = isMiddle(pos) ? -1 : nearest(pos);
    return at >= 0 && QLineF(pos, centerOf(at)).length() <= slotSize * 0.7 ? at : -1;
}

bool KisStudioRing::isMiddle(const QPointF &pos) const
{
    return QLineF(pos, m_middle).length() < hubRadius;
}

bool KisStudioRing::isOutside(const QPointF &pos) const
{
    const int margin = shadowMargin();
    const QRectF disc = QRectF(rect()).adjusted(margin, margin, -margin, -margin);
    return QLineF(pos, disc.center()).length() > disc.width() / 2;
}

void KisStudioRing::aim(const QPoint &global)
{
    // from where it was pressed, which near the screen's edge isn't the ring's middle
    const QPointF pos = m_middle + QPointF(global - m_global);
    const bool middle = isMiddle(pos);
    if (!middle) m_aimed = true;
    const int at = middle ? -1 : nearest(pos);
    if (at == m_hover) return;
    m_hover = at;
    m_face->update();
}

void KisStudioRing::letGo()
{
    m_held = false;
    m_letGo.start();
    if (m_hover >= 0) use(m_hover);
    // moved out and back: they changed their mind
    else if (m_aimed) close();
    m_face->update();
}

bool KisStudioRing::eventFilter(QObject *watched, QEvent *event)
{
    if (!m_held || !isVisible()) return KisStudioPopup::eventFilter(watched, event);
    switch (event->type()) {
    case QEvent::MouseMove:
        aim(static_cast<QMouseEvent *>(event)->globalPos());
        return true;
    case QEvent::TabletMove:
        aim(static_cast<QTabletEvent *>(event)->globalPos());
        return true;
    case QEvent::MouseButtonRelease:
    case QEvent::TabletRelease: {
        if (m_heldKey) break;
        const bool pen = event->type() == QEvent::TabletRelease;
        const Qt::MouseButton button = pen ? static_cast<QTabletEvent *>(event)->button() : static_cast<QMouseEvent *>(event)->button();
        if (button != Qt::RightButton) break;
        if (buttonReleased) buttonReleased(pen);
        aim(pen ? static_cast<QTabletEvent *>(event)->globalPos() : static_cast<QMouseEvent *>(event)->globalPos());
        letGo();
        return true;
    }
    case QEvent::KeyRelease: {
        auto *key = static_cast<QKeyEvent *>(event);
        if (m_heldKey && key->key() == m_heldKey && !key->isAutoRepeat()) letGo();
        break;
    }
    default:
        break;
    }
    return KisStudioPopup::eventFilter(watched, event);
}

void KisStudioRing::use(int index)
{
    const QString key = m_slots.value(index).item.key;
    QPointer<KisMainWindow> window = m_mainWindow;
    const KoColor color = m_here.color;
    close();
    // once the ring is gone and the window has the focus back: what runs may open something of its own
    QTimer::singleShot(0, m_mainWindow, [window, key, color]() {
        if (!window || key.isEmpty()) return;
        if (key != KisStudioRings::colorHere()) {
            KisStudioItems::run(window, key);
        } else if (KisViewManager *view = window->viewManager()) {
            if (view->canvasResourceProvider()) view->canvasResourceProvider()->setFGColor(color);
        }
    });
}

void KisStudioRing::fill(int index)
{
    KisStudioFind *find = m_mainWindow->studioFind();
    if (!find) return;
    // Find takes the focus, which closes the ring: it opens again with what was chosen on it
    const QString id = m_id;
    const QPoint global = m_global;
    const Here here = m_here;
    QPointer<KisStudioRings> rings = m_rings;
    close();
    find->pick(i18nc("@info:placeholder", "Put on the ring"), [rings, id, index, global, here](const QString &key) {
        if (!rings || key.isEmpty()) return;
        rings->put(id, index, key);
        rings->reopen(id, global, here);
    });
}

void KisStudioRing::put(int index, const QString &key)
{
    m_rings->put(m_id, index, key);
}

void KisStudioRing::move(int from, int to)
{
    if (from == to) return;
    QStringList items = m_rings->items(m_id);
    if (from >= items.size() || to >= items.size()) return;
    items.swapItemsAt(from, to);
    m_rings->setItems(m_id, items);
}

void KisStudioRing::showCard(int index)
{
    const Slot slot = m_slots.value(index);
    const KisStudioFind::Item &item = slot.item;
    QPointer<KisStudioRing> self = this;
    auto *card = new KisStudioItemCard(m_mainWindow, item.icon, item.title.isEmpty() ? m_rings->titleOf(slot.kept) : item.title, item.action);
    // the ring's own window, so it stays open under its card
    card->setParent(this, card->windowFlags());
    if (!item.key.isEmpty() && item.key != KisStudioRings::colorHere()) {
        QPointer<KisStudioItemCard> closing = card;
        card->addRow(KisStudioTints::makeRow(card, item.key, [closing]() { if (closing) closing->close(); }));
    }
    if (item.key.startsWith(QLatin1String("brush:"))) {
        card->addCommand({KisIconUtils::loadIcon(QStringLiteral("studio_brush_settings")), i18nc("@action a brush's settings", "Brush settings"),
                          [self, index]() { if (self) self->showBrushSettings(index); }});
    }
    card->addCommand({KisIconUtils::loadIcon(QStringLiteral("studio_find")), i18nc("@action another item in this place of the ring", "Change…"),
                      [self, index]() { if (self) QTimer::singleShot(0, self, [self, index]() { if (self) self->fill(index); }); }});
    const QString first = KisStudioRings::defaultItem(m_id, index);
    if (!first.isEmpty() && first != slot.kept) {
        card->addCommand({KisIconUtils::loadIcon(QStringLiteral("studio_reload")), m_rings->titleOf(first),
                          [self, index, first]() { if (self) self->put(index, first); }});
    }
    card->addHeaderCommand({KisIconUtils::loadIcon(QStringLiteral("edit-delete")), i18nc("@info:tooltip", "Remove"),
                            [self, index]() { if (self) self->put(index, QString()); }});
    showBeside(card, centerOf(index));
}

void KisStudioRing::showBrushSettings(int index)
{
    // the settings are those of the brush in hand
    use(index);
    QPointer<KisMainWindow> window = m_mainWindow;
    QTimer::singleShot(0, m_mainWindow, [window]() {
        if (window && !KisStudioBrushEditor::isOpen(window)) KisStudioItems::run(window, QStringLiteral("action:show_brush_editor"));
    });
}

void KisStudioRing::showRingCard()
{
    QPointer<KisStudioRing> self = this;
    QAction *action = m_rings->action(m_id);
    auto *card = new KisStudioItemCard(m_mainWindow, KisIconUtils::loadIcon(QStringLiteral("studio_ring")), m_rings->name(m_id), action);
    card->setParent(this, card->windowFlags());
    const bool right = m_rings->rightClickRing() == m_id;
    // the main ring has it unless another took it
    if (!right || m_id != KisStudioRings::mainRing()) {
        KisStudioItemCard::Command command;
        command.toolTip = i18nc("@option:check the right mouse or pen button opens this ring", "Right click");
        command.checkable = true;
        command.checked = right;
        command.run = [self, right]() {
            if (self) self->m_rings->setRightClickRing(right ? KisStudioRings::mainRing() : self->m_id);
        };
        card->addCommand(command);
    }
    if (m_id != KisStudioRings::mainRing()) {
        card->addCommand({QIcon(), i18nc("@action", "Rename"),
                          [self]() { if (self) QTimer::singleShot(0, self, [self]() { if (self) self->rename(); }); }});
        card->addHeaderCommand({KisIconUtils::loadIcon(QStringLiteral("edit-delete")), i18nc("@info:tooltip", "Remove"), [self]() {
            if (!self) return;
            QPointer<KisStudioRings> rings = self->m_rings;
            const QString id = self->m_id;
            // after the card, which is the ring's own, has closed
            QTimer::singleShot(0, rings, [self, rings, id]() {
                if (self) self->close();
                rings->remove(id);
            });
        }});
    }
    showBeside(card, m_middle);
}

void KisStudioRing::showBeside(KisStudioItemCard *card, const QPointF &center)
{
    // next to the ring, at the height of what it is about, so it covers none of it
    const int margin = shadowMargin();
    auto *anchor = new QWidget(m_face);
    anchor->setGeometry(QRect(margin, qRound(center.y()) - slotSize / 2, width() - 2 * margin, slotSize));
    card->popupBeside(anchor);
    anchor->deleteLater();
}

void KisStudioRing::rename()
{
    if (m_id == KisStudioRings::mainRing()) return;
    m_face->m_renaming = true;
    activateWindow();
    QPointer<KisStudioRing> self = this;
    QLineEdit *edit = KisStudioInlineEdit::open(m_face, m_face->nameRect(), m_rings->name(m_id), Qt::AlignHCenter, font(), [self](const QString &typed) {
        if (self && !typed.trimmed().isEmpty()) self->m_rings->rename(self->m_id, typed.trimmed());
    });
    connect(edit, &QObject::destroyed, m_face, [face = m_face]() {
        face->m_renaming = false;
        face->update();
    });
    m_face->update();
}

void KisStudioRing::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const int margin = shadowMargin();
    const QRectF disc = QRectF(rect()).adjusted(margin, margin, -margin, -margin);
    const qreal radius = disc.width() / 2;
    if (margin) KisStudioGlass::paintShadow(painter, disc, radius, margin, 34, 4);
    const QPainterPath shape = KisStudioGlass::paint(painter, this, disc.adjusted(0.5, 0.5, -0.5, -0.5), radius);
    QColor border = palette().color(QPalette::WindowText);
    border.setAlphaF(0.08);
    KisStudioGlass::paintBorder(painter, this, shape, border);
}
