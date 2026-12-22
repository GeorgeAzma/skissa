/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISBRUSHLISTARRANGER_H
#define KISBRUSHLISTARRANGER_H

#include <QObject>
#include <QPointer>
#include <QSet>

#include <KisTag.h>

class KisResourceItemChooser;
class KisTagChooserWidget;
class KisStudioChips;
class KisStudioItemStrip;
class QLabel;
class QDropEvent;
class QToolButton;
class QModelIndex;
class QWidget;

/**
 * What the brush list does beyond picking: brushes dragged into an order within their tag (as pictures or strokes),
 * brushes added to the tag shown (all of them listed, a click putting one in or taking it out), and brush files
 * dropped on it or chosen from its menu imported, into the tag shown.
 */
class KisBrushListArranger : public QObject
{
    Q_OBJECT
public:
    KisBrushListArranger(KisResourceItemChooser *chooser, QObject *parent);

    /// While adding: 1 for a brush in the tag, 0 for one that isn't; -1 otherwise
    int markOf(const QModelIndex &index) const;

    bool isAdding() const { return !m_adding.isNull(); }
    void startAdding();
    void stopAdding();
    void importFiles(const QStringList &files);
    void chooseFilesToImport();

    /// A brush saved as a new one from \p original: in the original's tags and the tag a list shows, right after it
    static void placeCopy(int original, const QString &originalFile, int copy, const QString &copyFile);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// The tag shown, if it is one of the user's
    KisTagSP userTag() const;
    /// The tag shown, if its brushes keep an order: the user's, or All
    KisTagSP orderedTag() const;
    void toggle(const QModelIndex &index);
    /// The + as a ✓ and Import beside it while adding
    void showAdding(bool adding);
    /// While adding: where the brushes listed come from (recent, another tag, all), as chips over the list
    void showSources(bool shown);
    void pickSource(int index);
    /// Lists the hidden brushes instead of the others
    void showHidden(bool shown);
    /// What sits over the brushes, the sources or the tag's tools, in the room the list keeps for it
    void placeHeader();
    /// The tag shown, for its tools
    void showItems();
    /// The list's search (Krita's tag filter widget)
    QWidget *searchField() const;
    /// The row a drop at \p pos goes before; the line showing it
    int dropRowAt(const QPoint &pos) const;
    void showDropLine(const QPoint &pos);
    void hideDropLine();
    /// The brush in file \p moved goes where a drop at \p pos in the list shows
    void moveBrush(const QString &moved, const QPoint &pos);
    /// A brush brought from elsewhere (Find, the rail, another list): into the tag shown, where it was dropped
    bool dropBrush(const QString &name, const QPoint &pos);
    void showMenu(const QPoint &globalPos);
    /// Several tags, a kind or the hidden brushes chosen: what the list shows, by usefulness
    void showCombination(const QStringList &included, const QStringList &excluded);
    /// One tag chosen again: the list as the tag has it
    void endCombination();
    /// The brushes a press on \p index carries: the marked ones when it is one of them
    QVector<int> carried(const QModelIndex &index) const;
    /// Puts the brushes \p ids in the tag \p url ("skissa:hidden" hides them)
    void tagBrushes(const QString &url, const QVector<int> &ids);
    /// While a brush is dragged, the user's tags over the list to drop it on
    void showDropTags(bool shown);
    /// A picture of the row \p index under the pointer, held where it was pressed (\p pressPos, in the list)
    void showGhost(const QModelIndex &index, const QPoint &pressPos);
    void moveGhost(const QPoint &globalPos);

    KisResourceItemChooser *m_chooser;
    QPointer<KisTagChooserWidget> m_tags;
    /// The tag brushes are being added to, and the ids of those in it
    KisTagSP m_adding;
    QSet<int> m_members;
    QToolButton *m_import {nullptr};
    KisStudioChips *m_sources {nullptr};
    /// The tools and commands in the tag shown
    KisStudioItemStrip *m_items {nullptr};
    /// Each chip's tag; Recent is the first chip when there are recent brushes, All the last (no tag)
    QVector<KisTagSP> m_sourceTags;
    bool m_hasRecent {false};
    int m_headerRoom {0};
    /// The chip of hidden brushes (Krita's inactive ones), last when there are any; -1 without
    int m_hiddenChip {-1};
    bool m_showingHidden {false};
    QWidget *m_dropLine {nullptr};
    /// The brush pressed: while adding, the click toggles it on release
    int m_pressedRow {-1};
    QPoint m_pressPos;
    /// A brush is being dragged to another place in its tag
    bool m_reordering {false};
    /// Several tags or a kind are shown; hidden brushes then show faded
    bool m_combined {false};
    /// The brushes marked with Ctrl or Shift, by name, and where Shift marks from
    QStringList m_marked;
    int m_markFrom {-1};
    /// Pressed with Ctrl or Shift: the press marked, the release does nothing
    bool m_marking {false};
    /// A brush carried over the list: the tags to drop it on, and each chip's tag url
    bool m_carrying {false};
    /// The bar the tags to drop on sit in, over the list's top
    QWidget *m_dropBar {nullptr};
    KisStudioChips *m_dropTags {nullptr};
    /// A picture of what is carried, under the pointer
    QPointer<QLabel> m_ghost;
    /// Where the pointer holds the picture
    QPoint m_ghostGrab;
    QStringList m_dropUrls;
};

#endif // KISBRUSHLISTARRANGER_H
