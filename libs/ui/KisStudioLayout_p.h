/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOLAYOUT_P_H
#define KISSTUDIOLAYOUT_P_H

#include "KisStudioPanelColumn_p.h"

// What KisStudioLayout keeps, shared by the files that make it up: KisStudioLayout.cpp (entering, leaving,
// arrangement, events), KisStudioLayoutPanels.cpp (panels, flyouts, groups) and KisStudioLayoutBars.cpp (the
// rails, the top bar and their chips)

struct KisStudioLayout::Private
{
    KisMainWindow *mainWindow {nullptr};
    bool active {false};
    /// Arranging again after an undo: nothing done then is a step of its own
    bool reloadingArrangement {false};
    bool commitPending {false};
    /// The panel buttons as a gesture left them, written in its step (see setRailPanels())
    bool panelsPending {false};
    QStringList pendingPanels;

    /// The strip of panel buttons above the pinned panels
    QPointer<QToolBar> rail;
    QPointer<QToolButton> addPanelButton;
    QPointer<KisStudioGroups> floatingGroups;
    /// The animation timeline and the glass strip holding it, neither a pinned panel nor a flyout
    QPointer<QDockWidget> timeline;
    QPointer<QWidget> timelineHolder;
    /// It was open when its button went, so an undo opens it again
    bool timelineLeftOpen {false};
    /// Waits for a still image's first key
    QMetaObject::Connection firstKey;
    /// Knows the tools, for every group
    QPointer<KisStudioToolRail> toolRail;
    QPointer<QWidget> windowHandle;
    /// Holds the tool chip, the tool options, size and opacity
    QPointer<QToolBar> topBar;
    /// The bar's arrangeable switches and commands, after the brush's own controls
    QPointer<QToolBar> buttonsBar;
    QPointer<QWidget> findField;
    QPointer<QAction> findFieldAction;
    QPointer<QWidget> settingsButton;
    QPointer<QAction> settingsButtonAction;
    QPointer<KisStudioSettings> settings;
    /// When the main menu last closed: a press on its button closes it, and the click that follows mustn't open it again
    /// The brush bar whose menu buttons were switched to open on a long press, and those buttons
    QPointer<QToolBar> placedOnBar;
    QList<QPointer<QToolButton>> delayedPopups;
    /// Toolbar entries that duplicate the top bar's scrubbers
    QList<QPointer<QAction>> hiddenToolbarActions;
    /// Toolbar entries shown only for the tools they matter to
    QList<QPointer<QAction>> contextActions;
    /// Toolbars that only duplicate the main menu or shortcuts
    QList<QPointer<QToolBar>> hiddenToolBars;
    /// The side and order the pinned panels were last arranged in
    QString arrangement;
    QStringList railPanels;
    QHash<QString, QAction *> railActions;
    /// Rail buttons are inserted before this
    QAction *railSpacer {nullptr};

    /// State of dragging a rail button to reorder it
    struct RailDrag {
        QPointer<QToolButton> button;
        QString id;
        QPoint pressPos;
        bool active {false};
        int targetIndex {-1};
    } railDrag;
    QPointer<QFrame> dropIndicator;
    /// Shows where a dragged panel would land beside the canvas
    QPointer<DropMark> panelIndicator;

