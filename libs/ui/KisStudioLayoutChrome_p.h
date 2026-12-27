/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOLAYOUTCHROME_P_H
#define KISSTUDIOLAYOUTCHROME_P_H

#include "KisStudioLayoutParts_p.h"
#include "KisStudioNear.h"

// The panel stack, the rails' and top bar's pills, the window handle and the line between lanes; private to
// KisStudioLayout*.cpp

namespace KisStudioLayoutParts
{
/**
 * The pinned panels of a column, stacked top to bottom. Each is as tall as its
 * contents, or as its handle set it; when they don't all fit, the ones that
 * scroll give up room, those sized by hand last.
 */
class PanelStack : public QWidget
{
public:
    /// Height of the handle under each panel; taller for fingers
    static int gap() { return KisTouchMode::isActive() ? 12 : 6; }
    /// A scrolling panel keeps at least this much of its contents
    static constexpr int minimumContents = 56;
    /// The height a scrolling panel is first given is its contents', within these: a short list has room to
    /// grow into, and a long one (measured perhaps before it was filtered) doesn't take the whole column
    static constexpr int settledMinimum = 160;
    static constexpr int settledMaximum = 360;

    /// A panel's height, set by its handle or when it was first laid out; 0: not set yet
    std::function<int(const QDockWidget *)> userHeight;
    /// A panel that scrolls was laid out for the first time and fitted to its contents: its height from now on
    std::function<void(QDockWidget *dock, int height)> settled;
    /// Its handle moved: \p height for \p dock, 0 to fit it again; \p done once let go
    std::function<void(QDockWidget *dock, int height, bool done)> resizedByUser;
    /// How tall the stack would like to be has changed
    std::function<void()> wantsHeight;
    /// How much taller the group can get with its other edge staying where it is, clear of what is beside it
    std::function<int()> room;
    /// The tallest the stack can be where it is, for a panel that takes the room left (takesRoom()); 0: it has a height of its own
    std::function<int()> tallest;
    /// One of its lines was taken in the hand, or let go
    std::function<void(bool held)> holding;
    /// One of its panels was shown or hidden
    std::function<void()> shownChanged;
    /// Whether what moves in it now glides
    std::function<bool()> eases;
    /// The items the artist put at the foot of \p dock, or null
    std::function<KisStudioBarButtons *(const QDockWidget *dock)> itemsOf;
    /// An item was dropped on \p dock, which has no use for it itself
    std::function<void(const QDockWidget *dock, QDropEvent *event)> itemDropped;

    explicit PanelStack(QWidget *parent)
        : QWidget(parent)
    {
        setAcceptDrops(true);
        m_timer.setSingleShot(true);
        m_timer.setInterval(0);
        QObject::connect(&m_timer, &QTimer::timeout, this, [this]() { relayout(true); });
        QObject::connect(KisTouchMode::instance(), &KisTouchMode::changed, this, [this]() { later(); });
    }

    QList<QDockWidget *> panels() const
    {
        QList<QDockWidget *> docks;
        for (const QPointer<QDockWidget> &dock : m_panels) {
            if (dock && dock->parentWidget() == this) docks << dock;
        }
        return docks;
    }

    /// Takes \p docks in this order, each keeping its visibility
    void setPanels(const QList<QDockWidget *> &docks)
    {
        m_panels.clear();
        for (QDockWidget *dock : docks) {
            const bool shown = !dock->isHidden();
            KisStudioGlass::setSeeThrough(dock, true);
            keepUpright(dock, true);
            if (dock->parentWidget() != this) {
                // it goes to its place from where it was
                if (dock->isVisible()) m_from.insert(dock, dock->mapToGlobal(QPoint()));
                dock->clearMask();
                dock->setParent(this);
            }
            dock->setVisible(shown);
            dock->removeEventFilter(m_watcher);
            watch(dock);
            m_panels << dock;
        }
        later();
    }

    /// The group stands on the window's bottom edge: it grows and shrinks at its top
    void setFromBottom(bool fromBottom)
    {
        if (m_fromBottom == fromBottom) return;
        m_fromBottom = fromBottom;
        later();
    }

    /// The group has a height of its own: the last open panel takes what the others leave, and only the lines between move
    void setFilling(bool filling)
    {
        if (m_filling == filling) return;
        m_filling = filling;
        later();
    }

    /// A line between its panels, or its edge, is in the hand
    bool isDragging() const { return m_dragging; }

    /// The width its panels are laid out for, which it may still be gliding to
    int laidWidth() const { return m_laidWidth; }
    void setLaidWidth(int width)
    {
        if (width == m_laidWidth) return;
        m_laidWidth = width;
        // a new width rewraps grids of tiles
        later();
    }

    /// Lays its panels out for the height it is going to
    void layFor(int height)
    {
        const QSize size(m_laidWidth, height);
        if (size == m_laidFor) return;
        m_laidFor = size;
        arrange();
    }

    /// A panel is folding or opening, step by step: the others go with it at once
    bool isFolding() const
    {
        // the fold's own animation (see KisStudioLayout::gripClicked()): a dock's maximum height is also its layout's to set
        if (!m_layout) m_layout = window()->findChild<KisStudioLayout *>();
        const QList<QDockWidget *> docks = panels();
        return m_layout && std::any_of(docks.cbegin(), docks.cend(), [this](const QDockWidget *dock) {
            const auto *fold = m_layout->findChild<QVariantAnimation *>(QStringLiteral("studioFold_") + dock->objectName(), Qt::FindDirectChildrenOnly);
            return fold && fold->state() == QAbstractAnimation::Running;
        });
    }

    void finishGlides()
    {
        for (QDockWidget *dock : panels()) {
            if (KisStudioGlide *glide = KisStudioGlide::find(dock)) glide->finish();
            KisStudioBarButtons *items = itemsOf ? itemsOf(dock) : nullptr;
            if (KisStudioGlide *glide = KisStudioGlide::find(items)) glide->finish();
        }
    }

