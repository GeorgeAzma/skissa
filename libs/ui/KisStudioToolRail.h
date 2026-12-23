/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOTOOLRAIL_H
#define KISSTUDIOTOOLRAIL_H

#include <QIcon>
#include <QWidget>

#include <functional>
#include <memory>

class KisMainWindow;
class KoCanvasController;
class KoToolFactoryBase;
class KisStudioItemButton;
class KisStudioItemCard;

/**
 * The tool rail: tool slots grouped by task, each remembering the variant used
 * last, plus anything from Find dragged onto it or added with its "+". Click
 * between two buttons to add a gap and click a gap to name it. Drag a button
 * along the rail to move it, or off it to remove it. A long press or right
 * click shows the button's card (shortcut, variants).
 */
class KisStudioToolRail : public QWidget
{
    Q_OBJECT
public:
    explicit KisStudioToolRail(KisMainWindow *mainWindow, QWidget *parent = nullptr);
    ~KisStudioToolRail() override;

    /// Adds a widget below the tools, e.g. the color chip
    void addBottomWidget(QWidget *widget);
    /// Its tools in a row, lying along the top or bottom of the canvas, or in a column
    void setFlat(bool flat);
    bool isFlat() const;
    /// How many tools side by side: one is a strip, more a grid
    void setColumns(int columns);
    int columns() const;
    /// Folds the tools into more columns than set while the rail, \p height tall as it is, has only \p room for its height
    void fitTo(int room, const std::function<int()> &height);
    /// The columns that fit a rail this thick
    int columnsFor(int thickness) const;
    /// How large its tools are
    int toolSide() const;
    void setToolSide(int side);
    static constexpr int mostColumns = 6;
    /// A tool's button, square: its usual side, and how small and large one can be made
    static constexpr int side = 40;
    static constexpr int leastSide = 24;
    static constexpr int mostSide = 96;
    /// A strip this many tools wide has room for a value as a slider
    static constexpr int sliderColumns = 3;
    /// A color of a palette: a small drop, two in the width of a tool \p side wide
    static void makeSmallDrop(KisStudioItemButton *button, int side = KisStudioToolRail::side);

    /// Appends the item with Find key \p key, unless it is already on the rail
    void addItem(const QString &key);
    bool hasItem(const QString &key) const;
    void removeItem(const QString &key);
    /// Puts a slot's tool back within reach: its slot if that was taken off, the variant if it was hidden
    void bringBack(const QString &toolId);
    struct SlotEntry {
        QString id;
        QString title;
        QIcon icon;
    };
    /// The tool slots this build has, for Find
    QVector<SlotEntry> slotEntries() const;
    /// Picks the slot's tool, putting the slot back on the rail if it was taken off
    void pickSlot(const QString &slotId);
    /// Whether \p key ("slot:…", "tool:…") is the tool in use, on the rail or not
    bool isInUse(const QString &key) const;
    /// Rebuilds the buttons, e.g. once the commands they represent exist
    void refresh();
    /// Whether an item had no command yet when the buttons were last built
    bool hasMissingItems() const;

    /// "Rectangular Selection Tool" -> "Rectangular Selection"
    static QString toolName(KoToolFactoryBase *factory);
    /// Whether \p controller belongs to this window's active view; tool signals are global
    static bool isOwnController(KisMainWindow *mainWindow, KoCanvasController *controller);

    /// Whether \p key is a tool, brush, shape, color, pattern or gradient, whose buttons the rail keeps in every strip
    static bool isTool(const QString &key);

    /// Marks where something held at \p pos would go
    void showDropMark(const QPoint &pos);
    void hideDropMark();
    /// Takes in \p items (a group's) at \p pos
    void takeIn(const QStringList &items, const QPoint &pos);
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

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    void enterEvent(QEnterEvent *event) override;
#else
    void enterEvent(QEvent *event) override;
#endif
    void leaveEvent(QEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void rebuild();
    /// Shows the tools in \p columns
    void fold(int columns);
    /// Opens a color picker beside \p anchor that gives item \p key its color
    void pickTint(const QString &key, QWidget *anchor, const QColor &now);
    /// The item whose button's middle is at \p pos, a color dropped there colors it; -1 for none
    int tintTargetAt(const QPoint &pos) const;
    /// A rebuild for a new theme is on its way
    bool m_rebuildingForTheme {false};
    void updatePlus();
    int gapAt(const QPoint &pos) const;
    /// A gap before the item at \p index
    void insertGap(int index);
    void clearGap();
    /// Takes its new size at once (Qt shows new buttons only later): the rail being dragged places itself by it
    void takeSize();
    void showIndicator(int itemIndex, int thickness);
    void startDrag(int index, const QPixmap &pixmap);
    void setItems(const QStringList &items);
    int dropIndex(const QPoint &pos) const;
    /// \p touch: opened by a long press, so it offers what a pointer does by holding between items
    void showCard(int index, bool touch = false);
    void showRestoreCard(const QPoint &globalPos);
    /// The \p n th button from the top (or left), as a click on it unless it is in use
    void pickButton(int n);

    void activateSlot(const QString &slotId);
    void activateTool(const QString &slotId, const QString &toolId);
    void updateActiveSlot();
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
