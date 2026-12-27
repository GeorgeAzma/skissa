/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOPANELCOLUMN_P_H
#define KISSTUDIOPANELCOLUMN_P_H

#include "KisStudioLayoutChrome_p.h"

#include <QElapsedTimer>
#include <QScopedValueRollback>
#include <cmath>
#include <numeric>

// A group of pinned panels over the canvas, and a panel opened as a flyout; private to KisStudioLayout*.cpp


/**
 * The pinned panels in a glass pill over the canvas, below the strip of panel
 * buttons (or a grip), in lanes side by side, each a stack of panels. Dragging
 * the strip moves it: against an edge it is docked there and the canvas makes
 * room for it, anywhere else it floats; dropped against another group, it
 * joins it (see joining). Any edge or corner that isn't against the canvas's
 * can be dragged: that edge follows the pointer, the others stay. A click on the
 * line between two lanes takes them apart.
 */
class KisStudioPanelColumn : public QWidget
{
public:
    /// Distance from the canvas area's edges
    static constexpr int margin = 6;
    /// Width of the edges that can be dragged
    static constexpr int edge = 5;
    static constexpr int minimumColumnWidth = 220;
    static constexpr int defaultColumnWidth = 270;

    /// Called when the geometry changes; \p done is true once a width drag ends
    std::function<void(bool done)> resized;
    /// Called when dragged by the strip and dropped, or resized: the side of the canvas it is on and its place from that side
    std::function<void(bool left, const QPointF &spot)> moved;
    std::function<void()> tapped;
    /// Each lane's stack as it is made, to set up
    std::function<void(PanelStack *stack)> stackMade;
    /// Dragged by its strip and, if \p dropped, let go there: whether it would join another group there, which it then does
    std::function<bool(KisStudioPanelColumn *column, bool dropped)> joining;
    /// While dragged: its box in the hand (as if open), where it would go let go there, and the pointer, over the canvas area
    QRect heldBox() const { return m_held; }
    QRect landingBox() const { return m_placed; }
    /// While dragged: the pointer is at the window's side, so it docks there rather than joining a group nearby
    bool isDocking() const { return m_docking; }
    QPoint pointer() const { return m_pointer; }
    /// Whether the drag snaps: a slow approach places it exactly where it is let go
    bool snapping() const { return !m_pace.isSlow(); }
    /// The line before \p lane was clicked: the lanes from it on go apart
    std::function<void(int lane)> separated;
    /// Its group (see groupColumn())
    int group {0};

    KisStudioPanelColumn(QWidget *canvasArea, bool left, const QVector<int> &widths)
        : QWidget(canvasArea)
        , m_settled(++settledCount())
        , m_left(left)
        , m_widths(widths.isEmpty() ? QVector<int>{defaultColumnWidth} : widths)
    {
        setObjectName(QStringLiteral("studioPanels"));
        // the bottom edge of a group over the canvas is the line under each lane's last panel (see placeEdges())
        for (Qt::Edges edges : {Qt::Edges(Qt::LeftEdge), Qt::Edges(Qt::RightEdge), Qt::Edges(Qt::TopEdge), Qt::Edges(Qt::BottomEdge), Qt::TopEdge | Qt::LeftEdge,
                                Qt::TopEdge | Qt::RightEdge, Qt::BottomEdge | Qt::LeftEdge, Qt::BottomEdge | Qt::RightEdge}) {
            auto *handle = new SizeHandle(this, edges);
            handle->setObjectName(QStringLiteral("studioPanelsEdge"));
            handle->pressed = [this, edges]() { startSizing(edges); };
            handle->dragged = [this, edges](const QPoint &by, bool done) { moveEdges(edges, by, done); };
            handle->reset = [this, edges]() { resetSize(edges); };
            // its top edge lies over the grip
            if (edges == Qt::TopEdge) handle->tapped = [this]() { if (tapped) tapped(); };
            m_edges << handle;
        }
        canvasArea->installEventFilter(this);
        m_glide = new KisStudioGlide(this);
        m_glide->stepped = [this]() {
            if (!m_shownPanels && !m_glide->isRunning()) showStacks(false);
        };
        hide();
    }

    /// Its lanes' stacks, left to right
    QVector<PanelStack *> stacks() const { return m_stacks; }
    /// The width of its first lane (a new group's, until set)
    int columnWidth() const { return m_widths.value(0, defaultColumnWidth); }
    /// Each lane's width, left to right, with what is outside its stack
    QVector<int> laneWidths() const { return m_widths; }
    bool isLeft() const { return m_left; }
    /**
     * Against its side of the window: the canvas makes room for it, and its height is its own, shared by its panels.
     * One floating over the canvas is as tall as its panels.
     */
    bool isDocked() const { return isFilling() || m_spot.x() <= 0; }
    /// Docked, at a height given to it; until one is, it is as tall as its panels
    bool hasHeight() const { return isDocked() && (m_given || isFilling()); }
    /// Docked, from the bars along the top to those along the bottom
    bool isFilling() const { return m_refHeight == fillsSide; }
    /// Where it is going, or is when it isn't gliding
    QRect targetGeometry() const { return m_glide->targetRect(); }

    /// Where it was dragged to, from its side, as shares of the room it has (see shareOf())
    void setSpot(const QPointF &spot, int refHeight = 0, bool given = false)
    {
        m_spot = spot;
        m_refHeight = refHeight;
        m_given = given;
        m_restored.start();
        // read back, not chosen now: what is in its way while an undo puts everything back is no reason to keep another
        m_chosen.invalidate();
        place();
    }
    /// Its height when its place was taken (see place()), 0 if not known, or fillsSide, or the height given to it
    int refHeight() const { return m_refHeight; }
    bool isHeightGiven() const { return m_given; }
    /// The height its stacks share, 0 if it follows its panels
    int stackHeight() const
    {
        const QPair<int, int> span = spanY();
        if (!hasHeight()) return 0;
        return (isFilling() ? sideBox(m_left, 0).height() : qMin(m_refHeight, span.second - span.first)) - outsideStacks();
    }

    /// The height of \p other, and its side
    void takeDockingOf(const KisStudioPanelColumn *other)
    {
        setSide(other->m_left);
        m_spot = other->m_spot;
        m_refHeight = other->m_refHeight;
        m_given = other->m_given;
    }

    /**
     * Something is about to join it: of the height given to it, what its open panels have no use for is let go, or
     * the group would spring to a height nobody sees it has. Folded ones may want theirs back.
     */
    void letSpareGo()
    {
        if (!hasHeight() || !panelsShown() || !isVisible()) return;
        int most = 0;
        for (const PanelStack *stack : qAsConst(m_stacks)) {
            if (stack->hasFolded()) return;
            most = qMax(most, stack->mostHeight());
        }
        const int height = outsideStacks() + most;
        if (height <= m_placed.height() && (isFilling() || height < m_refHeight)) giveHeight(m_placed.height());
    }

