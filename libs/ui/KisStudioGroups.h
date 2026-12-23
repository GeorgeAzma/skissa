/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOGROUPS_H
#define KISSTUDIOGROUPS_H

#include <QObject>
#include <QPoint>
#include <QString>

#include <memory>

class KisMainWindow;
class KisStudioBarButtons;
class KisStudioItemCard;
class QDropEvent;
class QEvent;
class QWidget;

/**
 * The artist's own groups of items (tools, brushes, colors, switches, values) floating over the canvas. One is made by
 * dropping an item on the canvas with Alt held, or from an item's card; empty, it is gone. All of them are one arranged
 * setting, a JSON list, so each change is a step of the undo history. A panel is a group too: items dropped on it stand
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
    /// Floats what \p event drops at \p globalPos; with Alt or Ctrl held its strip keeps it too
    void drop(QDropEvent *event, const QPoint &globalPos);
    /// Adds "New group" to the card of the item \p key, which floats it beside \p strip as well
    static void addNewGroup(KisStudioItemCard *card, KisMainWindow *mainWindow, const QString &key, QWidget *strip);

    /// A group of \p key alone, its middle at \p globalPos
    void make(const QString &key, const QPoint &globalPos);
    /// Shown with the tool rail: not on the start page, nor with only the canvas
    void setShown(bool shown);

    /// The items at the foot of the panel \p panel; null while it has none. Its parent is whoever shows it
    KisStudioBarButtons *panelItems(const QString &panel);
    /// An item dropped on a panel, not on one of those already there
    void dropOnPanel(const QString &panel, QDropEvent *event);

    /// A group's place among the groups, on its widget
    static constexpr const char *orderProperty = "studioGroupOrder";
    /// Set while a group is in the hand: nothing makes way for it before it is let go, so it can be dropped on it
    static constexpr const char *heldProperty = "studioGroupHeld";

Q_SIGNALS:
    void panelItemsChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    class Overlay;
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
