/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOTOOLRAIL_H
#define KISSTUDIOTOOLRAIL_H

#include <QAction>
#include <QIcon>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QVector>

#include <functional>
#include <memory>

class KisMainWindow;
class KoCanvasController;
class KoToolFactoryBase;
class KisStudioItemButton;
class KisStudioItemCard;

/**
 * Knows the tools, for every group and bar that shows them: tool slots, each remembering the variant used last,
 * pinned brushes and colors. It gives their buttons their look and lights those in use, runs them and shows their
 * cards; what a group holds and where it stands is KisStudioGroups's.
 */
class KisStudioToolRail : public QObject
{
    Q_OBJECT
public:
    explicit KisStudioToolRail(KisMainWindow *mainWindow, QObject *parent = nullptr);
    ~KisStudioToolRail() override;

    /// A tool's button, square: its usual side, and how small and large one can be made
    static constexpr int side = 40;
    static constexpr int leastSide = 24;
    static constexpr int mostSide = 96;
    /// A strip this many tools wide has room for a value as a slider
    static constexpr int sliderColumns = 3;
    /// A color of a palette: a small drop, two in the width of a tool \p side wide
    static void makeSmallDrop(KisStudioItemButton *button, int side = KisStudioToolRail::side);

    /// The brush's button
    static QString brushItem();
    /// \p key as saved by an earlier version, where Blend and Erase had buttons beside the brush: the brush's
    static QString slotNow(const QString &key);
    /// The same where a key is a command of its own (a ring's place): Erase is the eraser switch
    static QString keyNow(const QString &key);
    /// What the tools group holds at first
    static QStringList defaultItems();
    /// What the tool rail held, before it was a group
    static QStringList itemsBeforeGroups();
    /// \p items as saved by an older version: the tools it came with, never changed, are those of now
    static QStringList untouchedNow(const QStringList &items);
    /// \p items with Line after Shape, which held it before it had a button of its own
    static QStringList withLine(QStringList items);
    /// Adds the colors item \p key can have to its card; \p anchor is its button
    void addTintRow(KisStudioItemCard *card, const QString &key, QWidget *anchor);
    /// The number keys, for the first nine buttons of the tools group
    QVector<QPointer<QAction>> numberKeys() const;

    /// What adding \p key puts in a group: a slot's first tool is the slot, any other tool a button of its own
    QString itemOf(const QString &key);
    /// Appends the item with Find key \p key to the tools group, unless it is already there
    void addItem(const QString &key);
    bool hasItem(const QString &key) const;
    void removeItem(const QString &key);
    struct SlotEntry {
        QString id;
        QString title;
        QIcon icon;
    };
    /// The tool slots this build has, for Find
    QVector<SlotEntry> slotEntries() const;
    /// Picks the slot's tool, on the strip or not
    void pickSlot(const QString &slotId);
    /// Whether \p key ("slot:…", "tool:…") is the tool in use, in a strip or not
    bool isInUse(const QString &key) const;
    /// Looks at the tools again, whose buttons are made again
    void refresh();

    /// "Rectangular Selection Tool" -> "Rectangular Selection"
    static QString toolName(KoToolFactoryBase *factory);
    /// Whether \p controller belongs to this window's active view; tool signals are global
    static bool isOwnController(KisMainWindow *mainWindow, KoCanvasController *controller);

    /// Whether \p key is a tool, brush, shape, color, pattern or gradient, whose buttons are dressed here in every strip
    static bool isTool(const QString &key);
    /// Whether Push is in use: Krita's transform tool in its liquify mode
    bool pushing() const;

    /// Gives \p button the look and state of item \p key, a picture of its own at \p pictureSide; false when it isn't there (yet)
    bool dress(KisStudioItemButton *button, const QString &key, int pictureSide);
    /// Lights \p button while \p key is in use
    void light(KisStudioItemButton *button, const QString &key);
    /// A click on \p button, which holds \p key; what it opens goes to its \p edge
    void runItem(const QString &key, KisStudioItemButton *button, Qt::Edge edge);
    /// What an item's card does to the strip it is in
    struct Place {
        /// Another item in the place of one; false when that one isn't there anymore
        std::function<bool(const QString &from, const QString &to)> become;
        std::function<void(const QString &key)> remove;
        /// Commands of the strip's own
        std::function<void(KisStudioItemCard *card)> extra;
    };
    void showItemCard(const QString &key, QWidget *anchor, const Place &place);
    /// The buttons on the bars came or went
    void barsChanged();

Q_SIGNALS:
    /// Another tool, brush or eraser is in use (see isInUse())
    void toolInUseChanged();
    /// The buttons are to be made again: a slot's tools were hidden or shown
    void looksChanged();

private Q_SLOTS:
    void updateActiveSlot();

private:
    /// Opens a color picker beside \p anchor that gives item \p key its color
    void pickTint(const QString &key, QWidget *anchor, const QColor &now);
    void activateSlot(const QString &slotId);
    void activateTool(const QString &slotId, const QString &toolId);
    void rememberPreset();
    void loadPresetForSlot(const QString &slotId);
    /// Into or out of erasing: the eraser and the brush slot each have their brush (the same one at first), and the
    /// eraser always erases, whatever its brush says (Krita keeps erasing in the brush itself)
    void setErasing(bool on);
    /// Paints with the brush pinned as \p key (Find's key for it)
    void activatePin(const QString &key);

    struct Private;
    const std::unique_ptr<Private> d;
};

#endif // KISSTUDIOTOOLRAIL_H