    /// Its panels as a drag of a line finds them
    void startDrag()
    {
        finishGlides();
        m_start.clear();
        m_shares.clear();
        int total = 0;
        for (QDockWidget *dock : panels()) {
            if (dock->isHidden()) continue;
            const Measure m = measure(dock);
            const bool folded = isFolded(dock);
            LineShare share;
            share.size = dock->height();
            share.minimum = folded ? share.size : qMin(m.minimum, share.size);
            share.maximum = folded ? share.size : qMax(share.size, mostOf(dock));
            m_shares << share;
            m_start << Start{dock, share.size < m.want, false};
            total += share.size + itemsHeight(dock) + gap();
        }
        // a lane shorter than the others grows beside them first
        m_slack = qMax(0, height() - total);
        m_dragging = true;
        if (holding) holding(true);
    }

    /// The line under its last panel, or with \p top the edge above its first, moved \p dy from startDrag(); \p done once let go
    void dragEdge(bool top, int dy, bool done)
    {
        dragLine(top ? -1 : m_shares.size() - 1, dy, done);
    }

    /// While its width is dragged its panels keep the heights they have, those with none set too: only what is held moves.
    /// \p keep false: back as it began; done: kept from now on
    void keepHeights(bool keep)
    {
        if (!resizedByUser || keep == !m_kept.isEmpty()) return;
        if (!keep) {
            for (const QPointer<QDockWidget> &dock : qAsConst(m_kept)) {
                if (dock) resizedByUser(dock, 0, false);
            }
            m_kept.clear();
            return;
        }
        for (QDockWidget *dock : panels()) {
            if (dock->isHidden() || isFolded(dock) || takesRoom(dock) || (userHeight && userHeight(dock) > 0)) continue;
            m_kept << dock;
            resizedByUser(dock, qMax(1, heightOf(dock)), false);
        }
    }
    void keptHeights()
    {
        for (const QPointer<QDockWidget> &dock : qAsConst(m_kept)) {
            if (dock) resizedByUser(dock, qMax(1, heightOf(dock)), true);
        }
        m_kept.clear();
    }

    /// Whether any of its panels can be made taller, and by how much they all can be made shorter, from startDrag()
    bool canStretch() const
    {
        return std::any_of(m_shares.cbegin(), m_shares.cend(), [](const LineShare &share) { return share.maximum > share.minimum; });
    }
    int spare() const
    {
        int spare = 0;
        for (const LineShare &share : m_shares) spare += share.size - share.minimum;
        return spare;
    }

    /// Fits its first or last open panel to its contents, as a right click on its line does
    void fitEdge(bool top)
    {
        QDockWidget *edge = nullptr;
        for (QDockWidget *dock : panels()) {
            if (dock->isHidden() || isFolded(dock) || (top && edge)) continue;
            edge = dock;
        }
        fit(edge);
    }

    /// The height all its shown panels want, with their handles
    int wantedHeight()
    {
        int total = 0;
        int shown = 0;
        for (QDockWidget *dock : panels()) {
            if (dock->isHidden()) continue;
            total += measure(dock).want + itemsHeight(dock);
            shown++;
        }
        // a handle under the last one too, so it can be made taller
        return total + shown * gap();
    }

    /// The least its panels fit in, and the most they can take
    int leastHeight()
    {
        int total = 0;
        for (QDockWidget *dock : panels()) {
            if (!dock->isHidden()) total += measure(dock).minimum + itemsHeight(dock) + gap();
        }
        return total;
    }
    int mostHeight() const
    {
        int total = 0;
        for (QDockWidget *dock : panels()) {
            if (dock->isHidden()) continue;
            total += (isFolded(dock) ? titleHeightOf(dock) : mostOf(dock)) + itemsHeight(dock) + gap();
        }
        return total;
    }

    /// How tall \p dock gets as it unfolds in a stack \p height tall: what the others leave, if it is it that takes that
    int unfoldedHeight(QDockWidget *dock, int height)
    {
        bool after = false;
        for (QDockWidget *other : panels()) {
            if (other->isHidden()) continue;
            height -= gap() + itemsHeight(other);
            if (other != dock) height -= measure(other).want;
            if (after && !isFolded(other)) return 0;
            after = after || other == dock;
        }
        return height;
    }

    bool hasFolded() const
    {
        const QList<QDockWidget *> docks = panels();
        return std::any_of(docks.cbegin(), docks.cend(), [](const QDockWidget *dock) { return !dock->isHidden() && isFolded(dock); });
    }

    /// Its panels shown and not folded
    QSet<const QDockWidget *> openPanels() const
    {
        QSet<const QDockWidget *> open;
        for (const QDockWidget *dock : panels()) {
            if (!dock->isHidden() && !isFolded(dock)) open << dock;
        }
        return open;
    }

    /// Its panels keep the heights they have, as if set by hand
    void takeHeights()
    {
        if (!resizedByUser) return;
        for (QDockWidget *dock : panels()) {
            if (dock->isHidden() || isFolded(dock) || takesRoom(dock) || (userHeight && userHeight(dock) == heightOf(dock))) continue;
            resizedByUser(dock, qMax(1, heightOf(dock)), true);
        }
    }

    QSize sizeHint() const override { return QSize(width(), m_wanted); }

    /// Lays the panels out again soon, once their contents have settled
    void later()
    {
        m_passes = 0;
        m_timer.start();
    }

    /// Lays the panels out in the stack's height; \p ask: first see whether the stack wants another height
    void relayout(bool ask)
    {
        if (ask) {
            const int wanted = wantedHeight();
            const int most = mostHeight();
            if (wanted != m_wanted || (m_filling && most != m_most)) {
                m_wanted = wanted;
                m_most = most;
                updateGeometry();
                // the column resizes the stack, which lays the panels out
                if (wantsHeight) wantsHeight();
            }
        }
        arrange();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        // its panels are laid out for the size it is going to (layFor()); grids rewrap once more when it is there
        if (event->oldSize().width() != width() && width() == m_laidWidth) later();
    }

