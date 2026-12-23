/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOBARBUTTONS_H
#define KISSTUDIOBARBUTTONS_H

#include <QPointer>
#include <QWidget>

#include <functional>
#include <memory>

class KisMainWindow;
class QMimeData;
class KisStudioItemCard;

/**
 * The top bar's switches and commands (symmetry, shapes, the brush editor, eraser mode…), arranged like the
 * tool rail: drag one to move it, drag it onto the canvas for a group of its own, right-click it for its card, right-click
 * between them to bring one back or add any command Find knows.
 */
class KisStudioBarButtons : public QWidget
{
    Q_OBJECT
public:
    /// Where the buttons are: the top bar, or a group floating over the canvas or at the foot of a panel (KisStudioGroups)
    enum Place { TopBar, Floating };

    explicit KisStudioBarButtons(KisMainWindow *mainWindow, QWidget *parent = nullptr, Place place = TopBar);
    ~KisStudioBarButtons() override;

    /// Shows the buttons that apply to the active tool (the brush's own only with the tools that use it)
    void updateForTool();
    /// Shows the button that puts the brush back once there is something to put back
    void followBrush();
    QStringList items() const;
    void setItems(const QStringList &items);
    /// Keeps what a floating group holds, which has no setting of its own
    std::function<void(const QStringList &items)> store;
    /// What a floating group shows: \p items, \p columns tools side by side, each \p side wide (0: as they are)
    void show(const QStringList &items, int columns, int side = 0);
    using QWidget::show;
    /// As many tools side by side as fit in \p width; returns how tall that comes out
    int fitWidth(int width);
    int columns() const;
    /// Its lines run along a group that lies flat, not across one that stands
    void setFlat(bool flat);
    /// The number keys pick its buttons in order: it is the tools group
    void setNumbered(bool numbered);
    /// The \p n th button, as a click on it unless it is in use
    void pick(int n);
    /// Makes the buttons again when some had no command yet; whether it did
    bool showMissing();

    /// Whether \p tool paints with the brush
    static bool paintsWithBrush(const QString &tool);

    /// The bar of \p mainWindow
    static KisStudioBarButtons *of(KisMainWindow *mainWindow);
    /// Whether \p key is on the bar of \p mainWindow
    static bool has(KisMainWindow *mainWindow, const QString &key);
    /// The items of every bar of \p mainWindow
    static QStringList shown(KisMainWindow *mainWindow);
    /// Puts \p key at the end of the bar, or takes it off
    static void toggle(KisMainWindow *mainWindow, const QString &key);
    /// Drags \p key from \p source, to be dropped on a bar (or the Controls panel); returns what the drop did
    static Qt::DropAction dragItem(const QString &key, QWidget *source);

    /// \p widget first among the buttons, not one of them (the brush tool's snap to guides, shown while there are
    /// guides); its owner deletes it, null takes it away
    void setLeading(QWidget *widget);

    /// A group's items stand \p columns side by side from its next change of items on
    void setColumns(int columns);
    /// Makes room in a group for \p key before the item at \p index, \p columns side by side; the others glide aside
    void open(int index, int columns, const QString &key);
    void close();
    /// The room made, in its own coordinates
    QRect room() const;
    /// How large a group is with no room made, and how many items stand in it, without the one in the hand
    QSize closedSize() const;
    int standing() const;
    /// The item something let go at \p pos goes before
    int dropIndex(const QPoint &pos) const;
    /// Whether any of its items is as wide as the group (a slider, a gap)
    bool hasWide() const;
    /// Whether \p key can have a button here
    bool takes(const QString &key) const;
    /// Whether what \p mime carries colors the button at \p pos, and coloring it
    bool colors(const QMimeData *mime, const QPoint &pos) const;
    void color(const QMimeData *mime, const QPoint &pos);

    /// Marks where something held at \p pos would go
    void showDropMark(const QPoint &pos);
    void hideDropMark();
    /// Takes in \p items (another group's) at \p pos
    void takeIn(const QStringList &items, const QPoint &pos);

    /// The card to bring buttons back or add any command, at \p globalPos, with \p extra commands of the place's own
    void showRestoreCard(const QPoint &globalPos, const QList<std::function<void(KisStudioItemCard *)>> &extra = {});

Q_SIGNALS:
    void sigItemsChanged();
    /// Its buttons were made again, maybe of another size
    void remade();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void rebuild();
    /// \p paint: what it is over the picture, if it colors that
    void startDrag(int index, QWidget *source, const QColor &paint = QColor());
    /// The item at \p index is in the hand: its place stands empty
    void lift(int index);
    /// \p touch: opened by a long press, so it offers what a pointer does by holding between items
    void showCard(int index, bool touch = false);
    /// The item after the space between two lines at \p pos, where a press held adds a gap; -1 for none
    int gapAt(const QPoint &pos) const;
    void insertGap(int index);
    void clearGap();
    /// The button whose middle is at \p pos, as its item's index: a color dropped there colors it; -1 for none
    int tintTargetAt(const QPoint &pos) const;
    /// Remakes the buttons and tells whoever shows what is on the bar
    void changed();
    /// Lights the tools, brushes and symmetry in use
    void showInUse();

    struct Private;
    const std::unique_ptr<Private> d;
};

#endif // KISSTUDIOBARBUTTONS_H
