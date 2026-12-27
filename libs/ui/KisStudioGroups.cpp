/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioGroups.h"

#include <QApplication>
#include <QDropEvent>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QScopedValueRollback>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>
#include <optional>

#include <KisModernStyle.h>
#include <KoToolFactoryBase.h>
#include <KoToolManager.h>
#include <KoToolRegistry.h>
#include <kis_config.h>
#include <kis_icon_utils.h>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisSettingsRegistry.h"
#include "KisStudioBarButtons.h"
#include "KisStudioFind.h"
#include "KisStudioGlass.h"
#include "KisStudioGlide.h"
#include "KisStudioItemButton.h"
#include "KisStudioItemCard.h"
#include "KisStudioItemDrop.h"
#include "KisStudioItems.h"
#include "KisStudioLayoutParts_p.h"
#include "KisStudioMotion.h"
#include "KisStudioReach.h"
#include "KisStudioToolRail.h"
#include "KisStudioTools.h"
#include "KisTouchMode.h"

using namespace KisStudioLayoutParts;

namespace
{
const QString floatingGroupsKey = QStringLiteral("StudioGroups");
/// Written with every group since the tools come as few; without it, saved by an older version
const QString leanKey = QStringLiteral("lean");
/// Line has a button of its own
const QString lineKey = QStringLiteral("line");
/// Its looks at the view are under the zoom unless put here (see Group::view())
const QString quietKey = QStringLiteral("quiet");
const QString panelItemsKey = QStringLiteral("StudioPanelItems");
constexpr int mostColumns = 12;
constexpr int margin = tileMargin;
constexpr int leastSide = KisStudioToolRail::leastSide;
constexpr int mostSide = KisStudioToolRail::mostSide;

struct Group {
    QStringList items;
    int columns {1};
    /// How wide each of its tiles is
    int side {KisStudioToolRail::side};
    /// Shares of the room it can move in (see shareOf())
    QPointF spot;
    /// Put away into one tile that pictures what it holds
    bool folded {false};

    QJsonObject json() const
    {
        return {{QStringLiteral("items"), QJsonArray::fromStringList(items)},
                {QStringLiteral("columns"), columns},
                {QStringLiteral("side"), side},
                {QStringLiteral("x"), spot.x()},
                {QStringLiteral("y"), spot.y()},
                {QStringLiteral("folded"), folded},
                {leanKey, true},
                {lineKey, true},
                {quietKey, true}};
    }

    static Group from(const QJsonObject &json)
    {
        Group group;
        Q_FOREACH (const QJsonValue &item, json[QStringLiteral("items")].toArray()) {
            const QString key = KisStudioToolRail::slotNow(item.toString());
            // what were several tools and are one now (Paint, Blend and Erase; Area and Similar color) stands where the first stood
            if (key == KisStudioItems::colorsKey() || (key.startsWith(QLatin1String("slot:")) && group.items.contains(key))) continue;
            group.items << key;
        }
        if (!json[leanKey].toBool()) group.items = KisStudioToolRail::untouchedNow(group.items);
        if (!json[lineKey].toBool()) group.items = KisStudioToolRail::withLine(group.items);
        group.columns = qBound(1, json[QStringLiteral("columns")].toInt(1), mostColumns);
        if (!json[quietKey].toBool() && group.items == QStringList{QStringLiteral("action:mirror_canvas"), QStringLiteral("action:studio_value_view"),
                                                                  QStringLiteral("action:studio_squint"), KisStudioItems::zoomKey()}) {
            group.items = view().items;
            group.columns = 1;
        }
        group.side = qBound(leastSide, json[QStringLiteral("side")].toInt(KisStudioToolRail::side), mostSide);
        group.spot = QPointF(qBound(0.0, json[QStringLiteral("x")].toDouble(), 1.0), qBound(0.0, json[QStringLiteral("y")].toDouble(), 1.0));
        group.folded = json[QStringLiteral("folded")].toBool();
        // one that lay in a box (older versions) counted its lines, not what stands side by side
        if (json[QStringLiteral("flat")].toBool()) group.columns = qBound(1, (int(group.items.size()) + group.columns - 1) / group.columns, mostColumns);
        return group;
    }

    bool hasSlot() const
    {
        return std::any_of(items.cbegin(), items.cend(), [](const QString &key) { return key.startsWith(QLatin1String("slot:")); });
    }

    /// The tools as they come: standing in the top left corner
    static Group tools()
    {
        Group group;
        group.items = KisStudioToolRail::defaultItems();
        return group;
    }

    static Group view()
    {
        Group group;
        // a click on it has the view's looks and the guides
        group.items = QStringList{KisStudioItems::zoomKey()};
        group.columns = group.items.size();
        group.spot = QPointF(1, 1);
        return group;
    }
};

/// The index among \p groups of the one with the tools, or -1
int toolsAmong(const QList<Group> &groups)
{
    for (int i = 0; i < groups.size(); i++) {
        if (groups[i].hasSlot()) return i;
    }
    for (int i = 0; i < groups.size(); i++) {
        if (std::any_of(groups[i].items.cbegin(), groups[i].items.cend(), &KisStudioToolRail::isTool)) return i;
    }
    return -1;
}

/// The groups as saved; those everyone starts with while nothing is
QList<Group> readGroups()
{
    const QString saved = KisConfig(true).readEntry<QString>(floatingGroupsKey, QString());
    if (saved.isEmpty()) return {Group::tools(), Group::view()};
    QList<Group> groups;
    Q_FOREACH (const QJsonValue &group, QJsonDocument::fromJson(saved.toUtf8()).array()) {
        groups << Group::from(group.toObject());
        if (groups.last().items.isEmpty()) groups.removeLast();
    }
    return groups;
}

QString written(const QList<Group> &groups)
{
    QJsonArray all;
    for (const Group &group : groups) all << group.json();
    return QString::fromUtf8(QJsonDocument(all).toJson(QJsonDocument::Compact));
}

/// The "+" where a group's next item goes, which adds anything Find knows. It stands outside the group, so showing it never shifts what is in it
class PlusButton : public QToolButton
{
public:
    std::function<void()> left;

    explicit PlusButton(QWidget *parent) : QToolButton(parent)
    {
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setToolTip(i18nc("@info:tooltip", "Add"));
    }

protected:
    void leaveEvent(QEvent *event) override
    {
        QToolButton::leaveEvent(event);
        if (left) left();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QPainterPath tile = KisModernStyle::squircle(rect(), qMin<qreal>(KisModernStyle::tileRadius, height() / 3.0));
        QColor ground = palette().color(QPalette::Window);
        ground.setAlphaF(underMouse() ? 0.86 : 0.6);
        painter.fillPath(tile, ground);
        QColor ink = palette().color(QPalette::ButtonText);
        if (underMouse()) {
            ink.setAlphaF(0.09);
            painter.fillPath(tile, ink);
        }
        ink.setAlphaF(underMouse() ? 0.9 : 0.55);
        QPen pen(ink, 1.6);
        pen.setCapStyle(Qt::RoundCap);
        painter.setPen(pen);
        const QPointF c = QRectF(rect()).center();
        const qreal arm = width() / 6.0;
        painter.drawLine(c - QPointF(arm, 0), c + QPointF(arm, 0));
        painter.drawLine(c - QPointF(0, arm), c + QPointF(0, arm));
    }
};
}