    /// Looked up once: canvas-only mode asks at every pointer move
    QPointer<QAction> canvasOnlyAction;
    QPointer<QMdiArea> mdiArea;
    QSet<QString> pinned;
    /// Pinned panels put away with their button: normalize() leaves them hidden
    QSet<QString> hiddenPinned;
    QHash<QString, int> heights;
    QSet<QString> folded;
    QHash<QString, QPointer<PanelGrip>> grips;
    QPointer<KisStudioPanelColumn> panelColumn;
    /// The groups of pinned panels other than the column with the panel buttons: 1 across the canvas from it,
    /// then floating ones, each a column of its own
    QMap<int, QPointer<KisStudioPanelColumn>> groupColumns;
    /// Shown in place of Krita's welcome page, which is kept aside meanwhile
    QPointer<KisStudioStartPage> startPage;
    QPointer<QWidget> classicWelcome;
    /// Which group each pinned panel is in, where it isn't the column with the panel buttons
    QHash<QString, int> groups;
    QPointer<TopPill> topPill;
    QPointer<TopPill> windowPill;
    /// In canvas-only mode, what the pointer brought back by nearing its edge (see peek())
    QList<QPointer<QWidget>> peeking;
    QPointer<QToolBar> windowBar;
    bool panelsLeft {false};
    /// Where the top bar was dragged to (see shareOf())
    QPointF topBarSpot;
    bool panelsTucked {false};
    bool topBarTucked {false};
    /// Where the bars were when the groups were last placed: the groups keep off them (see barRects)
    QVector<QRect> barsPlacedFor;
    QPointer<QWidget> stripGrip;
    /// The pinned panels' lanes in their groups, for those not in the first (see lanesKey)
    QHash<QString, int> lanes;
    /// Each group's lanes' widths, left to right
    QHash<int, QVector<int>> laneWidths;

    /// The unpinned panel open over the canvas, and the widget it opened from (it is placed below it)
    QPointer<QDockWidget> flyout;
    QPointer<FlyoutWindow> flyoutWindow;
    QPointer<QWidget> flyoutAnchor;
    QPointer<QToolButton> toolChip;
    /// The flyout needs refitting to its contents
    bool flyoutRefit {false};
    QPointer<QAction> toolChipAction;
    QPointer<KisStudioToolStrip> toolStrip;
    QPointer<QAction> toolStripAction;
    QPointer<QAction> brushValuesAction;
    /// The opacity among them, left out for tools that only use the brush's size
    QPointer<QWidget> opacityValue;
    QPointer<QWidget> sizeValue;
    /// The brush bar's preset button: a click opens the brush picker, the wheel steps through your brushes
    QPointer<QWidget> presetChip;
    QString presetChipToolTip;
    QPointer<QToolButton> documentButton;
    QPointer<QAction> documentButtonAction;
    QPointer<KisStudioCanvasHud> hud;
    QPointer<KisStudioEffectOverlay> effectOverlay;
    KisStudioWindowFrame *frame {nullptr};
    QPointer<QAction> windowButtonsAction;

    /// A docker's title bar and features, restored when leaving the Studio layout
    struct ClassicDock {
        QPointer<QWidget> titleBar;
        QDockWidget::DockWidgetFeatures features;
    };
    QHash<QDockWidget *, ClassicDock> classicDocks;
    /// Take away Skissa's pages over Krita's panels (KisStudioPanelPages)
    QList<std::function<void()>> pageUndos;
    /// Every docker except the toolbox
    QSet<QDockWidget *> panels;
    QVector<QMetaObject::Connection> connections;

    /// The pinned panels in stacking order: rail order first, then the rest
    QStringList pinnedOrder() const
    {
        QStringList order;
        Q_FOREACH (const QString &id, railPanels) {
            if (pinned.contains(id)) order << id;
        }
        Q_FOREACH (const QString &id, pinned) {
            if (!order.contains(id)) order << id;
        }
        return order;
    }

    int groupOf(const QString &id) const { return groups.value(id, 0); }
    int laneOf(const QString &id) const { return lanes.value(id, 0); }

    /// Every column of pinned panels, the one with the panel buttons first
    QList<KisStudioPanelColumn *> columns() const
    {
        QList<KisStudioPanelColumn *> all;
        if (panelColumn) all << panelColumn;
        for (const QPointer<KisStudioPanelColumn> &column : groupColumns) {
            if (column) all << column;
        }
        return all;
    }

    /// The pinned panels shown in a group (in one of its lanes, unless \p lane is -1), top to bottom, excluding \p without
    QList<QDockWidget *> column(const QString &without, int group = 0, int lane = -1) const
    {
        QList<QDockWidget *> docks;
        Q_FOREACH (const QString &id, pinnedOrder()) {
            QDockWidget *dock = mainWindow->dockWidget(id);
            if (id != without && groupOf(id) == group && (lane < 0 || laneOf(id) == lane) && dock && dock != flyout && !dock->isHidden()
                && !dock->isFloating()) {
                docks << dock;
            }
        }
        std::sort(docks.begin(), docks.end(), [this](QDockWidget *a, QDockWidget *b) { return placeOf(a).y() < placeOf(b).y(); });
        return docks;
    }

