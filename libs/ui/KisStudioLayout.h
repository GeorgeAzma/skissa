/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOLAYOUT_H
#define KISSTUDIOLAYOUT_H

#include <QIcon>
#include <QObject>

#include <memory>

#include "kritaui_export.h"

class KisMainWindow;
class KisStudioPanelColumn;
class QAction;
class QDockWidget;
class QMdiArea;

/**
 * The canvas-first Studio layout of the main window: a tool rail and glass
 * pills over the canvas, pinned panels in a column over its edge, and unpinned
 * ones as flyouts. The panels are still Krita's dockers, presented differently;
 * call normalize() after anything restores a window state.
 */
class KRITAUI_EXPORT KisStudioLayout : public QObject
{
    Q_OBJECT
public:
    explicit KisStudioLayout(KisMainWindow *mainWindow);
    ~KisStudioLayout() override;

    /// Whether the Studio layout is enabled in kritarc (on by default)
    static bool isEnabledInConfig();

    /// Where a pill dragged anywhere sits along one axis, as a share of the room it moves in: the edges and the middle catch it.
    /// \p grown: how much larger that room is with the window filling its screen (spotGrowth())
    static qreal spotShare(int offset, int room, int grown = 0);
    static int spotOffset(qreal share, int room, int grown = 0);
    /// How much larger the canvas area around \p widget is with the window filling its screen
    static QSize spotGrowth(const QWidget *widget);
    /// What lies over what on the canvas. What is held passes over all else
    enum class Level { Page, Floating, Bars, Front, Held };
    /**
     * Keeps \p overlay over every lower level and under every higher one, whoever raises or shows it; the order
     * within a level is left alone: two raising themselves on the same layout change would swap places and repaint
     * each time
     */
    static void keepAbove(QWidget *overlay, Level level = Level::Bars);
    /// \p wanted moved the least it takes to be clear of what is over the canvas beside \p overlay (the bars, the tool
    /// rail, the panels, the floating groups; a group only of those before it), where those are going; its corner stays
    /// within \p room
    static QRect clearOfOthers(const QWidget *overlay, const QRect &wanted, const QRect &room);

    /// Where the panels and bars are (places, groups, lanes, sizes, folds) as one value, so that each change of it is
    /// one step of the undo history: as it is now, and as of the last step
    static QString arrangementNow();
    static QString committedArrangement();
    /// An undo or redo of the arrangement: writes \p arrangement and arranges every window by it
    static void restoreArrangement(const QString &arrangement);
    /// Panels, bars and floating groups as a first start has them, one step to undo
    static void resetArrangement();

    bool isActive() const;
    /// Switches between the studio layout and Krita's classic dockers
    void setActive(bool active);

    /// Brings a restored window state back to the studio arrangement; never shows a hidden panel
    void normalize();

    void closeFlyout();

    /// Shows a pinned panel in the column and any other as a flyout
    void showPanel(QDockWidget *dock);
    /// Opens Settings at \p cardId; with \p toggle, closes them instead if they are open
    void openSettings(const QString &cardId = QString(), bool toggle = false);
    /// New image sizes as tiles in a popup under the top of the window; Custom there opens Krita's dialog
    void showNewImagePopup();
    /// Your artworks (the start page) over the images that are open, or back to them
    void showHome(bool show);

    bool eventFilter(QObject *watched, QEvent *event) override;

    /// Handles the window's native events for the custom title bar
    bool handleNativeEvent(void *message, void *result);
    /// Makes the maximized window cover its screen, or back; false when Qt's full screen should do it
    bool coverScreen(bool on);

private:
    void enter();
    void leave();
    /// Reads the arrangement from kritarc (see arrangementNow())
    void readArrangement();
    /// Arranges the panels and bars again as kritarc has them
    void reloadArrangement();
    /// Makes what was just arranged a step of the undo history, once the event doing it is done
    void commitArrangement();
    /// Creates the settings panel the first time it is needed
    void ensureSettings();
    /// Handles clicks and the wheel on the brush bar's preset button
    bool handlePresetChip(QEvent *event, QWidget *chip);