    // what the panel under it has no use for: it goes to the panel's foot
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (!KisStudioItems::keyOf(event->mimeData()).isEmpty()) event->acceptProposedAction();
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        const QDockWidget *dock = dockAt(event->pos());
        event->setAccepted(dock);
        if (!m_dropMark) m_dropMark = new DropMark(this);
        if (dock) m_dropMark->showAt(dock->geometry());
        else m_dropMark->hide();
    }

    void dragLeaveEvent(QDragLeaveEvent *) override
    {
        if (m_dropMark) m_dropMark->hide();
    }

    void dropEvent(QDropEvent *event) override
    {
        if (m_dropMark) m_dropMark->hide();
        const QDockWidget *dock = dockAt(event->pos());
        if (dock && itemDropped) itemDropped(dock, event);
    }

private:
    struct Measure {
        int want {0};
        int minimum {0};
        bool byHand {false};
    };

    /// None on the only panel of a group, whose grip moves and folds it instead (see PanelGrip::setAlone())
    static int titleHeightOf(const QDockWidget *dock)
    {
        const QWidget *title = dock->titleBarWidget();
        return title && !title->isHidden() ? qMax(title->height(), title->minimumHeight()) : 0;
    }

    static bool isFolded(const QDockWidget *dock) { return dock->widget() && dock->widget()->property("studioFolded").toBool(); }

    /// The panel at \p pos, open, or the one whose items are there
    QDockWidget *dockAt(const QPoint &pos) const
    {
        QDockWidget *found = nullptr;
        for (QDockWidget *dock : panels()) {
            if (!dock->isHidden() && dock->y() <= pos.y()) found = dock;
        }
        return found && !isFolded(found) ? found : nullptr;
    }

    /// Whether \p dock takes the room its column leaves: a page of the web has no height of its own
    static bool takesRoom(const QDockWidget *dock) { return dock->property("studioTakesRoom").toBool(); }

    QDockWidget *firstTaker() const
    {
        for (QDockWidget *dock : panels()) {
            if (!dock->isHidden() && !isFolded(dock) && takesRoom(dock)) return dock;
        }
        return nullptr;
    }

    /// The height left in the group by the panels beside \p dock
    int roomLeftFor(const QDockWidget *dock)
    {
        int left = tallest() - gap();
        for (QDockWidget *other : panels()) {
            if (other == dock || other->isHidden()) continue;
            // of several, each gets no more than it needs but the first
            left -= gap() + itemsHeight(other) + (takesRoom(other) && !isFolded(other) ? other->minimumSizeHint().height() : measure(other).want);
        }
        return left - itemsHeight(dock);
    }

    /// The height of the items at the foot of \p dock, laid out for the stack's width
    int itemsHeight(const QDockWidget *dock) const
    {
        KisStudioBarButtons *items = itemsOf && !isFolded(dock) ? itemsOf(dock) : nullptr;
        return items ? items->fitWidth(m_laidWidth - 2 * KisModernStyle::space2) + KisModernStyle::space1 : 0;
    }

    /// \p dock's main scroll area (mainScrollArea()), kept: a drag measures every panel at each move. Looked for
    /// again once it is gone, hidden or out of the panel, or the panel holds other contents
    QAbstractScrollArea *scrollAreaOf(QDockWidget *dock)
    {
        FoundArea &found = m_scrollAreas[dock];
        QAbstractScrollArea *area = found.area;
        if (area && found.contents == dock->widget() && dock->isAncestorOf(area) && area->isVisibleTo(dock)) return area;
        found.contents = dock->widget();
        found.area = mainScrollArea(dock);
        return found.area;
    }

    /// The tallest \p dock has a use for: what it holds sets it (the color picker is no taller than it is wide)
    static int mostOf(const QDockWidget *dock)
    {
        const QLayout *held = dock->widget() ? dock->widget()->layout() : nullptr;
        const int contents = held ? held->totalMaximumSize().height() : QWIDGETSIZE_MAX;
        return qMin(dock->maximumHeight(), contents >= QWIDGETSIZE_MAX ? QWIDGETSIZE_MAX : titleHeightOf(dock) + qMax(contents, dock->minimumSizeHint().height()));
    }

    Measure measure(QDockWidget *dock)
    {
        Measure m;
        const int titleHeight = titleHeightOf(dock);
        if (isFolded(dock)) {
            m.want = m.minimum = titleHeight;
            return m;
        }
        int natural;
        QAbstractScrollArea *area = scrollAreaOf(dock);
        int byHand = userHeight ? userHeight(dock) : 0;
        // with its height set, only whether it has a little to show counts: a long list (layers, the history
        // after every stroke) isn't walked row by row
        const int contents = area ? contentsHeight(area, byHand > 0 ? minimumContents : std::numeric_limits<int>::max()) : -1;
        if (area && contents >= 0 && dock->height() <= titleHeight) {
            // not laid out yet: measured again once it is
            m_remeasure = true;
        }
        if (area && contents >= 0 && dock->height() > titleHeight) {
            // what isn't the scroll area, from the size hints (the current sizes are off when squeezed), and its frame
            const int chrome = dock->sizeHint().height() - area->sizeHint().height() + area->height() - area->viewport()->height();
            natural = chrome + qMax(contents, minimumContents);
            m.minimum = chrome + qMin(qMax(contents, 1), minimumContents);
        } else {
            natural = dock->hasHeightForWidth() ? dock->heightForWidth(m_laidWidth) : dock->sizeHint().height();
            m.minimum = dock->minimumSizeHint().height();
            if (byHand <= 0 && takesRoom(dock) && firstTaker() == dock && tallest && tallest() > 0) natural = qMax(natural, roomLeftFor(dock));
        }
        // a panel that scrolls keeps the height it first fitted, so what grows in it (layers, brushes) scrolls
        // instead of pushing the panels below it down; its handle sets another, a right click fits it again
        if (byHand <= 0 && area && contents >= 0 && dock->height() > titleHeight && settled) {
            byHand = qBound(settledMinimum, natural, settledMaximum);
            settled(dock, byHand);
        }
        m.byHand = byHand > 0;
        m.want = m.byHand ? byHand : natural;
        // never below what its own layout needs (Qt wouldn't make it smaller); a fold animating caps it, below that too
        m.minimum = qMax(m.minimum, qMax(titleHeight, qMax(dock->minimumSizeHint().height(), dock->minimumHeight())));
        const int most = mostOf(dock);
        m.minimum = qMin(m.minimum, most);
        m.want = qBound(m.minimum, m.want, most);
        return m;
    }