/// A group over the canvas: its items as tiles with nothing behind them, a grip above them while the pointer is on it
class KisStudioGroups::Overlay : public QWidget
{
public:
    Overlay(KisStudioGroups *groups, KisMainWindow *mainWindow, QWidget *canvasArea)
        : QWidget(canvasArea)
        , m_groups(groups)
    {
        setMouseTracking(true);
        auto *layout = new QVBoxLayout(this);
        layout->setSizeConstraint(QLayout::SetFixedSize);
        m_grip = new DragGrip(this);
        m_grip->rightClicked = [this]() { showCard(); };
        QSizePolicy policy = m_grip->sizePolicy();
        policy.setRetainSizeWhenHidden(true);
        m_grip->setSizePolicy(policy);
        m_grip->setFixedHeight(gripHeight);
        m_grip->hide();
        layout->addWidget(m_grip);
        layout->setSpacing(KisModernStyle::hairline);
        m_buttons = new KisStudioBarButtons(mainWindow, this, KisStudioBarButtons::Floating);
        m_buttons->store = [this](const QStringList &items) {
            group.items = items;
            // laid out again once this is done, its corner where it was
            const QRect before(m_glide->target(), size());
            QTimer::singleShot(0, this, [this, before]() {
                m_heights.clear();
                keepCorner(before);
                m_groups->save();
            });
        };
        // another brush or theme may leave it another size
        connect(m_buttons, &KisStudioBarButtons::remade, this, [this]() {
            if (m_laying) return;
            m_heights.clear();
            QTimer::singleShot(0, this, [this]() { fit(); });
        });
        layout->addWidget(m_buttons);
        // the group takes what is let go anywhere on it or close by
        m_buttons->setAcceptDrops(false);
        setAcceptDrops(true);
        m_glide = new KisStudioGlide(this);
        m_plusHide.setSingleShot(true);
        m_plusHide.setInterval(300);
        connect(&m_plusHide, &QTimer::timeout, this, [this]() { updatePlus(); });
        connect(KisTouchMode::instance(), &KisTouchMode::changed, this, [this]() { updatePlus(); });
    }

    ~Overlay() override
    {
        // not a child of the group, see updatePlus()
        delete m_plus;
    }

    Group group;

    KisStudioBarButtons *buttons() const { return m_buttons; }

    void show(const Group &next)
    {
        group = next;
        // its place is taken by its size: the lines it fits in first
        layItems(group.columns);
        measureOpen();
        showFolded();
        fitLines();
        fit();
    }

    /// Folded, the size it has when open
    void measureOpen()
    {
        if (!group.folded) return;
        group.folded = false;
        showFolded();
        layout()->activate();
        m_openSize = layout()->sizeHint();
        group.folded = true;
    }

    /// Its items \p columns side by side
    void layItems(int columns)
    {
        m_columns = columns;
        QScopedValueRollback<bool> laying(m_laying, true);
        m_buttons->show(group.items, columns, group.side);
    }

    /// With too little height for all its lines, more side by side than set, and back once there is room
    void fitLines()
    {
        if (group.folded || m_pressed || m_held) return;
        const int most = qMin(mostColumns, int(group.items.size()));
        const QPair<int, int> span = this->span();
        const int highest = span.second - span.first;
        // each number of columns is tried at most once each way
        for (int i = 0; i < 2 * mostColumns; i++) {
            layout()->activate();
            const int now = layout()->sizeHint().height();
            m_heights[m_columns] = now;
            if (now > highest && m_columns < most) layItems(m_columns + 1);
            else if (m_columns > group.columns && m_heights.value(m_columns - 1, 0) <= highest) layItems(m_columns - 1);
            else break;
        }
    }

    void setFolded(bool folded)
    {
        const QRect before(m_glide->target(), size());
        if (folded) m_openSize = size();
        group.folded = folded;
        showFolded();
        keepCorner(before);
        m_groups->save();
    }

    /// The tile of a folded group, or where its items are
    QRect body() const
    {
        return group.folded ? QRect(margin, m_grip->height() + KisModernStyle::hairline, group.side, group.side) : m_buttons->geometry();
    }

    /// Its size is what it holds, at once
    void fit()
    {
        layout()->activate();
        adjustSize();
        place();
        update();
    }

    void place()
    {
        const QRect room = this->room();
        const QSize grown = roomGrowth(this);
        const QPoint wanted = m_byPointer ? m_wanted
            : m_held ? cornerFor(m_held->from, size())
                                          : QPoint(room.left() + offsetOf(group.spot.x(), room.width(), grown.width()),
                                                   room.top() + offsetOf(group.spot.y(), room.height(), grown.height()));
        const QVariant before = property("studioTarget");
        // while its edge or corner is pulled it stays under the pointer, and makes way once let go
        const bool pulled = m_widening || m_sizing;
        // dragged it stays in the hand, over whatever it passes
        const QPoint target = pulled || m_moving ? wanted : KisStudioLayout::clearOfOthers(this, QRect(wanted, size()), room).topLeft();
        m_glide->moveTo(target, pulled ? std::optional<QPoint>(wanted) : m_byPointer);
        KisStudioLayout::keepAbove(this, m_moving ? KisStudioLayout::Level::Held : KisStudioLayout::Level::Floating);
        updatePlus();
        fitSoon();
        // the modes pill keeps off where it goes
        if (!m_byPointer && property("studioTarget") != before) QApplication::postEvent(parentWidget(), new QEvent(QEvent::LayoutRequest));
    }

    /// Where it goes let go now: off everything in its way
    QRect landing() const { return KisStudioLayout::clearOfOthers(this, QRect(m_wanted, size()), room()); }

    /// Its corner at \p at, as near as there is room; \p caught by the edges and the middle
    void setCorner(const QPoint &at, bool caught = true)
    {
        const QRect room = this->room();
        const QSize grown = roomGrowth(this);
        const QPoint from = at - room.topLeft();
        group.spot = caught ? QPointF(shareOf(from.x(), room.width(), grown.width()), shareOf(from.y(), room.height(), grown.height()))
                            : QPointF(shareAt(from.x(), room.width(), grown.width()), shareAt(from.y(), room.height(), grown.height()));
    }

    /// How far \p pos (in the canvas area) is from it as it stands closed, or as opened for what is held over it
    int distanceTo(const QPoint &pos) const
    {
        // a lone item in the hand leaves no group behind
        if (isHidden() || (!group.folded && m_buttons->standing() == 0)) return std::numeric_limits<int>::max();
        auto distance = [&pos](const QRect &to) {
            return qMax(qMax(to.left() - pos.x(), pos.x() - to.right()), qMax(qMax(to.top() - pos.y(), pos.y() - to.bottom()), 0));
        };
        const int now = distance(QRect(m_glide->target(), size()));
        return m_held ? qMin(now, distance(closed())) : now;
    }

    /// \p key is held at \p pos (in the canvas area), on it or close by: the group makes room where it would go
    void hold(const QPoint &pos, const QMimeData *mime)
    {
        const QString key = KisStudioItems::keyOf(mime);
        if (group.folded) {
            m_filling = true;
            update();
            return;
        }
        if (!m_held) m_held = Held{QRect(m_glide->target(), size()), 0, m_columns};
        if (m_buttons->colors(mime, m_buttons->mapFrom(parentWidget(), pos))) {
            m_buttons->close();
        } else {
            aim(pos);
            m_buttons->open(m_held->index, m_held->columns, key);
        }
        resized();
    }

    /// What was held over it went on
    void leave()
    {
        m_filling = false;
        if (m_held) {
            m_held.reset();
            m_buttons->close();
            resized();
        }
        update();
    }

    /// Takes in what \p event lets go at \p pos (in the canvas area)
    void take(QDropEvent *event, const QPoint &pos)
    {
        const QPoint at = m_buttons->mapFrom(parentWidget(), pos);
        if (!group.folded && m_buttons->colors(event->mimeData(), at)) {
            event->setDropAction(Qt::CopyAction);
            event->accept();
            m_buttons->color(event->mimeData(), at);
            leave();
            return;
        }
        int index = group.items.size();
        if (!group.folded) {
            hold(pos, event->mimeData());
            index = m_held->index;
            // lines folded for want of height are not how it was set
            if (m_held->columns != m_columns) group.columns = m_held->columns;
            // as it is now it stays: the room becomes the item
            m_held.reset();
        }
        m_filling = false;
        const QStringList next = KisStudioItems::dropped(m_buttons, group.items, KisStudioItems::keyOf(event->mimeData()), index, event);
        // deferred: the dragged widget is still in use by its drag
        QTimer::singleShot(0, m_buttons, [this, next]() {
            m_columns = group.columns;
            m_buttons->setColumns(group.columns);
            m_buttons->setItems(next);
        });
    }