    /**
     * Its panels were added or taken away: placed so that those \p edges of \p box stay where they are, at the size it
     * now has, \p docked at its side or over the canvas. What it grows over makes way for it, unless it is it that
     * \p makesWay
     */
    void placeKeeping(const QRect &box, Qt::Edges edges, bool docked, bool makesWay = false)
    {
        const QWidget *area = parentWidget();
        const QPair<int, int> span = spanY();
        m_settled = makesWay ? ++settledCount() : --firstCount();
        m_chosen.start();
        if (docked && isFilling()) {
            place();
            if (moved) moved(m_left, m_spot);
            return;
        }
        if (!docked) {
            letHeightGo();
            m_spot.setX(0.5);
        } else {
            m_spot.setX(0);
        }
        const QSize size = placedSize(sizeNow());
        const int x = edges & Qt::RightEdge ? box.right() + 1 - size.width() : box.left();
        const int y = edges & Qt::BottomEdge ? box.bottom() + 1 - size.height() : box.top();
        QRect at(QPoint(qMax(margin, qMin(x, area->width() - margin - size.width())), qMax(span.first, qMin(y, span.second - size.height()))), size);
        if (!docked) setSide(at.center().x() < area->width() / 2);
        if (hasHeight()) {
            // folded, or with less room than that, its place is still that of the height given to it
            const int height = qMin(m_refHeight, span.second - span.first);
            if (edges & Qt::BottomEdge) at.setTop(at.bottom() + 1 - height);
            else at.setHeight(height);
        } else {
            m_refHeight = size.height();
        }
        m_spot = spotOf(at, m_left, false);
        if (docked) m_spot.setX(0);
        place();
        if (moved) moved(m_left, m_spot);
    }

    /**
     * The edges that stay as something comes or goes at \p at: the canvas's edges it is against, else those away from
     * there, so what was in it already stays where it is.
     */
    Qt::Edges staying(Qt::Edges at) const
    {
        const bool right = isDocked() ? !m_left : bool(at & Qt::LeftEdge) || (!(at & Qt::RightEdge) && !m_left);
        const bool bottom = m_spot.y() >= 1 || (m_spot.y() > 0 && (at & Qt::TopEdge));
        return (right ? Qt::RightEdge : Qt::LeftEdge) | (bottom ? Qt::BottomEdge : Qt::TopEdge);
    }

    /// Where a new group dropped at \p box would go: caught by the edges and the middle, clear of the other groups but \p leaving
    QRect freshPlace(const QRect &box, const KisStudioPanelColumn *leaving) const
    {
        const QWidget *area = parentWidget();
        const QPair<int, int> span = spanY();
        const bool left = box.center().x() < area->width() / 2;
        const QPointF spot = spotOf(box, left, true);
        const QSize grown = roomGrowth(area);
        const int across = offsetOf(spot.x(), area->width() - 2 * margin - box.width(), grown.width());
        const int down = offsetOf(spot.y(), span.second - span.first - box.height(), grown.height());
        const QRect wanted(QPoint(left ? margin + across : area->width() - margin - box.width() - across, span.first + down), box.size());
        const quint64 all = std::numeric_limits<quint64>::max();
        return spot.x() <= 0 ? besideOthers(wanted, span, qMin(120, box.height()), all, leaving) : clearOfOthers(wanted, span, all, leaving);
    }

    void setStrip(QWidget *strip)
    {
        if (m_strip == strip) return;
        m_strip = strip;
        const bool hidden = strip->isHidden() && strip->testAttribute(Qt::WA_WState_ExplicitShowHide);
        if (strip->parentWidget() != this) strip->setParent(this);
        strip->setVisible(!hidden);
        layStrip();
    }

    void setLeft(bool left)
    {
        setSide(left);
        place();
    }

    /// Shows the panels below the strip, or only the strip
    void setPanelsShown(bool shown)
    {
        m_shownPanels = shown;
        if (!shown && !m_sizing) letGo();
        // the glass closes over them as they go
        if (shown || !eases()) showStacks(shown);
        place();
        placeEdges();
    }
    bool panelsShown() const { return m_shownPanels; }

    QList<QDockWidget *> panels() const
    {
        QList<QDockWidget *> docks;
        for (PanelStack *stack : m_stacks) docks += stack->panels();
        return docks;
    }

    /// Takes \p lanes of panels, left to right, each top to bottom keeping its visibility, \p widths wide
    void setLanes(const QList<QList<QDockWidget *>> &lanes, const QVector<int> &widths)
    {
        if (!m_sizing) letGo();
        // always a lane, perhaps empty: the column with the panel buttons has one without panels
        const int count = qMax(1, int(lanes.size()));
        // a lane stays the stack it is wherever it goes among them, so it is seen going there
        QVector<PanelStack *> free = m_stacks;
        m_stacks.fill(nullptr, count);
        for (int i = 0; i < count; i++) {
            for (int j = 0; j < free.size() && !m_stacks[i]; j++) {
                const QList<QDockWidget *> had = free[j]->panels();
                for (QDockWidget *dock : lanes.value(i)) {
                    if (!had.contains(dock)) continue;
                    m_stacks[i] = free.takeAt(j);
                    break;
                }
            }
        }
        for (PanelStack *&lane : m_stacks) {
            if (lane) continue;
            if (!free.isEmpty()) {
                lane = free.takeFirst();
                continue;
            }
            auto *stack = new PanelStack(this);
            stack->wantsHeight = [this]() { place(); };
            stack->room = [this]() { return growth(); };
            stack->holding = [this](bool held) {
                if (held) hold(m_spot.y() >= 1 ? Qt::TopEdge : Qt::BottomEdge);
                else if (!m_sizing) letGo();
            };
            stack->tallest = [this]() { return hasHeight() ? 0 : tallestStack(); };
            if (stackMade) stackMade(stack);
            stack->eases = [this]() { return eases(); };
            KisStudioGlide::of(stack)->stepped = [this]() { placeDividers(); };
            stack->setVisible(m_shownPanels);
            lane = stack;
        }
        for (int i = 0; i < count; i++) m_stacks[i]->setPanels(lanes.value(i));
        for (PanelStack *stack : qAsConst(free)) {
            // a panel it still holds is on its way to another group's lane (taken later in the same arranging):
            // it stays as shown as it was, rather than going with the stack
            for (QDockWidget *dock : stack->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
                const bool shown = !dock->isHidden();
                const QPoint at = dock->mapTo(parentWidget(), QPoint());
                dock->setParent(parentWidget());
                dock->move(at);
                dock->setVisible(shown);
            }
            stack->deleteLater();
        }
        m_widths = widths;
        while (m_widths.size() < count) m_widths << columnWidth();
        m_widths.resize(count);
        rebuildLanes();
        place();
    }

    /// The canvas area's part a lane covers
    QRect laneRect(int lane) const
    {
        if (lane < 0 || lane >= m_stacks.size() || isShut(lane)) return QRect();
        // the first and the last reach the column's edges
        const QRect stack = KisStudioGlide::of(m_stacks[lane])->targetRect();
        const QSize size = targetGeometry().size();
        const int left = lane == firstOpen() ? 0 : stack.x();
        const int right = lane == lastOpen() ? size.width() : stack.right() + 1;
        return QRect(mapToParent(QPoint(left, 0)), QSize(right - left, size.height()));
    }