    void arrange()
    {
        m_remeasure = false;
        QList<QDockWidget *> shown;
        for (QDockWidget *dock : panels()) {
            if (!dock->isHidden()) shown << dock;
        }
        QVector<Measure> sizes;
        QVector<int> feet;
        int total = shown.size() * gap();
        for (QDockWidget *dock : shown) {
            sizes << measure(dock);
            feet << itemsHeight(dock);
            total += sizes.last().want + feet.last();
        }
        // measured again after the column was sized: it follows
        if (total != m_wanted && m_passes < 3) {
            m_passes++;
            m_wanted = total;
            updateGeometry();
            QTimer::singleShot(0, this, [this]() {
                if (wantsHeight) wantsHeight();
            });
        }
        // too tall: the panels give up room down to their minimum, those fitted to their contents first
        int deficit = total - m_laidFor.height();
        for (int round = 0; round < 2 && deficit > 0; round++) {
            const bool byHand = round == 1;
            int room = 0;
            for (int i = 0; i < sizes.size(); i++) {
                if (sizes[i].byHand == byHand) room += sizes[i].want - sizes[i].minimum;
            }
            if (room <= 0) continue;
            const int take = qMin(deficit, room);
            int taken = 0;
            for (int i = 0; i < sizes.size(); i++) {
                if (sizes[i].byHand != byHand) continue;
                const int share = int(qint64(take) * (sizes[i].want - sizes[i].minimum) / room);
                sizes[i].want -= share;
                taken += share;
            }
            // what rounding left over, from the first that can give it
            for (int i = 0; i < sizes.size() && taken < take; i++) {
                if (sizes[i].byHand != byHand) continue;
                const int share = qMin(take - taken, sizes[i].want - sizes[i].minimum);
                sizes[i].want -= share;
                taken += share;
            }
            deficit -= taken;
        }
        if (m_filling && deficit < 0) {
            int last = -1;
            const int taker = shown.indexOf(firstTaker());
            if (taker >= 0 && !sizes[taker].byHand) last = taker;
            for (int i = 0; i < shown.size() && (taker < 0 || last != taker); i++) {
                if (!isFolded(shown[i]) && (last < 0 || mostOf(shown[i]) >= sizes[i].want - deficit)) last = i;
            }
            // what it has no use for goes to the others, from the bottom
            auto give = [&](int i) {
                const int more = isFolded(shown[i]) ? 0 : qBound(0, mostOf(shown[i]) - sizes[i].want, -deficit);
                sizes[i].want += more;
                deficit += more;
            };
            if (last >= 0) give(last);
            for (int i = shown.size() - 1; i >= 0 && deficit < 0; i--) give(i);
        }

        while (m_handles.size() < shown.size()) {
            auto *handle = new SizeHandle(this, Qt::BottomEdge);
            handle->setToolTip(i18nc("@info:tooltip the line under a panel", "Drag: resize\nRight-click: fit"));
            m_handles << handle;
        }
        // one just shown is where it will be from the start: the others leave it the room, or the glass opens over it
        const bool glides = eases && eases();
        const QPoint away = QPoint(0, 0) - onTheWay();
        int y = 0;
        for (int i = 0; i < shown.size(); i++) {
            QDockWidget *dock = shown[i];
            const QRect place(0, y, m_laidWidth, sizes[i].want);
            const bool there = m_there.contains(dock) || m_from.contains(dock);
            if (m_from.contains(dock)) dock->move(mapFromGlobal(m_from.take(dock)));
            else if (!there) dock->setGeometry(place.translated(away));
            if (!there && glides) m_new << dock;
            glideOf(dock)->goTo(place, !glides);
            y += sizes[i].want;
            if (itemsOf) {
                if (KisStudioBarButtons *items = itemsOf(dock)) {
                    if (items->parentWidget() != this) items->setParent(this);
                    KisStudioGlide::of(items)->goTo(QRect(KisModernStyle::space2, y, m_laidWidth - 2 * KisModernStyle::space2, qMax(0, feet[i] - KisModernStyle::space1)),
                                                    !glides || !m_there.contains(dock));
                    items->setVisible(feet[i] > 0);
                    y += feet[i];
                }
            }
            SizeHandle *handle = m_handles[i];
            handle->setGeometry(0, y, m_laidWidth, gap());
            handle->raise();
            QPointer<QDockWidget> target = dock;
            handle->pressed = [this]() { startDrag(); };
            handle->dragged = [this, i](const QPoint &by, bool done) { dragLine(i, by.y(), done); };
            handle->reset = [this, target]() { fit(target); };
            handle->setVisible((!m_fromBottom && !m_filling) || i < shown.size() - 1);
            y += gap();
        }
        for (int i = shown.size(); i < m_handles.size(); i++) m_handles[i]->hide();
        m_there.clear();
        for (QDockWidget *dock : qAsConst(shown)) m_there << dock;
        m_from.clear();
        clipPanels();
        if (itemsOf) {
            for (QDockWidget *dock : panels()) {
                KisStudioBarButtons *items = dock->isHidden() ? itemsOf(dock) : nullptr;
                if (items && items->parentWidget() == this) items->hide();
            }
        }
        if (m_remeasure && m_passes < 3) {
            m_passes++;
            m_timer.start();
        }
    }