    /// Grown or shrunk by its items or its edge, it stays where it was \p before, from the side it is on
    void keepCorner(const QRect &before)
    {
        layout()->activate();
        adjustSize();
        const QRect room = this->room();
        const QSize grown = roomGrowth(this);
        const bool left = before.center().x() < parentWidget()->width() / 2;
        const int x = left ? before.x() : before.right() + 1 - width();
        // against an edge or in the middle it stays so
        auto keep = [](qreal &share, int offset, int room, int grown) {
            if (share > 0 && share < 1 && share != 0.5) share = shareAt(offset, room, grown);
        };
        qreal across = group.spot.x();
        qreal down = group.spot.y();
        keep(across, x - room.left(), room.width(), grown.width());
        keep(down, before.y() - room.top(), room.height(), grown.height());
        group.spot = QPointF(across, down);
        place();
    }

    void showCard()
    {
        m_buttons->showRestoreCard(mapToGlobal(m_grip->geometry().bottomLeft()), {[this](KisStudioItemCard *card) {
            // the tools can go back to how they come
            if (m_groups->toolsGroup() == this) {
                card->addCommand({KisIconUtils::loadIcon(QStringLiteral("view-refresh")), i18nc("@info:tooltip", "Reset tools"), [this]() {
                                      QTimer::singleShot(0, this, [this]() {
                                          show(Group::tools());
                                          m_groups->save();
                                      });
                                  }});
            }
            card->addHeaderCommand({KisIconUtils::loadIcon(QStringLiteral("edit-delete")), i18nc("@info:tooltip", "Remove"),
                                    [this]() { m_groups->remove(this); }});
        }});
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        event->accept();
        if (event->button() != Qt::LeftButton) return;
        m_pressed = true;
        m_moving = false;
        m_grab = event->pos();
        m_pressPos = globalMousePos(event);
        m_pace.start();
        m_onGrip = m_grip->geometry().contains(event->pos()) || (group.folded && body().contains(event->pos()));
        m_sizing = !m_onGrip && onFreeCorner(event->pos());
        m_widening = !m_onGrip && !m_sizing && onFreeEdge(event->pos());
        m_startAcross = qMax(1, qRound(qreal(m_buttons->width() + KisModernStyle::space1) / step()));
        m_startRows = qMax(1, qRound(qreal(m_buttons->height() + KisModernStyle::space1) / step()));
        m_setColumns = group.columns;
        m_startSide = group.side;
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        showGrip();
        if (!m_pressed) {
            const bool corner = onFreeCorner(event->pos());
            showEdge(corner || onFreeEdge(event->pos()), corner);
            return;
        }
        if (!(event->buttons() & Qt::LeftButton)) {
            // let go in another window, whose release never comes here
            letGo();
            return;
        }
        const QPoint global = globalMousePos(event);
        if (m_sizing) {
            // each tile grows by what keeps the corner nearest the pointer
            const int across = (global.x() - m_pressPos.x()) * (inLeftHalf() ? 1 : -1);
            const int down = (global.y() - m_pressPos.y()) * (growsDown() ? 1 : -1);
            const qreal more = qreal(m_startAcross * across + m_startRows * down) / (m_startAcross * m_startAcross + m_startRows * m_startRows);
            setSide(qBound(leastSide, m_startSide + qRound(more), mostSide));
            return;
        }
        if (m_widening) {
            const int more = (global.x() - m_pressPos.x()) * (inLeftHalf() ? 1 : -1);
            const int columns = qBound(1, m_startAcross + qRound(qreal(more) / step()), mostColumns);
            if (columns == m_columns) return;
            group.columns = columns;
            const QRect before(m_glide->target(), size());
            layItems(columns);
            keepCorner(before);
            update();
            return;
        }
        if (!m_moving) {
            if ((global - m_pressPos).manhattanLength() < KisModernStyle::dragDistance(event)) return;
            m_moving = true;
            setProperty(heldProperty, true);
            KisStudioLayout::keepAbove(this, KisStudioLayout::Level::Held);
            setCursor(Qt::ClosedHandCursor);
        }
        m_pace.follow(global);
        const QRect room = this->room();
        const QPoint at = parentWidget()->mapFromGlobal(global) - m_grab;
        m_byPointer = QPoint(qBound(room.left(), at.x(), room.left() + room.width()), qBound(room.top(), at.y(), room.top() + room.height()));
        // brought in slowly it stands just where it is put, as the panels do
        if (m_pace.isSlow()) setCorner(at, false);
        else setCorner(caughtByGroups(at));
        const QSize grown = roomGrowth(this);
        m_wanted = QPoint(room.left() + offsetOf(group.spot.x(), room.width(), grown.width()),
                          room.top() + offsetOf(group.spot.y(), room.height(), grown.height()));
        m_groups->placeAll();
        m_byPointer.reset();
        aimAt(global);
        // where it goes to make way, seen before it is let go
        const QRect landing = this->landing();
        if (!m_landing) m_landing = new DropMark(parentWidget());
        if (m_joint) m_landing->showAt(m_joint->mark);
        else if (m_overBar || m_overFolded || landing.topLeft() == m_wanted) m_landing->hide();
        else m_landing->showAt(landing);
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (m_buttons->takes(KisStudioItems::keyOf(event->mimeData()))) event->acceptProposedAction();
        else event->ignore();
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        m_groups->hold(mapToGlobal(event->pos()), event->mimeData());
        event->acceptProposedAction();
    }

    void dragLeaveEvent(QDragLeaveEvent *) override { m_groups->letGo(); }