    /// \p dock's geometry in main window coordinates (panels in the column aren't its direct children)
    QRect placeOf(const QWidget *dock) const
    {
        return QRect(dock->mapTo(mainWindow, QPoint()), dock->size());
    }

    /// The width \p id has where it is pinned, or a new group's
    int widthOf(const QString &id) const
    {
        const KisStudioPanelColumn *own = !pinned.contains(id) ? nullptr : groupOf(id) == 0 ? panelColumn.data() : groupColumns.value(groupOf(id)).data();
        const int fallback = panelColumn ? panelColumn->columnWidth() : KisStudioPanelColumn::defaultColumnWidth;
        return own ? own->laneWidths().value(laneOf(id), fallback) : fallback;
    }

    PanelDrop panelDropAt(const QPoint &globalPos, const QString &moving) const
    {
        PanelDrop drop;
        QWidget *canvasArea = mainWindow->centralWidget();
        // the timeline has one place, along the bottom
        if (!canvasArea || (timeline && timeline->objectName() == moving)) return drop;
        const QPoint pos = mainWindow->mapFromGlobal(globalPos);
        const QRect canvas = canvasArea->geometry();
        // onto a panel with tabs of its own (the references): among them, as a tab
        Q_FOREACH (QDockWidget *dock, mainWindow->findChildren<QDockWidget *>()) {
            if (dock->objectName() == moving || !dock->isVisible()) continue;
            QObject *tabs = dock->findChild<QObject *>(QStringLiteral("studioTabs"));
            if (!tabs || !QRect(dock->mapToGlobal(QPoint()), dock->size()).contains(globalPos)) continue;
            QRect slot;
            QMetaObject::invokeMethod(tabs, "slot", Qt::DirectConnection, Q_RETURN_ARG(QRect, slot), Q_ARG(QString, moving), Q_ARG(QPoint, globalPos));
            if (slot.isEmpty()) continue;
            drop.column = true;
            drop.tabs = tabs;
            drop.indicator = QRect(mainWindow->mapFromGlobal(slot.topLeft()), slot.size());
            return drop;
        }
        // the group under the pointer, else the nearest one within a snap; the groups never overlap
        const int reach = snapReach(mainWindow);
        int target = -1;
        QRect area;
        int nearest = reach + 1;
        QList<int> order = {0, 1};
        for (auto it = groupColumns.constBegin(); it != groupColumns.constEnd(); ++it) {
            if (it.key() >= 2 && it.value()) order << it.key();
        }
        for (int group : order) {
            const KisStudioPanelColumn *own = group == 0 ? panelColumn.data() : groupColumns.value(group).data();
            if (!own || !own->isVisible()) continue;
            const bool empty = column(moving, group).isEmpty();
            // the panel buttons alone take what is dropped under them; another group left empty goes with its panel
            if (empty && group != 0) continue;
            QRect pill = own->targetGeometry();
            pill.moveTopLeft(own->parentWidget()->mapTo(mainWindow, pill.topLeft()));
            const QRect takes = empty ? pill.adjusted(0, 0, 0, stripDropZone) : pill;
            const int dx = qMax(0, qMax(takes.left() - pos.x(), pos.x() - takes.right()));
            const int dy = qMax(0, qMax(takes.top() - pos.y(), pos.y() - takes.bottom()));
            const int distance = qMax(dx, dy);
            if (distance >= nearest) continue;
            nearest = distance;
            target = group;
            area = pill.adjusted(1, 1, -1, -1);
        }
        if (target >= 0) {
            const int group = target;
            const QList<QDockWidget *> docks = column(moving, group);
            const KisStudioPanelColumn *own = group == 0 ? panelColumn.data() : groupColumns.value(group).data();
            drop.column = true;
            drop.group = group;
            if (docks.isEmpty()) {
                const int bottom = rail ? rail->mapTo(mainWindow, QPoint(0, rail->height())).y() : area.bottom();
                drop.indicator = QRect(area.left() + 4, bottom - 1, area.width() - 8, 3);
                return drop;
            }
            // the lanes it has, in window coordinates; near the group's left or right edge, a new lane there
            QVector<QRect> lanes;
            for (int i = 0; own && i < own->stacks().size(); i++) {
                lanes << QRect(own->parentWidget()->mapTo(mainWindow, own->laneRect(i).topLeft()), own->laneRect(i).size());
            }
            const int side = reach;
            if (pos.x() < area.left() + side || pos.x() > area.right() - side) {
                drop.newLane = true;
                drop.lane = pos.x() < area.left() + side ? 0 : lanes.size();
                drop.indicator = QRect(pos.x() < area.left() + side ? area.left() - 1 : area.right() - 1, area.top() + 6, 3, area.height() - 12);
                return drop;
            }
            for (int i = 0; i < lanes.size(); i++) {
                if (pos.x() >= lanes[i].left()) drop.lane = i;
            }
            const QList<QDockWidget *> inLane = column(moving, group, drop.lane);
            QRect laneArea = lanes.value(drop.lane, area);
            laneArea.setTop(area.top());
            laneArea.setBottom(area.bottom());
            int y = area.bottom() - 1;
            Q_FOREACH (QDockWidget *dock, inLane) {
                if (pos.y() < placeOf(dock).center().y()) {
                    drop.before = dock->objectName();
                    y = placeOf(dock).top() - 1;
                    break;
                }
            }
            if (drop.before.isEmpty() && !inLane.isEmpty()) {
                QRect below;
                Q_FOREACH (QDockWidget *dock, inLane) below |= placeOf(dock);
                y = below.bottom() - 1;
            }
            drop.indicator = QRect(laneArea.left() + 4, qMax(area.top(), y - 1), laneArea.width() - 8, 3);
            return drop;
        }
        // anywhere else on the canvas: a floating group of its own, there
        if (canvas.contains(pos)) {
            // its top middle under the pointer, as tall as it is now
            const QWidget *over = panelColumn ? panelColumn->parentWidget() : canvasArea;
            const QDockWidget *dock = mainWindow->dockWidget(moving);
            const int width = widthOf(moving);
            const int height = qBound(120, dock && dock->isVisible() ? dock->height() : 320, qMax(120, canvas.height() / 2));
            const QRect box(over->mapFrom(mainWindow, pos) - QPoint(width / 2, 12), QSize(width, height));
            const KisStudioPanelColumn *leaving = nullptr;
            const int from = pinned.contains(moving) ? groupOf(moving) : -1;
            if (from > 0 && column(moving, from).isEmpty()) leaving = groupColumns.value(from).data();
            drop.column = true;
            drop.fresh = true;
            // taken to the window's side it docks there
            const int x = over->mapFrom(mainWindow, pos).x();
            const int side = snapReach(over);
            drop.fills = panelColumn && (x < side || x >= over->width() - side);
            drop.place = !panelColumn ? box : drop.fills ? panelColumn->sidePlace(x < side, width, leaving) : panelColumn->freshPlace(box, leaving);
            drop.indicator = QRect(over->mapTo(mainWindow, drop.place.topLeft()), drop.place.size());
        }
        return drop;
    }

    void showPanelDrop(const QPoint &globalPos, const QString &moving)
    {
        const PanelDrop drop = panelDropAt(globalPos, moving);
        if (drop.column) markDrop(drop.indicator);
        else hidePanelDrop();
    }

    /// Marks \p rect (main window coordinates) as where what is dragged would land
    void markDrop(const QRect &rect)
    {
        if (!panelIndicator) panelIndicator = new DropMark(mainWindow);
        panelIndicator->showAt(rect);
    }

    void hidePanelDrop()
    {
        if (panelIndicator) panelIndicator->hide();
    }

    /// Whether \p global is on the strip of panel buttons, or near it
    bool overStrip(const QPoint &global) const
    {
        return rail && QRect(rail->mapToGlobal(QPoint(0, 0)), rail->size()).adjusted(0, -12, 0, 12).contains(global);
    }
};


#endif // KISSTUDIOLAYOUT_P_H