    /// The height \p dock has, or is going to
    static int heightOf(const QDockWidget *dock)
    {
        const KisStudioGlide *glide = KisStudioGlide::find(dock);
        return glide ? glide->targetRect().height() : dock->height();
    }

    KisStudioGlide *glideOf(QDockWidget *dock)
    {
        KisStudioGlide *glide = KisStudioGlide::of(dock);
        // this lane's now, whichever it was in
        glide->stepped = [this, dock]() {
            if (dock->parentWidget() == this) clipPanels();
        };
        return glide;
    }

    /// How far it is from where it is going, with its group
    QPoint onTheWay() const
    {
        const KisStudioGlide *own = KisStudioGlide::find(this);
        const KisStudioGlide *group = KisStudioGlide::find(parentWidget());
        if (!own || !group) return QPoint();
        return pos() - own->target() + parentWidget()->pos() - group->target();
    }

    /// Panels just shown show only where those above and below have left the room, and one that folds only in the
    /// room it is given, which its contents don't shrink to
    void clipPanels()
    {
        const bool folding = isFolding();
        if (m_new.isEmpty() && !folding && !m_clipped) return;
        bool going = false;
        for (QDockWidget *dock : qAsConst(m_there)) going = going || (dock && KisStudioGlide::of(dock)->isRunning());
        m_clipped = false;
        for (int i = 0; i < m_there.size(); i++) {
            QDockWidget *dock = m_there[i];
            if (!dock) continue;
            int from = 0;
            int to = folding ? qMin(dock->height(), heightOf(dock)) : dock->height();
            if (going && m_new.contains(dock)) {
                if (i > 0 && m_there[i - 1]) from = qMax(from, m_there[i - 1]->geometry().bottom() + 1 - dock->y());
                if (i + 1 < m_there.size() && m_there[i + 1]) to = qMin(to, m_there[i + 1]->y() - dock->y());
            }
            if (from <= 0 && to >= dock->height()) {
                if (!dock->mask().isEmpty()) dock->clearMask();
                continue;
            }
            // an empty mask is none
            dock->setMask(to > from ? QRegion(0, from, dock->width(), to - from) : QRegion(-1, -1, 1, 1));
            m_clipped = true;
        }
        if (!going) m_new.clear();
    }

    void fit(QDockWidget *dock)
    {
        if (dock && resizedByUser) resizedByUser(dock, 0, true);
        relayout(true);
    }

    /// The line under panel \p line (-1: the edge above the first) moved \p dy from where it was pressed (see movedLine())
    void dragLine(int line, int dy, bool done)
    {
        const int count = m_start.size();
        if (!m_dragging) return;
        if (line < count && resizedByUser) {
            const bool between = line >= 0 && line < count - 1;
            const int most = m_filling && between ? 0 : m_slack + (room ? room() : 0);
            const QVector<int> heights = movedLine(m_shares, line, dy, most, m_fromBottom);
            QDockWidget *last = nullptr;
            for (int i = 0; i < count; i++) {
                if (!m_start[i].dock) continue;
                if (heights[i] == m_shares[i].size && !(m_start[i].squeezed && dy) && !m_start[i].changed) continue;
                m_start[i].changed = true;
                last = m_start[i].dock;
                resizedByUser(last, qMax(1, heights[i]), false);
            }
            relayout(true);
            if (done && last) resizedByUser(last, qMax(1, heightOf(last)), true);
        }
        if (!done) return;
        m_dragging = false;
        m_start.clear();
        m_shares.clear();
        if (holding) holding(false);
        // whatever waited for the hand
        if (wantsHeight) wantsHeight();
    }

    /// Lays out again when a panel's contents change size
    void watch(QDockWidget *dock)
    {
        if (!m_watcher) {
            m_watcher = new Watcher(this);
        }
        dock->installEventFilter(m_watcher);
        QAbstractScrollArea *area = mainScrollArea(dock);
        auto *view = qobject_cast<QAbstractItemView *>(area);
        if (view && view->model() && !m_models.contains(view->model())) {
            QAbstractItemModel *model = view->model();
            m_models << model;
            for (auto signal : {&QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved}) {
                QObject::connect(model, signal, this, [this]() { later(); });
            }
            QObject::connect(model, &QAbstractItemModel::modelReset, this, [this]() { later(); });
            QObject::connect(model, &QAbstractItemModel::layoutChanged, this, [this]() { later(); });
        }
        if (auto *tree = qobject_cast<QTreeView *>(view)) {
            QObject::connect(tree, &QTreeView::expanded, this, [this]() { later(); }, Qt::UniqueConnection);
            QObject::connect(tree, &QTreeView::collapsed, this, [this]() { later(); }, Qt::UniqueConnection);
        }
    }

    class Watcher : public QObject
    {
    public:
        explicit Watcher(PanelStack *stack) : QObject(stack), m_stack(stack) {}

    protected:
        bool eventFilter(QObject *watched, QEvent *event) override
        {
            // a panel since moved to another column, or parked, is that one's
            if (watched->parent() != m_stack) return false;
            switch (event->type()) {
            case QEvent::Show:
            case QEvent::Hide:
            case QEvent::LayoutRequest:
                m_stack->later();
                break;
            case QEvent::ShowToParent:
            case QEvent::HideToParent:
                // also while its group is hidden (it has no other panel shown), when Show doesn't come
                m_stack->later();
                if (m_stack->shownChanged) m_stack->shownChanged();
                break;
            default:
                break;
            }
            return false;
        }

    private:
        PanelStack *m_stack;
    };