    void dropEvent(QDropEvent *event) override { m_groups->drop(event, mapToGlobal(event->pos())); }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_pressed && event->button() == Qt::LeftButton) letGo();
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->accept();
        if (onFreeCorner(event->pos())) {
            // back to the size it comes with
            setSide(KisStudioToolRail::side);
            m_groups->save();
            return;
        }
        showCard();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        auto tile = [&](const QRect &rect) { paintTile(painter, rect, palette()); };
        if (group.folded) {
            tile(body());
            paintFolded(painter);
        } else {
            // the room for what is held, lit
            const QRect room = m_buttons->room();
            if (room.isValid()) {
                const QPainterPath shape = KisModernStyle::squircle(room.translated(m_buttons->pos()), KisModernStyle::tileRadius);
                QColor light = palette().color(QPalette::WindowText);
                light.setAlphaF(0.16);
                QColor ground = palette().color(QPalette::Window);
                ground.setAlphaF(0.5);
                painter.fillPath(shape, ground);
                painter.fillPath(shape, light);
                ground.setAlphaF(0.86);
            }
        }
        if (!group.folded) for (QObject *child : m_buttons->children()) {
            auto *item = qobject_cast<QWidget *>(child);
            // the drop bar is the one frame among them
            if (item && !item->isHidden() && !item->property("dropMark").toBool()) tile(item->geometry().translated(m_buttons->pos()));
        }
        if (m_grip->isVisible()) tile(QRect(m_grip->geometry().center().x() - 15, 0, 32, m_grip->height()));
        paintPulled(painter, QRectF(m_buttons->geometry()).adjusted(-2.5, -2.5, 2.5, 2.5), KisModernStyle::tileRadius);
    }

    /// The corner or edge of \p box that can be pulled
    void paintPulled(QPainter &painter, const QRectF &box, qreal radius) const
    {
        if (m_sizing || (m_edgeLit && m_cornerLit)) {
            paintCornerMark(painter, box, radius, inLeftHalf(), growsDown(), palette().color(QPalette::WindowText));
        } else if (m_edgeLit || m_widening) {
            QColor ink = palette().color(QPalette::WindowText);
            ink.setAlphaF(0.4);
            const QRectF bar(inLeftHalf() ? box.right() - 1 : box.left() - 1, box.center().y() - 10, 2, 20);
            painter.fillPath(KisModernStyle::squircle(bar, 1), ink);
        }
    }

    void showEvent(QShowEvent *event) override
    {
        QWidget::showEvent(event);
        updatePlus();
    }

    void hideEvent(QHideEvent *event) override
    {
        QWidget::hideEvent(event);
        updatePlus();
    }

    void moveEvent(QMoveEvent *event) override
    {
        QWidget::moveEvent(event);
        updatePlus();
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        updatePlus();
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    void enterEvent(QEnterEvent *event) override
#else
    void enterEvent(QEvent *event) override
#endif
    {
        QWidget::enterEvent(event);
        m_hovered = true;
        m_plusHide.stop();
        updatePlus();
        showGrip();
    }

    void leaveEvent(QEvent *event) override
    {
        QWidget::leaveEvent(event);
        m_hovered = false;
        // delayed, so the pointer can reach the "+"
        m_plusHide.start();
        showEdge(false);
        if (!m_moving) m_grip->hide();
        update();
    }

private:
    /// What is held over the group: where the group was then, the item it would go before, and how many side by side
    struct Held {
        QRect from;
        int index;
        int columns;
    };

    /// Another group which this one joins at a side: what it then holds, how many side by side, where its corner goes
    struct Joint {
        QPointer<Overlay> to;
        QStringList items;
        int columns {1};
        QPoint corner;
        QRect mark;
    };

    /// The corner of the group at \p size, grown or shrunk from \p before: the side it is on stays
    QPoint cornerFor(const QRect &before, const QSize &size) const
    {
        const bool left = before.center().x() < parentWidget()->width() / 2;
        return QPoint(left ? before.x() : before.right() + 1 - size.width(), growsDown() ? before.y() : before.bottom() + 1 - size.height());
    }

    /// The group as it stands without the room made
    QRect closed() const
    {
        const QSize size = layout()->sizeHint() - m_buttons->sizeHint() + m_buttons->closedSize();
        return QRect(cornerFor(m_held->from, size), size);
    }

    void resized()
    {
        layout()->activate();
        adjustSize();
        place();
        update();
    }

    /// Where something let go at \p pos goes: along a row it makes the row longer, below it starts a line. One
    /// item alone is a row or a column yet to be
    void aim(const QPoint &pos)
    {
        const QPoint at = pos - closed().topLeft() - m_buttons->pos();
        const QRect strip(QPoint(), m_buttons->closedSize());
        const int standing = m_buttons->standing();
        m_held->columns = m_columns;
        m_held->index = m_buttons->dropIndex(at);
        if (m_buttons->hasWide()) return;
        if (standing == 1) {
            const QPoint off = at - strip.center();
            const bool beside = qAbs(off.x()) > qAbs(off.y());
            m_held->columns = beside ? 2 : 1;
            const bool before = beside ? off.x() < 0 : off.y() < 0;
            m_held->index = before ? m_buttons->dropIndex(QPoint(0, -2 * step())) : group.items.size();
            return;
        }
        if (group.columns < standing) return;
        // the grip over a row is still the row
        const bool under = at.y() > strip.bottom();
        if (!under) m_held->index = m_buttons->dropIndex(QPoint(at.x(), strip.center().y()));
        m_held->columns = under ? standing : qMin(standing + 1, mostColumns);
    }

    bool inLeftHalf() const { return QRect(m_glide->target(), size()).center().x() < parentWidget()->width() / 2; }

    /// After the events under way: folding its lines makes its buttons again
    void fitSoon()
    {
        if (m_fitting || group.folded || m_pressed || m_held || isHidden()) return;
        m_fitting = true;
        QTimer::singleShot(0, this, [this]() {
            const int before = m_columns;
            fitLines();
            if (m_columns != before) fit();
            m_fitting = false;
        });
    }

    /// Where the next item goes: after the last in its line, in a new line under a full one, or beside it for want of room there
    QRect nextPlace() const
    {
        const QRect items = m_buttons->geometry().translated(m_glide->target());
        const int count = group.items.size();
        const bool row = m_columns > 1 && count <= m_columns;
        QPoint at(0, items.height() + KisModernStyle::space1);
        if (row) at = QPoint(items.width() + KisModernStyle::space1, 0);
        else if (!m_buttons->hasWide() && count % m_columns != 0) at = QPoint(count % m_columns * step(), count / m_columns * step());
        QRect place(items.topLeft() + at, QSize(group.side, group.side));
        const QRect area = parentWidget()->rect();
        // under or beside a panel it would be behind it
        if (KisStudioLayout::clearOfOthers(this, place, area) != place) {
            const QRect beside(QPoint(inLeftHalf() ? items.right() + 1 + KisModernStyle::space1 : items.left() - step(), items.top()), place.size());
            if (!row) return beside;
        }
        if (row && place.right() > area.right()) place.moveRight(items.left() - 1 - KisModernStyle::space1);
        else if (place.bottom() > area.bottom()) place.moveTopLeft(QPoint(inLeftHalf() ? items.right() + 1 + KisModernStyle::space1 : items.left() - step(), items.top()));
        return place;
    }

    /// The "+" while the group or it is hovered, and always for touch, which has no hover
    void updatePlus()
    {
        const bool wanted = isVisible() && !group.folded && !m_moving;
        if (!m_plus) {
            if (!wanted) return;
            m_plus = new PlusButton(parentWidget());
            m_plus->hide();
            m_plus->left = [this]() { m_plusHide.start(); };
            connect(m_plus, &QToolButton::clicked, this, [this]() {
                auto *window = qobject_cast<KisMainWindow *>(this->window());
                KisStudioFind *find = window ? window->studioFind() : nullptr;
                if (!find) return;
                find->pick(i18nc("@info:placeholder", "Add"), [this](const QString &key) {
                    auto *rail = this->window()->findChild<KisStudioToolRail *>();
                    const QString item = rail ? rail->itemOf(key) : key;
                    if (group.items.contains(item)) return;
                    // a row stays one
                    if (m_columns > 1 && group.items.size() == group.columns) group.columns = qMin(group.columns + 1, mostColumns);
                    m_columns = group.columns;
                    m_buttons->setColumns(group.columns);
                    m_buttons->setItems(group.items + QStringList{item});
                });
            });
        }
        if (wanted && (m_hovered || m_plus->underMouse() || KisTouchMode::isActive())) {
            m_plus->setGeometry(nextPlace());
            m_plus->raise();
            KisStudioMotion::showFaded(m_plus);
        } else if (!isVisible()) {
            m_plus->hide();
        } else if (m_plus->isVisible()) {
            KisStudioMotion::hideFaded(m_plus);
        }
    }

    /// A tile and the gap after it
    int step() const { return group.side + KisModernStyle::space1; }

    /// Whether its foot is what moves as it grows; one against the bottom grows up
    bool growsDown() const { return group.spot.y() < 1; }

    /// Whether \p pos is on the corner facing the open canvas, which pulls its tiles larger
    bool onFreeCorner(const QPoint &pos) const
    {
        if (group.folded || !rect().contains(pos)) return false;
        const int reach = KisModernStyle::space3;
        const QRect items = m_buttons->geometry();
        const QPoint corner(inLeftHalf() ? items.right() : items.left(), growsDown() ? items.bottom() : items.top());
        return qAbs(pos.x() - corner.x()) < reach && qAbs(pos.y() - corner.y()) < reach;
    }

    void setSide(int side)
    {
        if (side == group.side) return;
        const QRect before(m_glide->target(), size());
        group.side = side;
        m_heights.clear();
        layItems(m_columns);
        keepCorner(before);
        update();
    }

    bool onFreeEdge(const QPoint &pos) const
    {
        if (group.folded || !rect().contains(pos)) return false;
        if (pos.y() < m_buttons->y()) return false;
        return inLeftHalf() ? pos.x() >= width() - margin : pos.x() < margin;
    }

    void showFolded()
    {
        setObjectName(QStringLiteral("studioGroup"));
        m_buttons->setVisible(!group.folded);
        const QRect tile = body();
        layout()->setContentsMargins(margin, 0, margin, margin + KisModernStyle::hairline + (group.folded ? tile.height() : 0));
        m_grip->setMinimumWidth(group.folded ? tile.width() : 0);
        if (group.folded) m_grip->hide();
        setCursor(group.folded ? Qt::PointingHandCursor : Qt::ArrowCursor);
    }

    /// Its first four items, small, as a folder shows what is in it
    void paintFolded(QPainter &painter) const
    {
        const QRect tile = body();
        if (underMouse() || m_filling) {
            QColor light = palette().color(QPalette::WindowText);
            light.setAlphaF(m_filling ? 0.2 : 0.08);
            painter.fillPath(KisModernStyle::squircle(tile, KisModernStyle::tileRadius), light);
        }
        const int gap = KisModernStyle::hairline;
        const int side = (tile.width() - 2 * KisModernStyle::space1 - gap) / 2;
        const int inset = (tile.width() - 2 * side - gap) / 2;
        int at = 0;
        for (QObject *child : m_buttons->children()) {
            const auto *item = dynamic_cast<const KisStudioItemButton *>(child);
            if (!item || item->isHidden() || item->icon().isNull()) continue;
            const QRect cell(tile.x() + inset + at % 2 * (side + gap), tile.y() + inset + at / 2 * (side + gap), side, side);
            if (item->tint.isValid()) painter.fillPath(KisModernStyle::squircle(cell, KisModernStyle::cornerRadius), item->tint);
            item->icon().paint(&painter, cell.adjusted(1, 1, -1, -1));
            if (++at == 4) break;
        }
        // only values in it: three sliders
        if (at) return;
        QColor ink = palette().color(QPalette::WindowText);
        for (int i = 0; i < 3; i++) {
            const QRectF track(tile.x() + 9, tile.center().y() - 8 + 7 * i, tile.width() - 18, 3);
            ink.setAlphaF(0.25);
            painter.fillPath(KisModernStyle::squircle(track, 1.5), ink);
            ink.setAlphaF(0.8);
            painter.fillPath(KisModernStyle::squircle(QRectF(track.topLeft(), QSizeF(track.width() * (0.7 - 0.2 * i), 3)), 1.5), ink);
        }
    }

    /// The strip at \p global takes this group in when it is let go there; its place is marked
    void aimAt(const QPoint &global)
    {
        auto under = [&global](const QWidget *strip) { return strip->isVisible() && strip->rect().contains(strip->mapFromGlobal(global)); };
        KisStudioBarButtons *bar = nullptr;
        for (KisStudioBarButtons *strip : window()->findChildren<KisStudioBarButtons *>()) {
            if (strip != m_buttons && under(strip)) bar = strip;
        }
        Overlay *folded = nullptr;
        for (Overlay *other : m_groups->overlays()) {
            if (other != this && other->group.folded && other->isVisible() && other->body().contains(other->mapFromGlobal(global))) folded = other;
        }
        if (m_overFolded && m_overFolded != folded) m_overFolded->leave();
        m_overFolded = folded;
        if (folded && !folded->m_filling) {
            folded->m_filling = true;
            folded->update();
        }
        m_joint = bar || folded || m_pace.isSlow() ? std::nullopt : jointAt(QRect(m_wanted, size()));
        if (m_overBar && m_overBar != bar) m_overBar->hideDropMark();
        m_overBar = bar;
        if (bar) bar->showDropMark(m_overAt = bar->mapFromGlobal(global));
    }

    /// Where its items are, with the group's corner at \p corner
    QRect itemsAt(const QPoint &corner) const { return m_buttons->geometry().translated(corner); }

    /// How many of its items stand side by side
    int across() const { return qBound(1, m_columns, qMax(1, int(group.items.size()))); }

    /**
     * The group that this one, at \p me, touches or overlaps with a side it fits against, as bricks do: joined there,
     * every item of both keeps its place. One that doesn't fit stands beside it instead.
     */
    std::optional<Joint> jointAt(const QRect &me) const
    {
        if (group.folded) return std::nullopt;
        const int reach = snapReach(this);
        std::optional<Joint> best;
        int nearest = std::numeric_limits<int>::max();
        for (Overlay *to : m_groups->overlays()) {
            if (to == this || to->isHidden() || to->group.folded) continue;
            const QRect them(to->m_glide->target(), to->size());
            const QRect mine = itemsAt(me.topLeft());
            const QRect theirs = to->itemsAt(them.topLeft());
            // how far apart they are at each side, less than nothing where they overlap
            const QList<QPair<Qt::Edge, int>> gaps = {
                {Qt::LeftEdge, them.left() - me.right() - 1}, {Qt::RightEdge, me.left() - them.right() - 1},
                {Qt::TopEdge, them.top() - me.bottom() - 1}, {Qt::BottomEdge, me.top() - them.bottom() - 1}};
            const auto side = std::max_element(gaps.cbegin(), gaps.cend(), [](const auto &a, const auto &b) { return a.second < b.second; });
            if (side->second > reach || qAbs(side->second) >= nearest) continue;
            // along that side they have to meet, not only at a corner
            const bool beside = side->first == Qt::LeftEdge || side->first == Qt::RightEdge;
            const int shared = beside ? qMin(mine.bottom(), theirs.bottom()) - qMax(mine.top(), theirs.top())
                                      : qMin(mine.right(), theirs.right()) - qMax(mine.left(), theirs.left());
            if (2 * shared < (beside ? qMin(mine.height(), theirs.height()) : qMin(mine.width(), theirs.width()))) continue;
            Joint joint;
            joint.to = to;
            if (!fits(to, side->first, &joint)) continue;
            constexpr int bar = KisModernStyle::space1;
            switch (side->first) {
            case Qt::LeftEdge: joint.mark = QRect(theirs.left() - bar - 2, theirs.top(), bar, theirs.height()); break;
            case Qt::RightEdge: joint.mark = QRect(theirs.right() + 3, theirs.top(), bar, theirs.height()); break;
            case Qt::TopEdge: joint.mark = QRect(theirs.left(), theirs.top() - bar - 2, theirs.width(), bar); break;
            case Qt::BottomEdge: joint.mark = QRect(theirs.left(), theirs.bottom() + 3, theirs.width(), bar); break;
            }
            nearest = qAbs(side->second);
            best = joint;
        }
        return best;
    }

    /// Whether its items can stand at \p side of \p to's with every item of both in its place; \p joint gets how
    bool fits(const Overlay *to, Qt::Edge side, Joint *joint) const
    {
        const QStringList &there = to->group.items;
        const QStringList &here = group.items;
        // one that is there already is not taken twice
        if (KisStudioItems::joined(there, here, 0).size() != there.size() + here.size()) return false;
        const int acrossThere = to->across();
        const int acrossHere = across();
        const bool wide = m_buttons->hasWide() || to->m_buttons->hasWide();
        const int step = to->step();
        const QPoint corner = to->m_glide->target();
        if (side == Qt::TopEdge || side == Qt::BottomEdge) {
            const bool above = side == Qt::TopEdge;
            const QStringList &upper = above ? here : there;
            // the last line may be short, no other
            if (!wide && upper.size() % acrossThere != 0) return false;
            const bool shortRow = !above && !wide && here.size() < acrossThere && acrossHere == here.size();
            if (acrossHere != acrossThere && !shortRow) return false;
            joint->items = above ? here + there : there + here;
            joint->columns = acrossThere;
            joint->corner = above ? corner - QPoint(0, wide ? m_buttons->height() + KisModernStyle::space1 : int(here.size()) / acrossHere * step) : corner;
            return true;
        }
        if (wide || acrossHere + acrossThere > mostColumns) return false;
        const bool before = side == Qt::LeftEdge;
        const QStringList &left = before ? here : there;
        const QStringList &right = before ? there : here;
        const int acrossLeft = before ? acrossHere : acrossThere;
        const int acrossRight = before ? acrossThere : acrossHere;
        QStringList all;
        for (int l = 0, r = 0; l < left.size() || r < right.size(); l += acrossLeft, r += acrossRight) {
            // a gap in a line would pull in what comes after it
            if (all.size() % (acrossLeft + acrossRight) != 0) return false;
            const QStringList mine = left.mid(l, acrossLeft);
            const QStringList theirs = right.mid(r, acrossRight);
            if (!theirs.isEmpty() && mine.size() < acrossLeft) return false;
            all << mine << theirs;
        }
        joint->items = all;
        joint->columns = acrossLeft + acrossRight;
        joint->corner = before ? corner - QPoint(acrossHere * step, 0) : corner;
        return true;
    }

    /// Takes another group's items in, where they were let go
    void take(const Joint &joint)
    {
        group.items = joint.items;
        group.columns = joint.columns;
        m_heights.clear();
        layItems(group.columns);
        fitLines();
        layout()->activate();
        adjustSize();
        setCorner(joint.corner, false);
        // its own items stay where they are on the screen
        m_glide->moveTo(joint.corner, joint.corner);
        place();
        update();
    }

    void showGrip()
    {
        // folded, its tile is what moves it
        if (group.folded) {
            update();
            return;
        }
        if (m_grip->isVisible()) return;
        m_grip->show();
        update();
    }

    void showEdge(bool lit, bool corner = false)
    {
        if (lit == m_edgeLit && corner == m_cornerLit) return;
        m_edgeLit = lit;
        m_cornerLit = corner;
        if (corner) setCursor(inLeftHalf() == growsDown() ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
        else if (lit) setCursor(Qt::SizeHorCursor);
        else setCursor(group.folded ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }

    void letGo()
    {
        const bool changed = m_moving || (m_widening && group.columns != m_setColumns) || (m_sizing && group.side != m_startSide);
        const bool tapped = !changed && m_onGrip;
        if (m_moving && !m_overBar && !m_overFolded && !m_joint) {
            // the one moved last makes way for the others, and that is its place
            const QPoint to = landing().topLeft();
            if (to != m_wanted) setCorner(to, false);
        }
        if (m_landing) m_landing->hide();
        m_pressed = false;
        m_moving = false;
        const bool pulled = m_widening || m_sizing;
        m_widening = false;
        m_sizing = false;
        if (pulled) place();
        if (property(heldProperty).toBool()) {
            setProperty(heldProperty, QVariant());
            // whatever it was let go on or beside makes way now
            QApplication::postEvent(parentWidget(), new QEvent(QEvent::LayoutRequest));
        }
        setCursor(group.folded ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (!underMouse()) m_grip->hide();
        updatePlus();
        fitSoon();
        update();
        if (m_overBar) {
            m_overBar->takeIn(group.items, m_overAt);
            m_overBar = nullptr;
            m_groups->remove(this);
        } else if (m_overFolded) {
            m_overFolded->leave();
            m_overFolded->group.items = KisStudioItems::joined(m_overFolded->group.items, group.items, m_overFolded->group.items.size());
            m_overFolded->showFolded();
            m_overFolded = nullptr;
            m_groups->remove(this);
        } else if (m_joint) {
            if (m_joint->to) m_joint->to->take(*m_joint);
            m_joint.reset();
            m_groups->remove(this);
        } else if (changed) {
            m_groups->save();
        } else if (tapped) {
            setFolded(!group.folded);
        }
    }

    /// \p at, its edges in line with another group's or against it, when near enough
    QPoint caughtByGroups(QPoint at) const
    {
        const int reach = snapReach(this);
        int nearestX = reach + 1;
        int nearestY = reach + 1;
        const QPoint from = at;
        for (QObject *child : parentWidget()->children()) {
            auto *other = qobject_cast<QWidget *>(child);
            if (!other || other == this || other->isHidden() || !other->property(orderProperty).isValid()) continue;
            const QRect them = other->geometry();
            const QRect me(from, size());
            // only those close by
            if (!them.adjusted(-step(), -step(), step(), step()).intersects(me)) continue;
            for (int x : {them.left(), them.right() + 1 - width(), them.right() + 1, them.left() - width()}) {
                if (qAbs(x - from.x()) >= nearestX) continue;
                nearestX = qAbs(x - from.x());
                at.setX(x);
            }
            for (int y : {them.top(), them.bottom() + 1 - height(), them.bottom() + 1, them.top() - height()}) {
                if (qAbs(y - from.y()) >= nearestY) continue;
                nearestY = qAbs(y - from.y());
                at.setY(y);
            }
        }
        return at;
    }

    /// The top and bottom it can reach: clear of the bars and the timeline
    QPair<int, int> span() const
    {
        const QWidget *area = parentWidget();
        const int bars = area->property(topInsetProperty).toInt();
        const int below = area->property(bottomInsetProperty).toInt();
        // its grip shows in the gap under the bars, so the items themselves stand close to them
        // (what is around the bars' tiles is empty)
        return {qMax(KisModernStyle::hairline, bars - tileMargin - KisModernStyle::hairline), area->height() - qMax(below, area->property("studioTimelineReach").toInt()) - 6};
    }

    /// Where its corner can go, as offset and extent
    QRect room() const
    {
        const QWidget *area = parentWidget();
        const int first = span().first;
        const int last = span().second;
        // the margin around its items is part of it, so they line up with the bars
        return QRect(2, first, qMax(0, area->width() - 4 - width()), qMax(0, last - first - height()));
    }

    static constexpr int gripHeight = 10;

    KisStudioGroups *m_groups;
    DragGrip *m_grip {nullptr};
    KisStudioBarButtons *m_buttons {nullptr};
    KisStudioGlide *m_glide {nullptr};
    bool m_pressed {false};
    bool m_moving {false};
    bool m_onGrip {false};
    bool m_widening {false};
    bool m_edgeLit {false};
    /// The same for its corner, which sizes its tiles
    bool m_sizing {false};
    bool m_cornerLit {false};
    /// The tiles across and down as the pull began, how many side by side those are and how many were set
    int m_startAcross {1};
    int m_startRows {1};
    int m_setColumns {1};
    int m_startSide {KisStudioToolRail::side};
    QPoint m_grab;
    QPoint m_pressPos;
    /// Where the pointer alone puts it, while dragged, and where the catches do
    std::optional<QPoint> m_byPointer;
    QPoint m_wanted;
    QPointer<DropMark> m_landing;
    /// The strip under the pointer while dragged, and where on it
    QPointer<KisStudioBarButtons> m_overBar;
    QPoint m_overAt;
    /// The folded group under the pointer, and the side of another that this one is brought against
    QPointer<Overlay> m_overFolded;
    std::optional<Joint> m_joint;
    DragPace m_pace;
    /// An item is held over its folded tile
    bool m_filling {false};
    std::optional<Held> m_held;
    /// How many side by side it shows: more than set while there is too little height (see fitLines())
    int m_columns {1};
    /// How tall it is at each number of columns, as far as known since its items changed
    QHash<int, int> m_heights;
    bool m_fitting {false};
    bool m_laying {false};
    /// Its size as it was folded
    QSize m_openSize;
    QPointer<PlusButton> m_plus;
    QTimer m_plusHide;
    bool m_hovered {false};
};

struct KisStudioGroups::Private {
    KisMainWindow *mainWindow {nullptr};
    /// In the setting's order
    QList<Overlay *> overlays;
    bool shown {false};
    /// The group that makes room for what is held on it or close by
    QPointer<Overlay> holding;
    /// What was held over the canvas is gone, unless it shows up again at once over something beside
    QTimer gone;
    /// What the panels hold, by their names, and the strips made to show it
    QHash<QString, QStringList> panelItems;
    QHash<QString, QPointer<KisStudioBarButtons>> panelStrips;
};

KisStudioGroups::KisStudioGroups(KisMainWindow *mainWindow, QObject *parent)
    : QObject(parent)
    , d(new Private)
{
    d->mainWindow = mainWindow;
    mainWindow->setProperty("studioGroups", QVariant::fromValue<QObject *>(this));
    d->gone.setSingleShot(true);
    d->gone.setInterval(60);
    connect(&d->gone, &QTimer::timeout, this, [this]() {
        if (d->holding) d->holding->leave();
        d->holding.clear();
    });
    carryOver();
    connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, this, [this](const QString &id) {
        if (id == floatingGroupsKey) sync();
        else if (id == panelItemsKey) syncPanels();
    });
    if (QWidget *area = mainWindow->centralWidget()) area->installEventFilter(this);
    syncPanels();
    // once the rail, which knows the tools, is in its place
    QTimer::singleShot(0, this, &KisStudioGroups::sync);
}

KisStudioGroups::~KisStudioGroups() = default;

KisStudioGroups *KisStudioGroups::of(KisMainWindow *mainWindow)
{
    return mainWindow ? qobject_cast<KisStudioGroups *>(mainWindow->property("studioGroups").value<QObject *>()) : nullptr;
}

bool KisStudioGroups::takes(const QDropEvent *event)
{
    const QString key = KisStudioItems::keyOf(event->mimeData());
    if (key.isEmpty() || key.startsWith(KisStudioItems::gapPrefix())) return false;
    if (event->keyboardModifiers() & Qt::AltModifier) return true;
    // a color or a pattern fills, an effect applies, a brush from the brush list is picked
    if (KisStudioItems::isPicked(key) || !KisStudioItemDrop::effectOf(event->mimeData()).isEmpty()) return false;
    return KisStudioItems::carried().from || !KisStudioItemDrop::carries(event->mimeData());
}

bool KisStudioGroups::hold(const QPoint &globalPos, const QMimeData *mime)
{
    d->gone.stop();
    QWidget *area = d->mainWindow->centralWidget();
    const QPoint at = area->mapFromGlobal(globalPos);
    // hands aim roughly: near is on it
    int nearest = qMax(snapReach(area), KisStudioToolRail::side / 2) + 1;
    Overlay *over = nullptr;
    for (Overlay *overlay : qAsConst(d->overlays)) {
        const int distance = overlay->distanceTo(at);
        if (distance >= nearest) continue;
        nearest = distance;
        over = overlay;
    }
    if (d->holding && d->holding != over) d->holding->leave();
    d->holding = over;
    if (over) over->hold(at, mime);
    return over;
}

void KisStudioGroups::letGo()
{
    d->gone.start();
}

void KisStudioGroups::drop(QDropEvent *event, const QPoint &globalPos)
{
    if (hold(globalPos, event->mimeData())) {
        d->holding->take(event, d->mainWindow->centralWidget()->mapFromGlobal(globalPos));
        d->holding.clear();
        return;
    }
    KisStudioItems::Carried &item = KisStudioItems::carried();
    item.landed = d->mainWindow->centralWidget();
    item.copied = event->keyboardModifiers() & (Qt::AltModifier | Qt::ControlModifier);
    event->setDropAction(item.from && !item.copied ? Qt::MoveAction : Qt::CopyAction);
    event->accept();
    make(KisStudioItems::keyOf(event->mimeData()), globalPos);
}

void KisStudioGroups::addNewGroup(KisStudioItemCard *card, KisMainWindow *mainWindow, const QString &key, QWidget *strip)
{
    if (!of(mainWindow)) return;
    card->addCommand({KisIconUtils::loadIcon(QStringLiteral("studio_group")), i18nc("@action float this item over the canvas", "New group"),
                      [window = QPointer<KisMainWindow>(mainWindow), strip = QPointer<QWidget>(strip), key]() {
                          KisStudioGroups *groups = window ? of(window) : nullptr;
                          if (!groups || !strip) return;
                          // toward the middle of the canvas from its strip
                          const QWidget *area = window->centralWidget();
                          const QPoint from = strip->mapToGlobal(strip->rect().center());
                          const QPoint middle = area->mapToGlobal(area->rect().center());
                          const bool standing = strip->height() > strip->width();
                          constexpr int away = KisStudioToolRail::side + KisModernStyle::space1;
                          const QPoint by = standing ? QPoint(middle.x() < from.x() ? -2 * away : 2 * away, 0)
                                                     : QPoint(0, middle.y() < from.y() ? -2 * away : 2 * away);
                          groups->make(key, from + by);
                      }});
}

void KisStudioGroups::make(const QString &key, const QPoint &globalPos)
{
    QWidget *area = d->mainWindow->centralWidget();
    if (key.isEmpty() || !area) return;
    auto *overlay = new Overlay(this, d->mainWindow, area);
    overlay->group.items = QStringList{key};
    overlay->setProperty(orderProperty, d->overlays.isEmpty() ? 0 : d->overlays.last()->property(orderProperty).toInt() + 1);
    overlay->show(overlay->group);
    overlay->setCorner(area->mapFromGlobal(globalPos) - overlay->rect().center());
    d->overlays << overlay;
    // after the drop that made it is done with
    QTimer::singleShot(0, this, &KisStudioGroups::save);
}

void KisStudioGroups::carryOver()
{
    const QString viewMadeKey = QStringLiteral("StudioViewGroupMade");
    const QString toolsMadeKey = QStringLiteral("StudioToolsGroupMade");
    KisConfig cfg(false);
    const bool viewMade = cfg.readEntry(viewMadeKey, false);
    if (viewMade && cfg.readEntry(toolsMadeKey, false)) return;
    QList<Group> groups;
    if (!cfg.readEntry<QString>(floatingGroupsKey, QString()).isEmpty()) groups = readGroups();
    // the pill of the view's commands keeps its buttons and its place, or that it was hidden
    if (!viewMade && cfg.readEntry("StudioViewPill", true)) {
        Group view = Group::view();
        const QStringList items = cfg.readEntry<QStringList>(QStringLiteral("StudioViewPillItems"), QStringList());
        if (!items.isEmpty()) view.items = items + QStringList{KisStudioItems::zoomKey()};
        view.columns = qMin(int(view.items.size()), mostColumns);
        if (!cfg.readEntry<QString>(QStringLiteral("StudioLayoutViewPillSpot"), QString()).isEmpty()) view.spot = readSpot(QStringLiteral("StudioLayoutViewPillSpot"));
        groups << view;
    }
    // the tool rail: what it held, where it stood and how
    if (!cfg.readEntry(toolsMadeKey, false)) {
        Group tools = Group::tools();
        tools.items = KisStudioToolRail::withLine(KisStudioToolRail::untouchedNow(KisStudioToolRail::itemsBeforeGroups()));
        tools.columns = qBound(1, cfg.readEntry<int>(QStringLiteral("StudioLayoutToolRailColumns"), 1), mostColumns);
        tools.side = qBound(leastSide, cfg.readEntry<int>(QStringLiteral("StudioLayoutToolRailToolSize"), KisStudioToolRail::side), mostSide);
        tools.folded = cfg.readEntry<bool>(QStringLiteral("StudioLayoutToolRailTucked"), false);
        // across was from the side it stood on
        tools.spot = readSpot(QStringLiteral("StudioLayoutToolRailSpot"));
        if (cfg.readEntry<QString>(QStringLiteral("StudioLayoutToolRailSide"), QString()) == QLatin1String("right")) tools.spot.setX(1 - tools.spot.x());
        groups.prepend(tools);
    }
    cfg.writeEntry(viewMadeKey, true);
    cfg.writeEntry(toolsMadeKey, true);
    cfg.writeEntry(floatingGroupsKey, written(groups));
}

void KisStudioGroups::setShown(bool shown)
{
    d->shown = shown;
    updateVisible();
}

bool KisStudioGroups::isShown() const
{
    return d->shown;
}

QList<KisStudioGroups::Overlay *> KisStudioGroups::overlays() const
{
    return d->overlays;
}

KisStudioGroups::Overlay *KisStudioGroups::toolsGroup() const
{
    QList<Group> groups;
    for (const Overlay *overlay : qAsConst(d->overlays)) groups << overlay->group;
    return d->overlays.value(toolsAmong(groups));
}

KisStudioBarButtons *KisStudioGroups::toolButtons() const
{
    Overlay *tools = toolsGroup();
    return tools ? tools->buttons() : nullptr;
}

QStringList KisStudioGroups::tools() const
{
    const Overlay *tools = toolsGroup();
    return tools ? tools->group.items : QStringList();
}

void KisStudioGroups::setTools(const QStringList &items)
{
    if (Overlay *tools = toolsGroup()) tools->buttons()->setItems(items);
    else saveTools(items);
}

QStringList KisStudioGroups::savedTools()
{
    const QList<Group> groups = readGroups();
    const int tools = toolsAmong(groups);
    return tools < 0 ? QStringList() : groups[tools].items;
}

void KisStudioGroups::saveTools(const QStringList &items)
{
    QList<Group> groups = readGroups();
    int tools = toolsAmong(groups);
    if (tools < 0) {
        groups.prepend(Group::tools());
        tools = 0;
    }
    groups[tools].items = items;
    KisSettingsRegistry::instance()->setValue(floatingGroupsKey, written(groups));
}

QList<QWidget *> KisStudioGroups::widgets() const
{
    QList<QWidget *> widgets;
    for (Overlay *overlay : qAsConst(d->overlays)) widgets << overlay;
    return widgets;
}

Qt::Edge KisStudioGroups::edgeOf(const QWidget *group)
{
    const QRect at = group->geometry();
    const QRect area = group->parentWidget()->rect();
    const QList<QPair<int, Qt::Edge>> edges = {{at.left(), Qt::LeftEdge}, {area.right() - at.right(), Qt::RightEdge},
                                               {at.top(), Qt::TopEdge}, {area.bottom() - at.bottom(), Qt::BottomEdge}};
    return std::min_element(edges.cbegin(), edges.cend(), [](const auto &a, const auto &b) { return a.first < b.first; })->second;
}

bool KisStudioGroups::holds(const QWidget *widget)
{
    for (; widget && !widget->isWindow(); widget = widget->parentWidget()) {
        if (widget->property(orderProperty).isValid()) return true;
    }
    return false;
}

void KisStudioGroups::showMissing()
{
    for (Overlay *overlay : qAsConst(d->overlays)) overlay->buttons()->showMissing();
}

void KisStudioGroups::updateVisible()
{
    for (Overlay *overlay : qAsConst(d->overlays)) overlay->setVisible(d->shown || (isPeeking && isPeeking(overlay)));
    placeAll();
}

void KisStudioGroups::placeAll()
{
    for (Overlay *overlay : qAsConst(d->overlays)) overlay->place();
}

void KisStudioGroups::remove(Overlay *overlay)
{
    overlay->group.items.clear();
    // after its card has closed
    QTimer::singleShot(0, this, &KisStudioGroups::save);
}

void KisStudioGroups::save()
{
    QList<Group> groups;
    for (const Overlay *overlay : qAsConst(d->overlays)) {
        if (!overlay->group.items.isEmpty()) groups << overlay->group;
    }
    KisSettingsRegistry::instance()->setValue(floatingGroupsKey, written(groups));
    sync();
}

void KisStudioGroups::sync()
{
    QWidget *area = d->mainWindow->centralWidget();
    if (!area) return;
    const QList<Group> saved = readGroups();
    // an emptied one goes itself, so the rest keep their widgets
    for (int i = d->overlays.size() - 1; i >= 0; i--) {
        if (d->overlays[i]->group.items.isEmpty() || (i >= saved.size() && d->overlays.size() > saved.size())) {
            d->overlays[i]->hide();
            d->overlays[i]->setProperty(orderProperty, QVariant());
            d->overlays.takeAt(i)->deleteLater();
        }
    }
    for (int i = 0; i < saved.size(); i++) {
        if (i >= d->overlays.size()) d->overlays << new Overlay(this, d->mainWindow, area);
        d->overlays[i]->setProperty(orderProperty, i);
        const Group &group = saved[i];
        if (group.json() != d->overlays[i]->group.json() || d->overlays[i]->isHidden()) d->overlays[i]->show(group);
        else d->overlays[i]->fit();
    }
    // the number keys are the tools' buttons
    for (Overlay *overlay : qAsConst(d->overlays)) {
        if (overlay != toolsGroup()) overlay->buttons()->setNumbered(false);
    }
    if (KisStudioBarButtons *tools = toolButtons()) tools->setNumbered(true);
    updateVisible();
    // the modes pill keeps off them
    QApplication::postEvent(area, new QEvent(QEvent::LayoutRequest));
}

KisStudioBarButtons *KisStudioGroups::panelItems(const QString &panel)
{
    const QStringList items = d->panelItems.value(panel);
    if (items.isEmpty()) return nullptr;
    QPointer<KisStudioBarButtons> &strip = d->panelStrips[panel];
    if (!strip) {
        strip = new KisStudioBarButtons(d->mainWindow, nullptr, KisStudioBarButtons::Floating);
        strip->store = [this, panel](const QStringList &items) { setPanelItems(panel, items); };
        strip->show(items, 1);
    }
    return strip;
}

void KisStudioGroups::dropOnPanel(const QString &panel, QDropEvent *event)
{
    const QStringList items = d->panelItems.value(panel);
    const QStringList next = KisStudioItems::dropped(panelItems(panel), items, KisStudioItems::keyOf(event->mimeData()), items.size(), event);
    // a panel without a strip yet took it as well
    if (!KisStudioItems::carried().landed) KisStudioItems::carried().landed = d->mainWindow;
    // deferred: the dragged widget is still in use by its drag
    QTimer::singleShot(0, this, [this, panel, next]() { setPanelItems(panel, next); });
}

void KisStudioGroups::setPanelItems(const QString &panel, const QStringList &items)
{
    QJsonObject all;
    for (auto it = d->panelItems.constBegin(); it != d->panelItems.constEnd(); ++it) {
        if (it.key() != panel) all.insert(it.key(), QJsonArray::fromStringList(it.value()));
    }
    if (!items.isEmpty()) all.insert(panel, QJsonArray::fromStringList(items));
    KisSettingsRegistry::instance()->setValue(panelItemsKey, all.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(all).toJson(QJsonDocument::Compact)));
    syncPanels();
}

void KisStudioGroups::syncPanels()
{
    QHash<QString, QStringList> all;
    const QJsonObject saved = QJsonDocument::fromJson(KisConfig(true).readEntry<QString>(panelItemsKey, QString()).toUtf8()).object();
    for (auto it = saved.begin(); it != saved.end(); ++it) {
        Q_FOREACH (const QJsonValue &item, it.value().toArray()) all[it.key()] << item.toString();
    }
    if (all == d->panelItems) return;
    d->panelItems = all;
    Q_FOREACH (const QString &panel, d->panelStrips.keys()) {
        KisStudioBarButtons *strip = d->panelStrips.value(panel);
        if (strip && all.contains(panel)) {
            strip->show(all.value(panel), strip->columns());
        } else {
            d->panelStrips.remove(panel);
            if (!strip) continue;
            strip->hide();
            strip->deleteLater();
        }
    }
    Q_EMIT panelItemsChanged();
}

bool KisStudioGroups::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == d->mainWindow->centralWidget() && (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest)) placeAll();
    return QObject::eventFilter(watched, event);
}
