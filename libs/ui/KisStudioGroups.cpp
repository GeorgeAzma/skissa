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
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QTimer>
#include <QVBoxLayout>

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
#include "KisStudioGlass.h"
#include "KisStudioGlide.h"
#include "KisStudioItemButton.h"
#include "KisStudioItemCard.h"
#include "KisStudioItemDrop.h"
#include "KisStudioItems.h"
#include "KisStudioLayoutParts_p.h"
#include "KisStudioReach.h"
#include "KisStudioToolRail.h"
#include "KisStudioTools.h"

using namespace KisStudioLayoutParts;

namespace
{
const QString floatingGroupsKey = QStringLiteral("StudioGroups");
const QString panelItemsKey = QStringLiteral("StudioPanelItems");
constexpr int mostColumns = 12;
constexpr int margin = KisModernStyle::space1;
constexpr int step = KisStudioToolRail::side + KisModernStyle::space1;

const QString brushKind = QStringLiteral("brush");
const QString selectKind = QStringLiteral("select");

/// What \p tool is for: painting, selecting, or a thing of its own
QString kindOf(const QString &tool)
{
    if (KisStudioBarButtons::paintsWithBrush(tool)) return brushKind;
    KoToolFactoryBase *factory = KoToolRegistry::instance()->value(tool);
    return factory && factory->section() == ToolBoxSection::Select ? selectKind : tool;
}

struct Group {
    QStringList items;
    int columns {1};
    /// Shares of the room it can move in (see shareOf())
    QPointF spot;
    /// The kind of tools it shows with (see kindOf()); empty: always
    QString with;
    /// Put away into one tile that pictures what it holds
    bool folded {false};

    QJsonObject json() const
    {
        return {{QStringLiteral("items"), QJsonArray::fromStringList(items)},
                {QStringLiteral("columns"), columns},
                {QStringLiteral("x"), spot.x()},
                {QStringLiteral("y"), spot.y()},
                {QStringLiteral("with"), with},
                {QStringLiteral("folded"), folded}};
    }

    static Group from(const QJsonObject &json)
    {
        Group group;
        Q_FOREACH (const QJsonValue &item, json[QStringLiteral("items")].toArray()) group.items << item.toString();
        group.columns = qBound(1, json[QStringLiteral("columns")].toInt(1), mostColumns);
        group.spot = QPointF(qBound(0.0, json[QStringLiteral("x")].toDouble(), 1.0), qBound(0.0, json[QStringLiteral("y")].toDouble(), 1.0));
        group.with = json[QStringLiteral("with")].toString(json[QStringLiteral("brushTools")].toBool() ? brushKind : QString());
        group.folded = json[QStringLiteral("folded")].toBool();
        return group;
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
        setObjectName(QStringLiteral("studioGroup"));
        setMouseTracking(true);
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(margin, 0, margin, margin + KisModernStyle::hairline);
        layout->setSpacing(KisModernStyle::hairline);
        layout->setSizeConstraint(QLayout::SetFixedSize);
        m_grip = new DragGrip(this);
        m_grip->setToolTip(QString());
        m_grip->rightClicked = [this]() { showCard(); };
        QSizePolicy policy = m_grip->sizePolicy();
        policy.setRetainSizeWhenHidden(true);
        m_grip->setSizePolicy(policy);
        m_grip->hide();
        layout->addWidget(m_grip);
        m_buttons = new KisStudioBarButtons(mainWindow, this, KisStudioBarButtons::Floating);
        m_buttons->store = [this](const QStringList &items) {
            group.items = items;
            // laid out again once this is done, its corner where it was
            const QRect before(m_glide->target(), size());
            QTimer::singleShot(0, this, [this, before]() {
                keepCorner(before);
                m_groups->save();
            });
        };
        layout->addWidget(m_buttons);
        setAcceptDrops(true);
        m_glide = new KisStudioGlide(this);
    }

    Group group;

    void show(const Group &next)
    {
        group = next;
        m_buttons->show(group.items, group.columns);
        showFolded();
        fit();
    }

    void setFolded(bool folded)
    {
        const QRect before(m_glide->target(), size());
        group.folded = folded;
        showFolded();
        keepCorner(before);
        m_groups->save();
    }