    QList<QPointer<QDockWidget>> m_panels;
    struct FoundArea {
        QPointer<QWidget> contents;
        QPointer<QAbstractScrollArea> area;
    };
    QHash<const QDockWidget *, FoundArea> m_scrollAreas;
    QList<SizeHandle *> m_handles;
    DropMark *m_dropMark {nullptr};
    QList<QPointer<QAbstractItemModel>> m_models;
    Watcher *m_watcher {nullptr};
    struct Start {
        QPointer<QDockWidget> dock;
        /// Shorter than it would be, for want of room
        bool squeezed {false};
        bool changed {false};
    };
    QVector<Start> m_start;
    QVector<LineShare> m_shares;
    /// Those given the height they had, as the width is dragged
    QVector<QPointer<QDockWidget>> m_kept;
    bool m_dragging {false};
    /// How much shorter than its group it was as the drag began
    int m_slack {0};
    bool m_fromBottom {false};
    bool m_filling {false};
    int m_laidWidth {0};
    QSize m_laidFor;
    /// The panels as last laid out, those of them just shown, and where one from another lane was on the screen
    QList<QPointer<QDockWidget>> m_there;
    QSet<QDockWidget *> m_new;
    /// Some of them are clipped
    bool m_clipped {false};
    QHash<QDockWidget *, QPoint> m_from;
    mutable QPointer<KisStudioLayout> m_layout;
    QTimer m_timer;
    int m_wanted {0};
    int m_most {0};
    bool m_remeasure {false};
    /// Layouts redone in a row to measure panels that weren't laid out yet
    int m_passes {0};
};

/**
 * A glass pill over the canvas, sized to its contents: the tool and brush bars
 * (along the top unless dragged elsewhere by its grip), or the window's buttons
 * in the top right corner. Its empty space drags the window like a title bar.
 */
class TopPill : public QWidget
{
public:
    /// From the canvas's edges; its tiles stand a tileMargin further in
    static constexpr int margin = KisModernStyle::hairline;
    static constexpr int tileHeight = tiledSide + 2 * KisModernStyle::space1;

    TopPill(QWidget *canvasArea, bool right)
        : QWidget(canvasArea)
        , m_right(right)
    {
        setObjectName(right ? QStringLiteral("studioWindowPill") : QStringLiteral("studioTopPill"));
        setProperty(captionProperty, true);
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(right ? tileMargin : 0, tileMargin, 0, tileMargin);
        layout->setSpacing(0);
        layout->setSizeConstraint(QLayout::SetFixedSize);
        if (!right) {
            m_grip = new TopGrip(this);
            m_grip->setFixedSize(gripWidth, tileHeight);
            layout->addWidget(m_grip);
            m_grip->pressed = [this](const QPoint &globalPos) { m_grab = mapFromGlobal(globalPos); };
            m_grip->dragged = [this](const QPoint &globalPos) { dragTo(globalPos); };
            m_grip->dropped = [this]() { if (moved) moved(m_spot); };
        }
        // hidden when the pill is tucked away to its grip
        m_contents = new QWidget(this);
        m_contents->setFixedHeight(tileHeight);
        auto *contents = new QHBoxLayout(m_contents);
        contents->setContentsMargins(0, 0, 0, 0);
        contents->setSpacing(0);
        layout->addWidget(m_contents);
        m_glide = new KisStudioGlide(this);
        setTucked(false);
        canvasArea->installEventFilter(this);
        KisStudioNear::watch(this);
        hide();
    }

    /// Inserts \p widget at \p index, counting the grip
    void insert(int index, QWidget *widget)
    {
        QLayout *contents = m_contents->layout();
        const int at = m_grip ? index - 1 : index;
        static_cast<QHBoxLayout *>(contents)->insertWidget(qBound(0, at, contents->count()), widget);
        spaceOut(widget);
        widget->installEventFilter(this);
    }

    QWidget *contents() const { return m_contents; }
    TopGrip *grip() const { return m_grip; }

    /// What gives up width when the pill doesn't fit its row (the tool chip, whose name is shortened)
    void setSqueezable(QWidget *widget) { m_squeezable = widget; }

    void setTucked(bool tucked)
    {
        if (tucked && m_contents->isVisibleTo(this)) m_openWidth = layout()->sizeHint().width();
        m_tucked = tucked;
        m_contents->setVisible(!tucked);
        if (m_grip) {
            m_grip->setToolTip(tucked ? i18nc("@info:tooltip", "Click: show the bar\nDrag: move")
                                      : i18nc("@info:tooltip", "Drag: move\nClick: hide"));
        }
    }

    void place()
    {
        QWidget *area = parentWidget();
        if (m_right) {
            m_glide->moveTo(QPoint(area->width() - margin - width(), margin));
        } else {
            const QSize grown = roomGrowth(this);
            int y = margin + offsetOf(m_spot.y(), roomY(), grown.height());
            const bool topRow = y < margin + height();
            QPair<int, int> span = spanAt(y);
            // in the top row while it fits there, its name shortened if need be; else in a row of its own under the
            // window's buttons, still clear of the window handle (a large font in a narrow window)
            int squeezed = squeezedTo(area->width() - 2 * margin - (topRow ? m_leftInset + m_rightInset : 0));
            if (topRow && squeezed < 0) {
                squeezed = squeezedTo(area->width() - 2 * margin - m_leftInset);
                y = margin + height() + KisModernStyle::space1;
                span.second = qMax(span.first, area->width() - margin - openWidth());
            }
            if (m_squeezable && !m_tucked && qAbs(squeezed) != m_squeezable->maximumWidth()) m_squeezable->setMaximumWidth(qAbs(squeezed));
            // its width follows the tool: against an edge or in the middle it stays there, elsewhere its grip stays
            // where it was dropped (a share of the room it had at the width it had then)
            int x = span.first + offsetOf(m_spot.x(), span.second - span.first, grown.width());
            if (m_spot.x() > 0 && m_spot.x() < 1 && m_spot.x() != 0.5 && m_refWidth > 0) {
                const int refSpan = span.second + openWidth() - m_refWidth;
                x = qBound(span.first, span.first + offsetOf(m_spot.x(), refSpan - span.first, grown.width()), span.second);
            }
            m_glide->moveTo(QPoint(x, y), m_byPointer);
        }
        KisStudioLayout::keepAbove(this);
    }