    /// Places it over the canvas area, as tall as its tallest lane wants within it (just the strip without them)
    void place()
    {
        QWidget *area = parentWidget();
        const QPair<int, int> span = spanY();
        applyWidths();
        const bool learntHeight = followPanels();
        // with only the strip showing, placed as if open, so the strip stays where it was; while the group is
        // dragged its panels don't change, so they are measured once rather than at every move
        if (!m_moving || m_movingSize.isEmpty()) m_movingSize = sizeNow();
        const QSize size = m_movingSize;
        const QSize placed = placedSize(size);
        if (m_heldEdges) {
            // an edge in the hand: the others stay where they were, whatever its place says
            m_held = m_placed = heldPlace(placed);
            const bool changed = m_placed != targetGeometry();
            goTo(m_placed);
            if (changed && resized) resized(false);
            return;
        }
        const QSize grown = roomGrowth(area);
        const int across = offsetOf(m_spot.x(), area->width() - 2 * margin - placed.width(), grown.width());
        // the height its place was taken at: as it grows or folds it keeps its top, or against the bottom its bottom
        // a place saved without it gets the height it settled at, kept with it from then on
        const bool learntPlace = m_refHeight == 0 && isVisible() && m_shown.isValid() && m_shown.elapsed() >= 500;
        if (learntPlace) m_refHeight = placed.height();
        const bool learnt = learntPlace || learntHeight;
        const int refHeight = m_refHeight > 0 ? m_refHeight : placed.height();
        int y = span.first + offsetOf(m_spot.y(), span.second - span.first - refHeight, grown.height());
        if (m_spot.y() >= 1) y = span.second - placed.height();
        if (isFilling()) y = sideBox(m_left, placed.width()).top();
        y = qMax(span.first, qMin(y, span.second - placed.height()));
        const QRect wanted(QPoint(m_left ? margin + across : area->width() - margin - placed.width() - across, y), placed);
        // while dragged it stays in the hand, over the others; once dropped it makes way for them all
        m_held = wanted;
        const quint64 before = m_moving ? std::numeric_limits<quint64>::max() : m_settled;
        m_placed = isDocked() && !isFilling() ? besideOthers(wanted, span, qMin(leastHeight(), placed.height()), before, this)
                                              : clearOfOthers(wanted, span, before, this);
        if (panelsShown() && !m_moving) m_openSize = m_placed.size();
        for (PanelStack *stack : qAsConst(m_stacks)) {
            // in the hand its panels stay as they are, whether it would dock there or not
            if (!m_moving) stack->setFilling(isDocked());
            stack->setFromBottom(m_spot.y() >= 1);
        }
        const QRect at = m_moving ? wanted : m_placed;
        // the group placed last made way by choice: where it went is its place, so the next start agrees; made
        // to make way later (the window smaller), it goes back once there is room
        bool madeWay = false;
        if (!m_moving && !isFilling() && at != wanted && m_settled == settledCount() && isVisible() && m_shown.isValid() && m_shown.elapsed() >= 500
            && m_chosen.isValid() && m_chosen.elapsed() < 1500) {
            const bool docked = isDocked();
            // docked beside another, it goes to the window's side once that one leaves
            if (!docked || at.x() == wanted.x()) {
                m_spot = spotOf(at, m_left, false);
                if (docked) m_spot.setX(0);
                m_refHeight = at.height();
                madeWay = true;
            }
        }
        // a column on the right keeps its right edge when only its strip shows
        const QRect geometry(m_left ? at.x() : at.right() + 1 - size.width(), at.y(), size.width(), panelsShown() ? at.height() : size.height());
        const bool changed = geometry != targetGeometry();
        goTo(geometry);
        KisStudioLayout::keepAbove(this);
        placeEdges();
        if (changed && resized) resized(false);
        // told once it is on its way there: what it sets off (the insets) places the groups again, this one too
        if ((madeWay || learnt) && moved) moved(m_left, m_spot);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == parentWidget() && event->type() == QEvent::Resize && isVisible()) {
            // what is in its way now was not there when its place was chosen
            m_chosen.invalidate();
            place();
        }
        return QWidget::eventFilter(watched, event);
    }

    void showEvent(QShowEvent *event) override
    {
        QWidget::showEvent(event);
        m_shown.start();
        place();
        placeEdges();
        // settled in: the height its place is kept with (see place())
        if (m_refHeight == 0) QTimer::singleShot(600, this, [this]() { place(); });
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        layStrip();
        placeEdges();
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::LayoutRequest) layStrip();
        return QWidget::event(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        paintGlass(painter, this, 12, m_sizing || m_moving ? 0.3 : 0.12);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        // pressed on the strip: the pill follows the pointer
        if (event->button() != Qt::LeftButton || !m_strip || event->pos().y() > m_strip->geometry().bottom()) {
            QWidget::mousePressEvent(event);
            return;
        }
        m_pressed = true;
        m_moving = false;
        m_grab = event->pos();
        m_pressPos = globalMousePos(event);
        m_pace.start();
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_pressed) {
            QWidget::mouseMoveEvent(event);
            return;
        }
        if (!(event->buttons() & Qt::LeftButton)) {
            // its release went elsewhere (the group was hidden or the window lost the pointer): dropped where it is
            if (!m_moving) {
                m_pressed = false;
                return;
            }
            QMouseEvent release(QEvent::MouseButtonRelease, event->localPos(), event->windowPos(), event->screenPos(), Qt::LeftButton,
                                Qt::NoButton, event->modifiers());
            mouseReleaseEvent(&release);
            return;
        }
        const QPoint global = globalMousePos(event);
        if (!m_moving) {
            if ((global - m_pressPos).manhattanLength() < KisModernStyle::dragDistance(event)) return;
            m_moving = true;
            m_undocking = isDocked() && (isFilling() || m_refHeight >= wholeSide);
            m_movingSize = panelsShown() && !m_undocking ? targetGeometry().size() : QSize();
            // what is carried goes over the other overlays
            raise();
            setCursor(Qt::ClosedHandCursor);
            update();
        }
        m_pace.follow(global);
        // caught by the edges and the middle as it goes, so it shows where it will stay
        const QWidget *area = parentWidget();
        m_pointer = area->mapFromGlobal(global);
        if (m_undocking) {
            // as tall as the window, it comes off once pulled, at the height of its panels
            if ((global - m_pressPos).manhattanLength() < snapReach(area)) return;
            m_undocking = false;
            m_refHeight = 0;
            m_given = false;
            m_movingSize = sizeNow();
        }
        const int reach = snapReach(area);
        m_docking = panelsShown() && (m_pointer.x() < reach || m_pointer.x() >= area->width() - reach);
        const QPoint at = m_pointer - m_grab;
        const QSize now = m_movingSize.isEmpty() ? size() : m_movingSize;
        const QSize placed = placedSize(now);
        const QRect rect(QPoint(m_left ? at.x() : at.x() + now.width() - placed.width(), at.y()), placed);
        setSide(rect.center().x() < area->width() / 2);
        m_spot = spotOf(rect, m_left, !m_pace.isSlow());
        m_refHeight = rect.height();
        place();
        if (joining) joining(this, false);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || !m_pressed) {
            QWidget::mouseReleaseEvent(event);
            return;
        }
        m_pressed = false;
        if (!m_moving) {
            if (tapped) tapped();
            return;
        }
        m_moving = false;
        unsetCursor();
        update();
        if (m_undocking) {
            m_undocking = false;
            return;
        }
        // the group moved last makes way for the others
        m_settled = ++settledCount();
        m_chosen.start();
        const QPointer<QWidget> self(this);
        const bool joined = joining && joining(this, true);
        if (!self) return;
        m_docking = false;
        if (joined) return;
        // docked, the height it came with is its own; off the side, it is its panels' again
        if (isDocked() && panelsShown()) m_given = true;
        else letHeightGo();
        place();
        if (moved) moved(m_left, m_spot);
    }