    /// The tile of a folded group, or where its items are
    QRect body() const
    {
        return group.folded ? QRect(margin, m_grip->height() + KisModernStyle::hairline, KisStudioToolRail::side, KisStudioToolRail::side)
                            : m_buttons->geometry();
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
                                          : QPoint(room.left() + offsetOf(group.spot.x(), room.width(), grown.width()),
                                                   room.top() + offsetOf(group.spot.y(), room.height(), grown.height()));
        m_glide->moveTo(KisStudioLayout::clearOfOthers(this, QRect(wanted, size()), room).topLeft(), m_byPointer);
        KisStudioLayout::keepAbove(this);
    }

    /// Its corner at \p at, as near as there is room
    void setCorner(const QPoint &at)
    {
        const QRect room = this->room();
        const QSize grown = roomGrowth(this);
        group.spot = QPointF(shareOf(at.x() - room.left(), room.width(), grown.width()), shareOf(at.y() - room.top(), room.height(), grown.height()));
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
            const QString tool = KisStudioTools::activeToolId();
            const QString kind = kindOf(tool);
            KoToolFactoryBase *factory = KoToolRegistry::instance()->value(tool);
            if (factory) {
                const QString text = kind == brushKind ? i18nc("@option:check a group of tools shows only while painting", "Only with brushes")
                    : kind == selectKind ? i18nc("@option:check a group of tools shows only while selecting", "Only with selection tools")
                    : i18nc("@option:check a group of tools shows only with the tool %1", "Only with %1", KisStudioToolRail::toolName(factory));
                KisStudioItemCard::Command only {KisIconUtils::loadIcon(kind == brushKind ? QStringLiteral("studio_brushes") : factory->iconName()), text,
                                                 [this, kind]() {
                                                     group.with = group.with == kind ? QString() : kind;
                                                     m_groups->save();
                                                 }};
                only.checkable = true;
                only.checked = group.with == kind;
                card->addCommand(only);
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
        m_onGrip = m_grip->geometry().contains(event->pos()) || (group.folded && body().contains(event->pos()));
        m_widening = !m_onGrip && onFreeEdge(event->pos());
        m_startColumns = qRound(qreal(m_buttons->width() + KisModernStyle::space1) / step);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        showGrip();
        if (!m_pressed) {
            showEdge(onFreeEdge(event->pos()));
            return;
        }
        if (!(event->buttons() & Qt::LeftButton)) {
            // let go in another window, whose release never comes here
            letGo();
            return;
        }
        const QPoint global = globalMousePos(event);
        if (m_widening) {
            const int more = (global.x() - m_pressPos.x()) * (inLeftHalf() ? 1 : -1);
            const int columns = qBound(1, m_startColumns + qRound(qreal(more) / step), mostColumns);
            if (columns == group.columns) return;
            group.columns = columns;
            const QRect before(m_glide->target(), size());
            m_buttons->show(group.items, columns);
            keepCorner(before);
            update();
            return;
        }
        if (!m_moving) {
            if ((global - m_pressPos).manhattanLength() < KisModernStyle::dragDistance(event)) return;
            m_moving = true;
            setProperty(heldProperty, true);
            raise();
            setCursor(Qt::ClosedHandCursor);
        }
        const QRect room = this->room();
        const QPoint at = parentWidget()->mapFromGlobal(global) - m_grab;
        m_byPointer = QPoint(qBound(room.left(), at.x(), room.left() + room.width()), qBound(room.top(), at.y(), room.top() + room.height()));
        setCorner(caughtByGroups(at));
        const QSize grown = roomGrowth(this);
        m_wanted = QPoint(room.left() + offsetOf(group.spot.x(), room.width(), grown.width()),
                          room.top() + offsetOf(group.spot.y(), room.height(), grown.height()));
        m_groups->placeAll();
        m_byPointer.reset();
        aimAt(global);
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (!group.folded || KisStudioItems::keyOf(event->mimeData()).isEmpty()) {
            event->ignore();
            return;
        }
        event->acceptProposedAction();
        m_filling = true;
        update();
    }

    void dragLeaveEvent(QDragLeaveEvent *) override
    {
        m_filling = false;
        update();
    }

    void dropEvent(QDropEvent *event) override
    {
        m_filling = false;
        update();
        const QStringList next = KisStudioItems::dropped(this, group.items, KisStudioItems::keyOf(event->mimeData()), group.items.size(), event);
        // deferred: the dragged widget is still in use by its drag
        QTimer::singleShot(0, m_buttons, [this, next]() { m_buttons->setItems(next); });
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_pressed && event->button() == Qt::LeftButton) letGo();
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->accept();
        showCard();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor ground = palette().color(QPalette::Window);
        ground.setAlphaF(0.86);
        auto tile = [&](const QRect &rect) {
            const qreal radius = qMin<qreal>(KisModernStyle::tileRadius, rect.height() / 3.0);
            KisStudioGlass::paintShadow(painter, rect, radius, margin, 40, 1);
            painter.fillPath(KisModernStyle::squircle(rect, radius), ground);
        };
        if (group.folded) {
            tile(body());
            paintFolded(painter);
        } else for (QObject *child : m_buttons->children()) {
            auto *item = qobject_cast<QWidget *>(child);
            // the drop bar is the one frame among them
            if (item && !item->isHidden() && !item->property("dropMark").toBool()) tile(item->geometry().translated(m_buttons->pos()));
        }
        if (m_grip->isVisible()) tile(QRect(m_grip->geometry().center().x() - 15, 0, 32, m_grip->height()));
        if (m_edgeLit || m_widening) {
            // the edge that can be pulled
            QColor ink = palette().color(QPalette::WindowText);
            ink.setAlphaF(0.4);
            const QRect inside = m_buttons->geometry();
            painter.fillPath(KisModernStyle::squircle(QRectF(inLeftHalf() ? width() - 2.5 : 0.5, inside.center().y() - 10, 2, 20), 1), ink);
        }
    }

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    void enterEvent(QEnterEvent *event) override
#else
    void enterEvent(QEvent *event) override
#endif
    {
        QWidget::enterEvent(event);
        showGrip();
    }