    /// Where it was dragged to, as shares of the room it has (see shareOf()), and its width then
    void setSpot(const QPointF &spot, int width)
    {
        m_spot = spot;
        m_refWidth = width;
        place();
    }
    QPointF spot() const { return m_spot; }
    int spotWidth() const { return m_refWidth; }

    /// Whether it sits along the top of the canvas, or else along the bottom
    bool isAtTop() const { return m_spot.y() < 0.5; }

    /// Space in the top row reserved for the window handle on the left and the window's buttons on the right
    void setInsets(int left, int right)
    {
        if (left == m_leftInset && right == m_rightInset) return;
        m_leftInset = left;
        m_rightInset = right;
        place();
    }

    /// Called when resized, moved, shown or hidden, so whatever is placed around it can follow
    std::function<void()> changed;
    /// Called when dropped after a drag by its grip
    std::function<void(const QPointF &spot)> moved;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == parentWidget()
            && (event->type() == QEvent::Resize
                || (event->type() == QEvent::DynamicPropertyChange
                    && static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == "studioTimelineReach"))) {
            place();
        } else if (watched != parentWidget()) {
            // the style sets a tool bar's spacing again when it changes
            if (event->type() == QEvent::StyleChange && !watched->property(tiledProperty).toBool()) spaceOut(static_cast<QWidget *>(watched));
            // the tiles follow what lies on them, once it is laid out
            if (event->type() == QEvent::LayoutRequest || event->type() == QEvent::Resize || event->type() == QEvent::StyleChange) {
                QTimer::singleShot(0, this, qOverload<>(&QWidget::update));
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        place();
        if (changed) changed();
    }

    void showEvent(QShowEvent *event) override
    {
        QWidget::showEvent(event);
        if (changed) changed();
    }

    void hideEvent(QHideEvent *event) override
    {
        QWidget::hideEvent(event);
        if (changed) changed();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        if (m_tucked) {
            paintTile(painter, m_grip->geometry().adjusted(KisModernStyle::hairline, 0, -KisModernStyle::hairline, 0), palette());
            return;
        }
        for (QObject *child : m_contents->children()) {
            if (auto *bar = qobject_cast<QWidget *>(child)) paintTiles(painter, bar);
        }
    }

private:
    static constexpr int gripWidth = 14;

    /// Room for each widget's tile, and a gap after the last: a bar that shows nothing takes none
    static void spaceOut(QWidget *bar)
    {
        QLayout *layout = bar->layout();
        if (!layout) return;
        layout->setSpacing(tiledSpacing);
        // a tool bar puts its left margin above what it holds: any here and it all hangs low in its tiles
        layout->setContentsMargins(0, 0, tiledSpacing, 0);
    }

    /// A tile under each widget of \p bar, or of one in it that holds several
    void paintTiles(QPainter &painter, QWidget *bar)
    {
        if (!bar->isVisible() || bar->width() <= 0) return;
        for (QObject *child : bar->children()) {
            auto *widget = qobject_cast<QWidget *>(child);
            if (!widget || !widget->isVisible() || widget->width() <= 0 || widget->testAttribute(Qt::WA_TransparentForMouseEvents)
                || widget->inherits("QToolBarSeparator") || widget->inherits("QToolBarExtension")) continue;
            if (widget->property(tiledProperty).toBool()) {
                // its own widgets come, go and move without the bar around it hearing
                widget->installEventFilter(this);
                paintTiles(painter, widget);
                continue;
            }
            // a wrapper with all it wraps hidden
            QList<QWidget *> parts = widget->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
            // a button's menu is a window of its own
            parts.erase(std::remove_if(parts.begin(), parts.end(), [](const QWidget *part) { return part->isWindow(); }), parts.end());
            if (!parts.isEmpty() && std::none_of(parts.cbegin(), parts.cend(), [](const QWidget *part) { return part->isVisible(); })) continue;
            const int left = widget->mapTo(this, QPoint()).x();
            paintTile(painter, QRect(left - KisModernStyle::space1, tileMargin, widget->width() + 2 * KisModernStyle::space1, tileHeight), palette());
        }
    }

    /// Down to the canvas's bottom edge, or the timeline along it
    int roomY() const { return parentWidget()->height() - parentWidget()->property("studioTimelineReach").toInt() - 2 * margin - height(); }

    /// The squeezable widget's widest for the open pill to fit \p room (QWIDGETSIZE_MAX: it fits whole); negated
    /// when even its narrowest doesn't fit
    int squeezedTo(int room) const
    {
        if (!m_squeezable || m_tucked) return QWIDGETSIZE_MAX;
        const int natural = m_squeezable->sizeHint().width();
        const int whole = layout()->sizeHint().width() - qMin(natural, m_squeezable->maximumWidth()) + natural;
        if (whole <= room) return QWIDGETSIZE_MAX;
        // its icon and a few letters stay
        const int least = qMin(natural, m_squeezable->height() + 6 * m_squeezable->fontMetrics().averageCharWidth());
        const int most = natural - (whole - room);
        return most >= least ? most : -least;
    }

    /// The span its left edge can take at height \p y; in the top row, between the window handle and the window's buttons
    QPair<int, int> spanAt(int y) const
    {
        const bool topRow = y < margin + height();
        const int from = margin + (topRow ? m_leftInset : 0);
        return {from, qMax(from, parentWidget()->width() - margin - (topRow ? m_rightInset : 0) - openWidth())};
    }

    /// Placed as if open, so the grip stays where it was when tucked
    int openWidth() const { return m_tucked ? qMax(width(), m_openWidth) : width(); }

    /// Follows the grip, caught by the edges and the middle as it goes
    void dragTo(const QPoint &globalPos)
    {
        const QPoint at = parentWidget()->mapFromGlobal(globalPos) - m_grab;
        const QSize grown = roomGrowth(this);
        const qreal down = shareOf(at.y() - margin, roomY(), grown.height());
        const QPair<int, int> span = spanAt(margin + offsetOf(down, roomY(), grown.height()));
        m_spot = QPointF(shareOf(at.x() - span.first, span.second - span.first, grown.width()), down);
        m_refWidth = openWidth();
        m_byPointer = at;
        place();
        m_byPointer.reset();
        if (changed) changed();
    }

    bool m_right {false};
    int m_leftInset {0};
    int m_rightInset {0};
    bool m_tucked {false};
    int m_openWidth {0};
    QPointF m_spot;
    int m_refWidth {0};
    QPoint m_grab;
    TopGrip *m_grip {nullptr};
    QWidget *m_contents {nullptr};
    QPointer<QWidget> m_squeezable;
    KisStudioGlide *m_glide {nullptr};
    /// Where the pointer alone puts it, while dragged
    std::optional<QPoint> m_byPointer;
};