private:
    /// The least a lane can be: narrower than its panels can be, they would run past its edge, cut off
    int leastWidth(int lane) const
    {
        int least = minimumColumnWidth;
        if (lane < m_stacks.size()) {
            for (QDockWidget *dock : m_stacks[lane]->panels()) {
                if (!dock->isHidden()) least = qMax(least, dock->minimumSizeHint().width() + 2 * edge);
            }
        }
        return least;
    }

    int mostWidth(int lane) const { return qMax(leastWidth(lane), parentWidget()->width() / 2); }

    bool hasShown(int lane) const
    {
        const QList<QDockWidget *> panels = m_stacks[lane]->panels();
        return std::any_of(panels.cbegin(), panels.cend(), [](const QDockWidget *dock) { return !dock->isHidden(); });
    }
    /// All its panels closed while another lane has some open: it takes no room, and keeps its width for when one opens
    bool isShut(int lane) const
    {
        if (lane >= m_stacks.size() || hasShown(lane)) return false;
        for (int i = 0; i < m_stacks.size(); i++) {
            if (hasShown(i)) return true;
        }
        return false;
    }
    int firstOpen() const
    {
        int lane = 0;
        while (lane + 1 < m_stacks.size() && isShut(lane)) lane++;
        return lane;
    }
    int lastOpen() const
    {
        int lane = m_stacks.size() - 1;
        while (lane > 0 && isShut(lane)) lane--;
        return lane;
    }
    /// The lines between the lanes that are open
    int lineCount() const
    {
        int open = 0;
        for (int i = 0; i < m_widths.size(); i++) open += !isShut(i);
        return qMax(0, open - 1);
    }

    /// The lanes' widths as shown: those set, less what the canvas area has no room for
    QVector<int> lanesNow() const
    {
        QVector<int> widths;
        int total = lineCount() * LaneDivider::thickness;
        int spare = 0;
        for (int i = 0; i < m_widths.size(); i++) {
            if (isShut(i)) {
                widths << 0;
                continue;
            }
            const int least = leastWidth(i);
            widths << qBound(least, m_widths[i], qMax(least, parentWidget()->width() / 2));
            total += widths.last();
            spare += widths.last() - least;
        }
        const int excess = qMin(spare, total - (parentWidget()->width() - 2 * margin));
        for (int i = 0, left = excess; i < widths.size() && left > 0; i++) {
            if (isShut(i)) continue;
            const int own = widths[i] - leastWidth(i);
            const int part = qMin(left, spare > 0 ? (excess * own + spare - 1) / spare : 0);
            widths[i] -= part;
            left -= part;
        }
        return widths;
    }

    /// All its lanes' widths and the lines between them
    int totalWidth() const
    {
        const QVector<int> widths = lanesNow();
        return std::accumulate(widths.cbegin(), widths.cend(), lineCount() * LaneDivider::thickness);
    }

    /// Each stack as wide as its lane, less what is outside the stacks at the column's edges
    void applyWidths()
    {
        const QVector<int> widths = lanesNow();
        for (int i = 0; i < m_stacks.size(); i++) {
            int width = widths.value(i);
            if (i == firstOpen()) width -= edge;
            if (i == lastOpen()) width -= edge;
            m_stacks[i]->setLaidWidth(qMax(0, width));
        }
    }

    /// Whether \p at can be dragged: not the one against the window's side
    bool isFree(Qt::Edge at) const { return !isDocked() || (at == Qt::LeftEdge) != m_left; }

    /// Takes \p edges in the hand: until letGo() the others stay where they are
    void hold(Qt::Edges edges)
    {
        if (m_heldEdges) return;
        // what is taken in the hand is where it was going, and from then on where the hand puts it
        if (!m_resetting) {
            m_glide->finish();
            for (PanelStack *stack : qAsConst(m_stacks)) {
                KisStudioGlide::of(stack)->finish();
                stack->finishGlides();
            }
        }
        if (isDocked() && !hasHeight()) giveHeight(m_placed.height());
        m_heldEdges = edges;
        m_heldFrom = m_placed;
        m_heldRef = m_refHeight;
    }

    /// Its place while an edge is held, \p size large
    QRect heldPlace(const QSize &size) const
    {
        QRect box(m_heldFrom.topLeft(), size);
        if (m_heldEdges & Qt::LeftEdge) box.moveRight(m_heldFrom.right());
        if (m_heldEdges & Qt::TopEdge) box.moveBottom(m_heldFrom.bottom());
        return box;
    }

    /// The edge let go: where it is now is its place
    void letGo()
    {
        if (!m_heldEdges) return;
        for (PanelStack *stack : qAsConst(m_stacks)) stack->keptHeights();
        m_heldEdges = Qt::Edges();
        const bool changed = m_placed != m_heldFrom;
        if (isDocked()) {
            // its height as it was given, also where there was no room for all of it
            if (m_placed.top() == m_heldFrom.top() && m_placed.bottom() == m_heldFrom.bottom()) m_refHeight = m_heldRef;
            else takeHeight();
        } else if (changed) {
            m_spot = spotOf(m_placed, m_left, false);
            m_refHeight = m_placed.height();
        }
        place();
        if (changed && moved) moved(m_left, m_spot);
    }

    /// An edge or a corner pressed
    void startSizing(Qt::Edges edges)
    {
        m_sizing = true;
        hold(edges);
        startLanes();
        if (movesAll(edges)) {
            for (PanelStack *stack : qAsConst(m_stacks)) stack->startDrag();
        } else if (edges & Qt::BottomEdge) {
            if (PanelStack *stack = stackAt(edges)) stack->startDrag();
        }
        update();
    }

    /// The edge or corner moved \p by since it was pressed
    void moveEdges(Qt::Edges edges, const QPoint &by, bool done)
    {
        if (!m_sizing) return;
        if (edges & Qt::LeftEdge) moveLine(-1, by.x());
        if (edges & Qt::RightEdge) moveLine(m_widths.size() - 1, by.x());
        if (movesAll(edges)) {
            // every lane's edge is the group's: they move together, as far as each can
            const bool top = edges & Qt::TopEdge;
            int out = qMin(top ? -by.y() : by.y(), growth());
            if (isDocked()) {
                out = qMax(out, qMin(0, leastHeight() - m_heldFrom.height()));
                m_refHeight = m_heldFrom.height() + out;
                place();
            } else {
                for (PanelStack *stack : qAsConst(m_stacks)) {
                    if (stack->canStretch()) out = qMax(out, -stack->spare());
                }
            }
            for (PanelStack *stack : qAsConst(m_stacks)) stack->dragEdge(top, top ? -out : out, done);
        } else if (edges & Qt::BottomEdge) {
            if (PanelStack *stack = stackAt(edges)) stack->dragEdge(false, by.y(), done);
        }
        if (!done) return;
        m_sizing = false;
        letGo();
        if (resized) resized(true);
        update();
    }

    /// A right click on an edge: back to the width it comes with, or the height of what is in it
    void resetSize(Qt::Edges edges)
    {
        const QScopedValueRollback<bool> glides(m_resetting, true);
        hold(edges);
        if (edges & (Qt::LeftEdge | Qt::RightEdge)) {
            startLanes();
            const int lane = edges & Qt::LeftEdge ? firstOpen() : lastOpen();
            const int by = defaultColumnWidth - m_laneStart[lane].size;
            moveLine(edges & Qt::LeftEdge ? -1 : lane, edges & Qt::LeftEdge ? -by : by);
        }
        if (movesAll(edges)) {
            for (PanelStack *stack : qAsConst(m_stacks)) stack->fitEdge(edges & Qt::TopEdge);
        } else if (edges & Qt::BottomEdge) {
            if (PanelStack *stack = stackAt(edges)) stack->fitEdge(false);
        }
        if (isDocked() && (edges & (Qt::TopEdge | Qt::BottomEdge))) {
            m_refHeight = qMin(naturalHeight(), m_heldFrom.height() + growth());
            place();
        }
        letGo();
        if (resized) resized(true);
    }

    /// Whether \p edges move every lane's edge, rather than the one of the lane at that corner: over the canvas each
    /// lane is as tall as its panels
    bool movesAll(Qt::Edges edges) const
    {
        return (edges & Qt::TopEdge) || edges == Qt::BottomEdge || (isDocked() && (edges & Qt::BottomEdge));
    }

    /// Its height is \p height from now on, its top staying, or against the window's bottom its bottom
    void giveHeight(int height)
    {
        const QPair<int, int> span = spanY();
        if (m_spot.y() < 1 && m_placed == m_held && !m_placed.isNull()) {
            QRect at = m_placed;
            at.setHeight(height);
            at.moveTop(qMax(span.first, qMin(at.top(), span.second - height)));
            m_spot.setY(spotOf(at, m_left, false).y());
        }
        m_refHeight = height;
        m_given = true;
    }

    /// Docked, its height is what it is now, or its whole side if both its ends are at the window's
    void takeHeight()
    {
        const QRect side = sideBox(m_left, m_placed.width());
        m_spot = QPointF(0, spotOf(m_placed, m_left, false).y());
        m_refHeight = m_placed.height();
        m_given = true;
        if (m_placed.top() > side.top() || m_placed.bottom() < side.bottom()) return;
        m_spot.setY(0);
        m_refHeight = m_placed.height() == side.height() ? fillsSide : wholeSide;
    }

    /// Over the canvas its height is its panels': they keep what they had of the one it was given
    void letHeightGo()
    {
        const bool whole = isFilling() || m_refHeight >= wholeSide;
        if ((m_given || isFilling()) && !whole) {
            for (PanelStack *stack : qAsConst(m_stacks)) stack->takeHeights();
        }
        if (whole) m_refHeight = 0;
        m_given = false;
    }

    /**
     * Docked, a panel folded or closed gives its room to the others, and one opened makes the group taller only where
     * they all want more than it has. Returns whether its height changed.
     */
    bool followPanels()
    {
        if (!panelsShown() || m_moving || m_heldEdges) return false;
        QSet<const QDockWidget *> open;
        for (PanelStack *stack : qAsConst(m_stacks)) open += stack->openPanels();
        const QSet<const QDockWidget *> before = m_open;
        m_open = open;
        if (!isDocked() || !isVisible() || !m_shown.isValid() || m_shown.elapsed() < 500 || !m_restored.isValid() || m_restored.elapsed() < 500) return false;
        bool changed = false;
        if (!hasHeight() && open.intersects(before) && !open.contains(before)) {
            giveHeight(m_placed.height());
            changed = true;
        }
        // for as long as what opened takes to find its height
        if (!before.contains(open)) m_opened.start();
        if (hasHeight() && !isFilling() && m_opened.isValid() && m_opened.elapsed() < 500) {
            const int height = qMin(naturalHeight(), mostHeight());
            if (height > m_refHeight) {
                giveHeight(height);
                changed = true;
            }
        }
        return changed;
    }

    PanelStack *stackAt(Qt::Edges edges) const { return m_stacks.value(edges & Qt::LeftEdge ? firstOpen() : lastOpen()); }

    static QVector<int> widthsOf(const QVector<LineShare> &lanes)
    {
        QVector<int> widths;
        for (const LineShare &lane : lanes) widths << lane.size;
        return widths;
    }

    void startLanes()
    {
        m_laneStart.clear();
        m_widthsStart = m_widths;
        const QVector<int> widths = lanesNow();
        for (int i = 0; i < widths.size(); i++) {
            m_laneStart << (isShut(i) ? LineShare() : LineShare{widths[i], leastWidth(i), qMax(widths[i], mostWidth(i))});
        }
    }

    /// The line after \p lane (-1: the left edge) moved \p dx since startLanes()
    void moveLine(int lane, int dx)
    {
        if (m_laneStart.size() != m_widths.size()) return;
        const QVector<int> widths = movedLine(m_laneStart, lane, dx, clearance(m_heldEdges & Qt::LeftEdge ? Qt::LeftEdge : Qt::RightEdge),
                                              m_heldEdges & Qt::LeftEdge);
        for (PanelStack *stack : qAsConst(m_stacks)) stack->keepHeights(dx != 0);
        // back where it began, those the window had no room for keep the width set for them
        m_widths = m_widthsStart;
        if (widths != widthsOf(m_laneStart)) {
            for (int i = 0; i < widths.size(); i++) {
                if (!isShut(i)) m_widths[i] = widths[i];
            }
        }
        place();
    }

    /// The stacks side by side with a line between each two
    void rebuildLanes()
    {
        for (LaneDivider *divider : qAsConst(m_dividers)) {
            divider->hide();
            divider->deleteLater();
        }
        m_dividers.clear();
        for (int i = 0; i < m_stacks.size(); i++) {
            if (i > 0) {
                auto *divider = new LaneDivider(this);
                divider->pressed = [this]() {
                    hold(m_left ? Qt::RightEdge : Qt::LeftEdge);
                    startLanes();
                };
                divider->dragged = [this, i](int dx) { moveLine(i - 1, dx); };
                divider->released = [this]() {
                    letGo();
                    if (resized) resized(true);
                };
                divider->reset = [this, i]() {
                    const QScopedValueRollback<bool> glides(m_resetting, true);
                    hold(m_left ? Qt::RightEdge : Qt::LeftEdge);
                    startLanes();
                    int before = i - 1;
                    while (before > 0 && isShut(before)) before--;
                    moveLine(i - 1, (m_laneStart[i].size - m_laneStart[before].size) / 2);
                    letGo();
                    if (resized) resized(true);
                };
                // after the click is done with: taking the lanes apart remakes the lines
                divider->clicked = [this, i]() {
                    QTimer::singleShot(0, this, [this, i]() {
                        letGo();
                        if (separated) separated(i);
                    });
                };
                m_dividers << divider;
            }
        }
        placeDividers();
        for (SizeHandle *handle : qAsConst(m_edges)) handle->raise();
        placeEdges();
    }

    void showStacks(bool shown)
    {
        for (PanelStack *stack : qAsConst(m_stacks)) stack->setVisible(shown);
        placeDividers();
    }

    /// Whether what moves now glides: not with an edge in the hand, a panel folding, the window changing size, nor
    /// just shown (and settling in)
    bool eases() const
    {
        if (!isVisible() || (m_heldEdges && !m_resetting) || !m_shown.isValid() || m_shown.elapsed() < 500 || parentWidget()->size() != m_areaSize) return false;
        return std::none_of(m_stacks.cbegin(), m_stacks.cend(), [](const PanelStack *stack) { return stack->isFolding(); });
    }

    /// Goes to \p target, and its lanes to their places in it: they keep in step, so what is in it stays still as it
    /// grows at another edge
    void goTo(const QRect &target)
    {
        // dragged, the pointer takes it there; only a jump away from it glides
        m_glide->moveTo(target, m_moving ? std::optional<QPoint>(target.topLeft()) : std::nullopt, !eases());
        layLanes();
        m_areaSize = parentWidget()->size();
    }

    int stripHeight() const
    {
        // a grip of fixed height has no size hint
        return m_strip && !m_strip->isHidden() ? qMax(m_strip->sizeHint().height(), m_strip->minimumHeight()) : 0;
    }

    void layStrip()
    {
        const QRect at(edge, 1, width() - 2 * edge, stripHeight());
        if (m_strip && m_strip->geometry() != at) m_strip->setGeometry(at);
    }

    void layLanes()
    {
        layStrip();
        // folded away they stay as they are, the glass closing over them
        if (!m_shownPanels) return;
        const QRect target = targetGeometry();
        const QPoint away = target.topLeft() - pos();
        const int top = 1 + stripHeight();
        int x = edge;
        QVector<PanelStack *> laid;
        for (int i = 0; i < m_stacks.size(); i++) {
            PanelStack *stack = m_stacks[i];
            const bool shut = isShut(i);
            const QRect at(x, top, stack->laidWidth(), qMax(0, target.height() - top - 1));
            // a new one, or one opened again, is where it will be from the start, and the glass opens over it
            if (!shut && !m_laid.contains(stack)) stack->setGeometry(at.translated(away));
            KisStudioGlide::of(stack)->goTo(at, shut || !eases());
            if (shut) continue;
            laid << stack;
            x += at.width() + LaneDivider::thickness;
        }
        m_laid = laid;
        for (PanelStack *stack : qAsConst(m_stacks)) stack->layFor(qMax(0, target.height() - top - 1));
        placeDividers();
    }

    void placeDividers()
    {
        for (int i = 0; i < m_dividers.size() && i + 1 < m_stacks.size(); i++) {
            const QRect next = m_stacks[i + 1]->geometry();
            m_dividers[i]->setGeometry(next.x() - LaneDivider::thickness, next.y(), LaneDivider::thickness, next.height());
            m_dividers[i]->setVisible(!m_stacks[i + 1]->isHidden() && !isShut(i + 1) && i + 1 > firstOpen());
        }
    }

    /// Its size now: as tall as its tallest lane wants within the room, or just the strip without them
    QSize sizeNow()
    {
        // no taller than the room between the bars along the top and bottom, so that it fits beside or under them
        const QWidget *area = parentWidget();
        const QPair<int, int> span(area->property(topInsetProperty).toInt() + margin,
                                   area->height() - area->property(bottomInsetProperty).toInt() - margin);
        // tucked, just the strip, as wide as when open
        if (!panelsShown()) return QSize(m_openSize.isEmpty() ? totalWidth() : m_openSize.width(), outsideStacks());
        int height = qBound(0, naturalHeight(), qMax(0, span.second - span.first));
        if (hasHeight()) {
            const QPair<int, int> whole = spanY();
            const int room = isFilling() ? sideBox(m_left, 0).height() : qMax(0, whole.second - whole.first);
            int most = 0;
            for (const PanelStack *stack : qAsConst(m_stacks)) most = qMax(most, stack->mostHeight());
            // never less than its panels need, nor more than they can take: all folded, it is only their titles
            height = isFilling() ? room : qMin(room, qMax(m_refHeight, leastHeight()));
            height = qMin(height, outsideStacks() + most);
        }
        m_openSize = QSize(totalWidth(), height);
        return m_openSize;
    }

    /// The height of what is around its lanes: its strip and its margins
    int outsideStacks() const
    {
        return 2 + stripHeight();
    }

    /// As tall as its tallest lane's panels want it, and the least they all fit in
    int naturalHeight() const
    {
        int tallest = 0;
        for (PanelStack *stack : m_stacks) tallest = qMax(tallest, stack->wantedHeight());
        return outsideStacks() + tallest;
    }
    int leastHeight() const
    {
        int least = 0;
        for (PanelStack *stack : m_stacks) least = qMax(least, stack->leastHeight());
        return outsideStacks() + least;
    }

    QSize placedSize(const QSize &size) const { return panelsShown() || m_openSize.isEmpty() ? size : m_openSize; }

    /// The tallest it can be: between the bars along the top and bottom, so that it fits beside or under them
    int mostHeight() const { return qMax(0, sideBox(m_left, 0).height()); }

    /// How far \p at can go out with the others staying: to the canvas's edge, or what is in between, a gap from it
    int clearance(Qt::Edge at) const
    {
        const QWidget *area = parentWidget();
        const QPair<int, int> span = spanY();
        const QRect from = m_heldEdges ? m_heldFrom : m_placed;
        const bool sideways = at == Qt::LeftEdge || at == Qt::RightEdge;
        // from where the edge was, along what the group covers now
        const QRect now(sideways ? from.left() : m_placed.left(), sideways ? m_placed.top() : from.top(),
                        sideways ? from.width() : m_placed.width(), sideways ? m_placed.height() : from.height());
        auto distanceTo = [&](const QRect &them) {
            switch (at) {
            case Qt::LeftEdge: return now.left() - them.right() - 1;
            case Qt::RightEdge: return them.left() - now.right() - 1;
            case Qt::TopEdge: return now.top() - them.bottom() - 1;
            default: return them.top() - now.bottom() - 1;
            }
        };
        int free = at == Qt::LeftEdge ? now.left() - margin
            : at == Qt::RightEdge     ? area->width() - margin - now.right() - 1
            : at == Qt::TopEdge       ? now.top() - span.first
                                      : span.second - now.bottom() - 1;
        if (!sideways && !isDocked()) free = qMin(free, mostHeight() - from.height());
        QVector<QRect> others = barRects();
        for (KisStudioPanelColumn *other : columnsBeside()) {
            if (other != this && !other->isHidden()) others << other->targetGeometry();
        }
        for (const QRect &them : qAsConst(others)) {
            const bool facing = sideways ? them.top() <= now.bottom() && them.bottom() >= now.top()
                                         : them.left() <= now.right() && them.right() >= now.left();
            // over it already, or behind the edge: not held back by it
            const int distance = distanceTo(them);
            if (facing && distance >= 0) free = qMin(free, distance - margin);
        }
        return qMax(0, free);
    }

    /// How much taller it can get as its lines are dragged
    int growth() const
    {
        return clearance(m_heldEdges ? (m_heldEdges & Qt::TopEdge ? Qt::TopEdge : Qt::BottomEdge) : m_spot.y() >= 1 ? Qt::TopEdge : Qt::BottomEdge);
    }

    /// The height a stack can have where the group is, whatever it has now
    int tallestStack() const
    {
        return m_placed.height() - outsideStacks() + growth();
    }

    /// The top and bottom it can reach: the whole height, the bars along the edges kept off as obstacles (clearOfOthers),
    /// so a group can sit beside the top bar; the timeline along the bottom is the canvas's edge for them
    QPair<int, int> spanY() const
    {
        return {margin, parentWidget()->height() - margin - parentWidget()->property("studioTimelineReach").toInt()};
    }

    /// The place \p width wide between the bars along the top and bottom
    QRect sideBox(bool left, int width) const
    {
        const QWidget *area = parentWidget();
        const int top = area->property(topInsetProperty).toInt() + margin;
        const int bottom = area->height() - area->property(bottomInsetProperty).toInt() - margin;
        return QRect(left ? margin : area->width() - margin - width, top, width, qMax(0, bottom - top));
    }

    /// The pills along the canvas's edges and the window's handle, which the groups keep off
    QVector<QRect> barRects() const
    {
        QVector<QRect> bars;
        for (QObject *child : parentWidget()->children()) {
            auto *widget = qobject_cast<QWidget *>(child);
            if (!widget || widget->isHidden()) continue;
            const QString name = widget->objectName();
            if (name == QLatin1String("studioTopPill") || name == QLatin1String("studioWindowPill") || name == QLatin1String("studioWindowHandle")) {
                // a bar gliding somewhere is already there
                const QRect target = widget->property("studioTarget").toRect();
                bars << (target.isValid() ? target : widget->geometry());
            }
        }
        return bars;
    }

    /// The place of a box at \p box, from its side, as shares of the room it has; \p snap: caught by the edges and the middle
    QPointF spotOf(const QRect &box, bool left, bool snap) const
    {
        const QWidget *area = parentWidget();
        const QPair<int, int> span = spanY();
        const int across = left ? box.x() - margin : area->width() - margin - box.x() - box.width();
        const int down = box.y() - span.first;
        const int roomX = area->width() - 2 * margin - box.width();
        const int roomY = span.second - span.first - box.height();
        const QSize grown = roomGrowth(area);
        if (snap) return QPointF(shareOf(across, roomX, grown.width()), shareOf(down, roomY, grown.height()));
        return QPointF(shareAt(across, roomX, grown.width()), shareAt(down, roomY, grown.height()));
    }

    void setSide(bool left)
    {
        if (left == m_left) return;
        m_left = left;
        placeEdges();
    }

    /// One more each time a group is made or moved: the one moved last makes way for the others
    static quint64 &settledCount()
    {
        static quint64 count = quint64(1) << 32;
        return count;
    }
    /// One less each time a group is to stay where it is and the others make way
    static quint64 &firstCount()
    {
        static quint64 count = quint64(1) << 32;
        return count;
    }

    /// The columns over the canvas area (it has no meta object, so findChildren() would take any widget)
    QList<KisStudioPanelColumn *> columnsBeside() const
    {
        QList<KisStudioPanelColumn *> columns;
        for (QObject *child : parentWidget()->children()) {
            if (auto *column = dynamic_cast<KisStudioPanelColumn *>(child)) columns << column;
        }
        return columns;
    }

    /**
     * \p wanted, docked, in the room the bars and the groups that settled before \p settled leave along its side: moved
     * along it, then as short as \p least, and only where that isn't enough beside them (clearOfOthers())
     */
    QRect besideOthers(const QRect &wanted, const QPair<int, int> &span, int least, quint64 settled, const KisStudioPanelColumn *moving) const
    {
        QVector<QRect> obstacles = barRects();
        for (KisStudioPanelColumn *other : columnsBeside()) {
            if (other != moving && !other->isHidden() && other->m_settled <= settled) obstacles << other->targetGeometry();
        }
        if (std::none_of(obstacles.cbegin(), obstacles.cend(), [&](const QRect &them) { return them.intersects(wanted); })) return wanted;
        std::sort(obstacles.begin(), obstacles.end(), [](const QRect &a, const QRect &b) { return a.top() < b.top(); });
        QRect best;
        int bestCost = std::numeric_limits<int>::max();
        int from = span.first;
        auto consider = [&](int to) {
            const int height = qMin(wanted.height(), to - from);
            if (height < least || height <= 0) return;
            const int y = qBound(from, wanted.top(), to - height);
            const int cost = 2 * (wanted.height() - height) + qAbs(y - wanted.top());
            if (cost >= bestCost) return;
            bestCost = cost;
            best = QRect(wanted.x(), y, wanted.width(), height);
        };
        for (const QRect &them : qAsConst(obstacles)) {
            if (them.left() > wanted.right() || them.right() < wanted.left()) continue;
            consider(them.top() - margin);
            from = qMax(from, them.bottom() + 1 + margin);
        }
        consider(span.second);
        return best.isNull() ? clearOfOthers(wanted, span, settled, moving) : best;
    }

    /// \p wanted moved the least it takes off the bars and the panel groups but \p moving that settled before \p settled (those it overlaps)
    QRect clearOfOthers(QRect wanted, const QPair<int, int> &span, quint64 settled, const KisStudioPanelColumn *moving) const
    {
        // the bars never move for a group, so they count first
        QVector<QRect> obstacles = barRects();
        const int fixed = obstacles.size();
        for (KisStudioPanelColumn *other : columnsBeside()) {
            if (other == moving || other->isHidden() || other->m_settled > settled) continue;
            obstacles << other->targetGeometry();
        }
        auto clear = [&](const QRect &at, int count) {
            for (int i = 0; i < count; i++) {
                if (obstacles[i].intersects(at)) return false;
            }
            return true;
        };
        if (clear(wanted, obstacles.size())) return wanted;
        // the nearest place clear of them all: beside, above or below any of them, or in a corner two of them make
        const int gap = margin;
        QVector<int> xs{wanted.x()};
        QVector<int> ys{wanted.y()};
        for (const QRect &them : qAsConst(obstacles)) {
            xs << them.right() + 1 + gap << them.left() - gap - wanted.width();
            ys << them.bottom() + 1 + gap << them.top() - gap - wanted.height();
        }
        const int minX = margin;
        const int maxX = parentWidget()->width() - margin - wanted.width();
        // the boxes and the bars first: when nothing is clear of all, at least off them
        for (int count : {int(obstacles.size()), fixed}) {
            QRect best;
            for (int x : qAsConst(xs)) {
                for (int y : qAsConst(ys)) {
                    if (x < minX || x > maxX || y < span.first || y + wanted.height() > span.second) continue;
                    const QRect at(QPoint(x, y), wanted.size());
                    if (!clear(at, count)) continue;
                    if (best.isNull() || (at.topLeft() - wanted.topLeft()).manhattanLength() < (best.topLeft() - wanted.topLeft()).manhattanLength()) best = at;
                }
            }
            if (!best.isNull()) return best;
        }
        return wanted;
    }

    /// The edges and corners that can be dragged, over the panels and only while they are shown
    void placeEdges()
    {
        const int under = PanelStack::gap() + 1;
        const int reach = SizeHandle::cornerReach;
        for (SizeHandle *handle : qAsConst(m_edges)) {
            const Qt::Edges edges = handle->edges();
            // one in the hand stays, wherever it is dragged to
            bool shown = panelsShown();
            for (Qt::Edge at : {Qt::LeftEdge, Qt::RightEdge}) shown = shown && (!(edges & at) || isFree(at));
            // each lane has its own over the canvas, under its last panel
            if (edges == Qt::BottomEdge) shown = shown && (isDocked() || m_spot.y() >= 1);
            if (!shown && !handle->isPressed()) {
                handle->hide();
                continue;
            }
            const bool right = edges & Qt::RightEdge;
            const bool below = edges & Qt::BottomEdge;
            QRect at;
            if (edges == Qt::LeftEdge || edges == Qt::RightEdge) {
                at = QRect(right ? width() - edge : 0, 0, edge, height());
            } else if (edges == Qt::TopEdge) {
                at = QRect(0, 0, width(), edge);
            } else if (edges == Qt::BottomEdge) {
                at = QRect(0, height() - under, width(), under);
            } else {
                at = QRect(right ? width() - reach : 0, below ? height() - reach : 0, reach, reach);
                // along both edges only: what is inside them is the panel's
                const int thick = below ? under : edge;
                const QRegion along = QRegion(right ? reach - edge : 0, 0, edge, reach) | QRegion(0, below ? reach - thick : 0, reach, thick);
                if (handle->mask() != along) handle->setMask(along);
            }
            if (handle->geometry() != at) handle->setGeometry(at);
            if (handle->isHidden()) {
                handle->show();
                handle->raise();
            }
        }
    }

    QVector<PanelStack *> m_stacks;
    /// Those given a place already
    QVector<PanelStack *> m_laid;
    QVector<LaneDivider *> m_dividers;
    QPointer<QWidget> m_strip;
    QVector<SizeHandle *> m_edges; ///< the corners after the edges, over them
    /// When it was made or last moved (see settledCount())
    quint64 m_settled {0};
    bool m_left {false};
    QPointF m_spot;
    /// Its height when its place was taken (see place()), or, docked, given to it
    int m_refHeight {0};
    bool m_given {false};
    /// Its open panels when last placed (see followPanels()), and since one opened and since its place was read back
    QSet<const QDockWidget *> m_open;
    QElapsedTimer m_opened;
    QElapsedTimer m_restored;
    QSize m_openSize;
    bool m_shownPanels {true};
    /// Where it was last placed, as if open; while dragged, where it would go let go there
    QRect m_placed;
    /// Where its place puts it before it makes way for anything
    QRect m_held;
    QPoint m_pointer; ///< while dragged, over the canvas area
    /// Its size while dragged (see place())
    QSize m_movingSize;
    /// Takes it where it is going
    KisStudioGlide *m_glide {nullptr};
    /// The window's as it was last placed
    QSize m_areaSize;
    /// An edge is reset, not dragged: it is held, and glides
    bool m_resetting {false};
    QElapsedTimer m_shown;
    /// Since it was dropped or placed
    QElapsedTimer m_chosen;
    QVector<int> m_widths;
    /// The lanes as a line between them, or an edge, was pressed
    QVector<LineShare> m_laneStart;
    QVector<int> m_widthsStart;
    /// An edge or a corner is in the hand
    bool m_sizing {false};
    /// The edges held (a line inside it holds the one it moves), and the group's place as they were taken
    Qt::Edges m_heldEdges;
    QRect m_heldFrom;
    int m_heldRef {0};
    bool m_pressed {false};
    bool m_moving {false};
    /// Dragged while as tall as the window, not pulled off yet
    bool m_undocking {false};
    /// Dragged to the window's side
    bool m_docking {false};
    QPoint m_grab;
    QPoint m_pressPos;
    DragPace m_pace;
};

