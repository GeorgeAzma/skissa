/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOGROUPS_H
#define KISSTUDIOGROUPS_H

#include <QObject>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <memory>

class KisMainWindow;
class KisStudioBarButtons;
class KisStudioItemCard;
class QDropEvent;
class QMimeData;
class QEvent;
class QWidget;

/**
 * The artist's own groups of items (tools, brushes, colors, switches, values) floating over the canvas. One is made by
 * dropping an item on the canvas, or from an item's card;
 * what is let go on a group or close by joins it. Empty, it is gone. All of them are one arranged
 * setting, a JSON list, so each change is a step of the undo history. The first is the tools: a group in a glass box, which
 * the panels and the other groups keep off, as any group can be. A panel is a group too: items dropped on it stand
 * at its foot and go where it goes (another setting, by the panel's name).
 */
class KisStudioGroups : public QObject
{
    Q_OBJECT
public:
    KisStudioGroups(KisMainWindow *mainWindow, QObject *parent);
    ~KisStudioGroups() override;

    /// The groups of \p mainWindow, or null before its layout is made
    static KisStudioGroups *of(KisMainWindow *mainWindow);
    /// Whether \p event over the canvas makes a group: it carries an item that does nothing to the picture, or any with Alt held
    static bool takes(const QDropEvent *event);
    /// The group at \p globalPos, or close by, makes room for the item \p mime carries; false when there is none
    bool hold(const QPoint &globalPos, const QMimeData *mime);
    /// What was held went on, or was let go
    void letGo();
    /// Puts what \p event drops in the group at \p globalPos or close by, or else floats it at \p globalPos; with Alt or Ctrl held its strip keeps it too
    void drop(QDropEvent *event, const QPoint &globalPos);
    /// Adds "New group" to the card of the item \p key, which floats it beside \p strip as well
    static void addNewGroup(KisStudioItemCard *card, KisMainWindow *mainWindow, const QString &key, QWidget *strip);

    /// A group of \p key alone, its middle at \p globalPos
    void make(const QString &key, const QPoint &globalPos);
    /// Not on the start page, nor with only the canvas
    void setShown(bool shown);
    bool isShown() const;

    /// The group of tools: the first that holds a tool slot, else the first in a box
    KisStudioBarButtons *toolButtons() const;
    QStringList tools() const;
    /// Makes that group when there is none
    void setTools(const QStringList &items);
    /// The same in the settings, for whoever has no window
    static QStringList savedTools();
    static void saveTools(const QStringList &items);

    /// The groups in a box that go with the tool in hand, shown or not
    QList<QWidget *> boxes() const;
    /// Where the boxes shown over \p canvasArea are going to be
    static QVector<QRect> boxRects(const QWidget *canvasArea);
    /// The edge of the canvas a box stands at, which brings it back when only the canvas shows
    static Qt::Edge edgeOf(const QWidget *box);
    /// Whether \p box is shown for a while over a bare canvas, which another tool doesn't end
    std::function<bool(QWidget *box)> isPeeking;
    /// Whether \p widget is in a group
    static bool holds(const QWidget *widget);
    /// Makes the buttons whose commands exist by now
    void showMissing();

    /// The items at the foot of the panel \p panel; null while it has none. Its parent is whoever shows it
    KisStudioBarButtons *panelItems(const QString &panel);
    /// An item dropped on a panel, not on one of those already there
    void dropOnPanel(const QString &panel, QDropEvent *event);

    /// A group's place among the groups, on its widget
    static constexpr const char *orderProperty = "studioGroupOrder";
    /// Set while a group is in the hand: nothing makes way for it before it is let go, so it can be dropped on it
    static constexpr const char *heldProperty = "studioGroupHeld";
    /// Set on a group in a box
    static constexpr const char *boxProperty = "studioGroupBox";

Q_SIGNALS:
    void panelItemsChanged();
    /// A box moved, came or went; \p done: let go, so what keeps off it makes way
    void boxesMoved(bool done);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    class Overlay;
    /// Brings groups from before the tools and the view were groups, once
    void carryOver();
    Overlay *toolsGroup() const;
    QList<Overlay *> overlays() const;
    void updateReach(bool done);
    /// Makes the overlays what the setting says
    void sync();
    void save();
    /// Which of them show with the tool in hand
    void updateVisible();
    void placeAll();
    /// Reads the panels' items again
    void syncPanels();
    void setPanelItems(const QString &panel, const QStringList &items);
    void remove(Overlay *overlay);

    struct Private;
    const std::unique_ptr<Private> d;
};

#endif // KISSTUDIOGROUPS_H