/// The application icon in the top-left corner, capping the tool rail: a click goes home, a drag moves the window
class WindowHandle : public QWidget
{
public:
    std::function<void()> clicked;

    explicit WindowHandle(QWidget *canvasArea)
        : QWidget(canvasArea)
    {
        setObjectName(QStringLiteral("studioWindowHandle"));
        setToolTip(i18nc("@info:tooltip the app's icon in the window's corner: your artworks", "Home\nDrag: move\nRight-drag: resize"));
        hide();
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->buttons() != event->button() || (event->button() != Qt::LeftButton && event->button() != Qt::RightButton)) return;
        m_drag.press(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        m_drag.move(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!m_drag.release() && event->button() == Qt::LeftButton && rect().contains(event->pos()) && clicked) clicked();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        paintTile(painter, rect().adjusted(tileMargin, tileMargin, -tileMargin, -tileMargin), palette());
        const int side = qMin(20, qMin(width(), height()) - 12);
        painter.setOpacity(0.85);
        KisIconUtils::loadIcon(QStringLiteral("krita-branding")).paint(&painter, QRect(QPoint(), QSize(side, side)).translated(rect().center() - QPoint(side / 2, side / 2)));
    }

private:
    KisStudioWindowDrag m_drag {this, true};
};

/// A button on the window pill: the menu, Settings or Find
class PillButton : public QAbstractButton
{
public:
    PillButton(const QString &iconName, const QString &toolTip, QWidget *parent)
        : QAbstractButton(parent)
        , m_iconName(iconName)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
        setFixedSize(tiledSide, tiledSide);
        setToolTip(toolTip);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        if (underMouse()) {
            QColor background = palette().color(QPalette::ButtonText);
            background.setAlphaF(0.09);
            painter.setPen(Qt::NoPen);
            painter.setBrush(background);
            painter.drawPath(KisModernStyle::squircle(QRectF(rect()).adjusted(1, 1, -1, -1), KisModernStyle::tileRadius));
        }
        const int iconSize = 18;
        KisIconUtils::loadIcon(m_iconName).paint(&painter, QRect((width() - iconSize) / 2, (height() - iconSize) / 2, iconSize, iconSize));
    }

private:
    QString m_iconName;
};

/// The room between two lanes of a group of panels, a line only near the pointer: dragged, it sets their widths; a click takes them apart
class LaneDivider : public QWidget
{
public:
    static constexpr int thickness = 7;

    std::function<void()> pressed;
    /// How far it was dragged since the press
    std::function<void(int dx)> dragged;
    std::function<void()> released;
    std::function<void()> clicked;
    /// A right click
    std::function<void()> reset;

    explicit LaneDivider(QWidget *parent)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("studioPanelsLanes"));
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::SizeHorCursor);
        setFixedWidth(thickness);
        setToolTip(i18nc("@info:tooltip the line between groups of panels joined side by side", "Joined\nDrag: resize\nClick: separate\nRight-click: even out"));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (!underMouse() && !m_pressed) return;
        QPainter painter(this);
        paintLineMark(painter, this, true, m_at, m_pressed);
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverMove) m_at = static_cast<QHoverEvent *>(event)->pos().y();
        if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverMove || event->type() == QEvent::HoverLeave) update();
        return QWidget::event(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) {
            QWidget::mousePressEvent(event);
            return;
        }
        m_pressed = true;
        m_at = event->pos().y();
        update();
        m_dragging = false;
        m_pressPos = globalMousePos(event);
        if (pressed) pressed();
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_pressed) return;
        if (!(event->buttons() & Qt::LeftButton)) {
            // let go in another window, whose release never comes here: done where it is
            m_pressed = false;
            update();
            if (released) released();
            m_dragging = false;
            return;
        }
        const QPoint by = globalMousePos(event) - m_pressPos;
        const int dx = by.x();
        if (!m_dragging && by.manhattanLength() < KisModernStyle::dragDistance(event)) return;
        m_dragging = true;
        if (dragged) dragged(dx);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || !m_pressed) return;
        m_pressed = false;
        update();
        if (m_dragging) {
            if (released) released();
        } else if (clicked) {
            clicked();
        }
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->accept();
        if (reset && !m_pressed) reset();
    }

private:
    /// Where the pointer is along it
    int m_at {0};
    bool m_pressed {false};
    bool m_dragging {false};
    QPoint m_pressPos;
};

} // namespace KisStudioLayoutParts

using namespace KisStudioLayoutParts;

#endif // KISSTUDIOLAYOUTCHROME_P_H