    void togglePanel(QDockWidget *dock, bool show);
    /// Names a panel's command, so it can have a shortcut
    void nameToggle(QDockWidget *dock);
    /// Lays the animation timeline along the canvas's bottom edge. Only placeTimeline() and showTimeline() show and hide it
    void enterTimeline(QDockWidget *dock);
    /// Shows or hides the timeline as the current image has it: open once animated, else as it was left there
    void placeTimeline();
    /// Opens or closes the timeline for the current image
    void showTimeline(bool show);
    /// Leaves it to the current image again: open if it is animated
    void forgetTimeline();
    void showFlyout(QDockWidget *dock, QWidget *anchor = nullptr);
    void toggleToolOptions();
    QMdiArea *mdiArea() const;
    bool isCaptionAt(const QPoint &pos) const;
    void adoptDocuments();
    void releaseDocuments();
    void updateDocumentButton();
    void positionFlyout();
    void setPinned(QDockWidget *dock, bool pinned);
    void savePinned();
    void arrangePinned();
    void restoreHeights();
    void saveHeights();
    /// Each lane's width in \p group, as saved (see KisStudioPanelColumn::laneWidths())
    QVector<int> readWidths(int group) const;
    void saveWidths(int group);
    QString widthKeyOf(int group) const;
    /// \p column dragged to \p placed (canvas area coordinates) and perhaps \p dropped there: whether it joins a
    /// group there, shown while dragged and done once dropped
    bool joinAt(KisStudioPanelColumn *column, bool dropped);
    /// Puts \p from's panels beside \p to (\p edge: which of its sides), or into \p lane at its top or bottom
    void joinGroups(KisStudioPanelColumn *from, KisStudioPanelColumn *to, Qt::Edge edge, int lane);
    /// The lanes of \p column from \p lane on, as a group of their own
    void separateLanes(KisStudioPanelColumn *column, int lane);
    /// Each lane's panels' ids, top to bottom
    QList<QStringList> lanesOf(const KisStudioPanelColumn *column) const;
    /// A group number no group has
    int freeGroup() const;
    /// Folds the panels of \p group, or unfolds them when all are folded
    void foldGroup(int group);
    /// Writes where \p group goes: the place of \p rect in \p area
    void writeGroupPlace(int group, const QRect &rect, QWidget *area);
    /// The column with the panel buttons
    KisStudioPanelColumn *panelColumn();
    /// The column of a group of pinned panels: 0 the one with the panel buttons, 1 across the canvas from it,
    /// then floating groups
    KisStudioPanelColumn *groupColumn(int group);
    /// A new group at \p place, or docked at that side: its number, with its place written
    int newPanelGroup(const QRect &place, bool docked = false);
    KisStudioPanelColumn *createColumn(int group, bool left);
    void setPanelsSide(bool left);
    /// Tucked away by tapping their grip: the pinned panels (but not their strip), the top bar
    void setPanelsTucked(bool tucked);
    void setTopBarTucked(bool tucked);
    /// Returns \p dock to the window's dock areas, hidden
    void parkPanel(QDockWidget *dock);
    /// Shows the column when it has panels and updates the canvas insets
    void updateColumns();
    /// Tells the canvas area what covers its edges and, if \p views, refits the views
    void updateCanvasInsets(bool views = true);
    /// Handles a panel dragged by its grip or rail button and dropped at \p globalPos; whether it joined another's tabs
    bool dropPanel(const QString &id, const QPoint &globalPos, bool fromRail);
    void showPanelCard(const QString &id, QWidget *anchor);
    /// Removes the panel from the rail and closes it
    void takeOffRail(const QString &id);
    /// Makes \p dock non-floating, even one that was never in a dock area
    void dockAway(QDockWidget *dock);
    /// Empties the flyout window and forgets the flyout, without parking it
    void releaseFlyout();
    /// Folds a pinned panel to its grip or unfolds it; closes a flyout
    void gripClicked(const QString &id);
    void applyFold(QDockWidget *dock, bool fold);

    void dockToggled(QDockWidget *dock, bool visible);

    /// The start page, canvas-only mode and "Show Dockers" off hide all panels
    bool arePanelsHidden() const;
    /// Only the start page and canvas-only mode hide the rail
    bool isRailHidden() const;
    bool isCanvasOnly() const;

    void createRail();
    void rebuildRailButtons();
    /// \p arranged: part of a gesture that arranges the panels, made one undo step with it
    void setRailPanels(const QStringList &panels, bool arranged = false);
    QIcon railIcon(QDockWidget *dock) const;
    void showRailContextMenu(const QPoint &pos);
    bool handleRailDrag(QObject *watched, QEvent *event);
    void createToolRail();
    void createTopBar();
    /// Shows only the toolbar entries that matter to the active tool
    void updateContextBar();
    /// Updates the tool chip: the brush's name for brush tools, otherwise the tool's
    void updateToolChip();
    /// In canvas-only mode, brings back the bars, tool rail and panels while the pointer is at their edge
    void peek(const QPoint &global);
    /// Puts the image name, Settings, Find and window buttons on the window pill
    void placeWindowButtons();
    /// A command shown the Studio's way: in sentence case, or hidden when only the classic layout has it
    void tidyCommand(QAction *action);
    /// Moves the tool and brush bars into the top pill and shows or hides the pills
    void adoptTopBars();
    /// Returns the brush bar to the window's top row
    void releaseTopBars();
    void syncRail();
    void fitRail();
    /// The Studio's start page in place of Krita's welcome page, or Krita's back
    void showStartPage(bool show);
    /// Places the window handle in the top-left corner and the top pill after it
    void placeWindowHandle();

    struct Private;
    const std::unique_ptr<Private> d;
};

#endif // KISSTUDIOLAYOUT_H