/**
 * An unpinned panel opened in glass over the canvas. It is a child of the main
 * window, above the pills: a separate window could not show QML panels, and a
 * floating dock would be saved with the window state, which crashes on restore.
 */
class FlyoutWindow : public QWidget
{
public:
    explicit FlyoutWindow(QWidget *mainWindow)
        : QWidget(mainWindow)
    {
        setObjectName(QStringLiteral("studioFlyout"));
        setAttribute(Qt::WA_TranslucentBackground);
        KisStudioGlass::setOverOverlays(this);
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(1, 1, 1, 1);
        layout->setSpacing(0);
    }

    void hold(QDockWidget *dock)
    {
        m_panel = dock;
        KisStudioGlass::setSeeThrough(dock, true);
        // a list stays a list here as in a column: shown while still small it turned into an empty strip
        keepUpright(dock, true);
        layout()->addWidget(dock);
        dock->show();
    }

    /// Lets go of the panel, which stays a child of this window until docked elsewhere
    void release()
    {
        if (m_panel) {
            layout()->removeWidget(m_panel);
            KisStudioGlass::setSeeThrough(m_panel, false);
        }
        m_panel = nullptr;
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        paintGlass(painter, this, 12, 0.14);
    }

private:
    QPointer<QDockWidget> m_panel;
};


#endif // KISSTUDIOPANELCOLUMN_P_H