    void leaveEvent(QEvent *event) override
    {
        QWidget::leaveEvent(event);
        showEdge(false);
        if (!m_moving) m_grip->hide();
        update();
    }

private:
    bool inLeftHalf() const { return geometry().center().x() < parentWidget()->width() / 2; }

    bool onFreeEdge(const QPoint &pos) const
    {
        if (group.folded || !rect().contains(pos) || pos.y() < m_buttons->y()) return false;
        return inLeftHalf() ? pos.x() >= width() - margin : pos.x() < margin;
    }

    void showFolded()
    {
        const QRect tile = body();
        m_buttons->setVisible(!group.folded);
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

    /// The strip or folded group at \p global takes this group in when it is let go there; its place is marked
    void aimAt(const QPoint &global)
    {
        auto under = [&global](const QWidget *strip) { return strip->isVisible() && strip->rect().contains(strip->mapFromGlobal(global)); };
        KisStudioBarButtons *bar = nullptr;
        for (KisStudioBarButtons *strip : window()->findChildren<KisStudioBarButtons *>()) {
            if (strip != m_buttons && under(strip)) bar = strip;
        }
        auto *rail = window()->findChild<KisStudioToolRail *>();
        if (bar || (rail && !under(rail))) rail = nullptr;
        if (m_overBar && m_overBar != bar) m_overBar->hideDropMark();
        if (m_overRail && m_overRail != rail) m_overRail->hideDropMark();
        m_overBar = bar;
        m_overRail = rail;
        if (bar) bar->showDropMark(m_overAt = bar->mapFromGlobal(global));
        if (rail) rail->showDropMark(m_overAt = rail->mapFromGlobal(global));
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

    void showEdge(bool lit)
    {
        if (lit == m_edgeLit) return;
        m_edgeLit = lit;
        if (lit) setCursor(Qt::SizeHorCursor);
        else setCursor(group.folded ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }

    void letGo()
    {
        const bool changed = m_moving || (m_widening && group.columns != m_startColumns);
        const bool tapped = !changed && m_onGrip;
        m_pressed = false;
        m_moving = false;
        m_widening = false;
        if (property(heldProperty).toBool()) {
            setProperty(heldProperty, QVariant());
            // whatever it was let go on or beside makes way now
            QApplication::postEvent(parentWidget(), new QEvent(QEvent::LayoutRequest));
        }
        setCursor(group.folded ? Qt::PointingHandCursor : Qt::ArrowCursor);
        if (!underMouse()) m_grip->hide();
        update();
        if (m_overBar || m_overRail) {
            const QStringList items = group.items;
            if (m_overBar) m_overBar->takeIn(items, m_overAt);
            else m_overRail->takeIn(items, m_overAt);
            m_overBar = nullptr;
            m_overRail = nullptr;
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
        const int reach = snapReach(this) / 2;
        int nearestX = reach + 1;
        int nearestY = reach + 1;
        const QPoint from = at;
        for (QObject *child : parentWidget()->children()) {
            auto *other = qobject_cast<QWidget *>(child);
            if (!other || other == this || other->isHidden() || !other->property(orderProperty).isValid()) continue;
            const QRect them = other->geometry();
            const QRect me(from, size());
            // only those close by
            if (!them.adjusted(-step, -step, step, step).intersects(me)) continue;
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

    /// Where its corner can go, as offset and extent: clear of the bars and the timeline
    QRect room() const
    {
        const QWidget *area = parentWidget();
        const int top = qMax(10, area->property(topInsetProperty).toInt() + 6);
        const int bottom = qMax(area->property(bottomInsetProperty).toInt(), area->property("studioTimelineReach").toInt());
        return QRect(6, top, qMax(0, area->width() - 12 - width()), qMax(0, area->height() - bottom - 6 - top - height()));
    }

    KisStudioGroups *m_groups;
    DragGrip *m_grip {nullptr};
    KisStudioBarButtons *m_buttons {nullptr};
    KisStudioGlide *m_glide {nullptr};
    bool m_pressed {false};
    bool m_moving {false};
    bool m_onGrip {false};
    bool m_widening {false};
    bool m_edgeLit {false};
    int m_startColumns {1};
    QPoint m_grab;
    QPoint m_pressPos;
    /// Where the pointer alone puts it, while dragged, and where the catches do
    std::optional<QPoint> m_byPointer;
    QPoint m_wanted;
    /// The strip under the pointer while dragged, and where on it
    QPointer<KisStudioBarButtons> m_overBar;
    QPointer<KisStudioToolRail> m_overRail;
    QPoint m_overAt;
    /// An item is held over its folded tile
    bool m_filling {false};
};

struct KisStudioGroups::Private {
    KisMainWindow *mainWindow {nullptr};
    /// In the setting's order
    QList<Overlay *> overlays;
    bool shown {false};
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
    connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, this, [this](const QString &id) {
        if (id == floatingGroupsKey) sync();
        else if (id == panelItemsKey) syncPanels();
    });
    if (KoToolManager *tools = KisStudioTools::manager(mainWindow)) {
        connect(tools, &KoToolManager::changedTool, this, &KisStudioGroups::updateVisible);
    }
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

void KisStudioGroups::drop(QDropEvent *event, const QPoint &globalPos)
{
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
                          const QPoint by = standing ? QPoint(middle.x() < from.x() ? -2 * step : 2 * step, 0)
                                                     : QPoint(0, middle.y() < from.y() ? -2 * step : 2 * step);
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

void KisStudioGroups::setShown(bool shown)
{
    d->shown = shown;
    updateVisible();
}

void KisStudioGroups::updateVisible()
{
    const QString kind = kindOf(KisStudioTools::activeToolId());
    for (Overlay *overlay : qAsConst(d->overlays)) {
        overlay->setVisible(d->shown && (overlay->group.with.isEmpty() || overlay->group.with == kind));
    }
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
    QJsonArray groups;
    for (const Overlay *overlay : qAsConst(d->overlays)) {
        if (!overlay->group.items.isEmpty()) groups << overlay->group.json();
    }
    KisSettingsRegistry::instance()->setValue(floatingGroupsKey, groups.isEmpty() ? QString() : QString::fromUtf8(QJsonDocument(groups).toJson(QJsonDocument::Compact)));
    sync();
}

void KisStudioGroups::sync()
{
    QWidget *area = d->mainWindow->centralWidget();
    if (!area) return;
    const QJsonArray saved = QJsonDocument::fromJson(KisConfig(true).readEntry<QString>(floatingGroupsKey, QString()).toUtf8()).array();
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
        const Group group = Group::from(saved[i].toObject());
        if (group.json() != d->overlays[i]->group.json() || d->overlays[i]->isHidden()) d->overlays[i]->show(group);
        else d->overlays[i]->fit();
    }
    updateVisible();
    // the zoom pill keeps off them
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
