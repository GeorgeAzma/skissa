/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOITEMSTRIP_H
#define KISSTUDIOITEMSTRIP_H

#include <QStringList>
#include <QWidget>

#include "KisStudioFind.h"

class QMimeData;
class KisStudioToolRail;

/**
 * The tools, commands and effects the artist put in a brush tag, as tiles over its brushes: a click runs one, a right
 * click opens its card, dragging moves it along or takes it out. Anything Find knows can be dropped in; nothing is
 * there until then.
 */
class KisStudioItemStrip : public QWidget
{
    Q_OBJECT
public:
    explicit KisStudioItemStrip(QWidget *parent);

    /// The tag whose items show (the tag of all: every tag's); empty: none
    void setTag(const QString &url);
    /// Looks again for items whose command wasn't there yet
    void complete();
    /// Shows only what matches a search
    void setSearch(const QString &text);

    /// Whether \p mime carries something that can be an item here
    bool takes(const QMimeData *mime);
    /// What a drop at \p globalPos would give, shown in its place
    void dragOver(const QMimeData *mime, const QPoint &globalPos);
    void endDrag();
    /// The drag left: what it would give goes, unless it comes back at once
    void leaveDrag();
    void drop(const QMimeData *mime, const QPoint &globalPos);
    /// Whether one of its own tiles is being dragged
    bool isDragging() const { return !m_dragging.isEmpty(); }

    /// Whether there is anything to show
    bool wanted() const;
    int heightForWidth(int width) const override;

Q_SIGNALS:
    /// It needs more room, or less
    void resized();

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    KisMainWindow *mainWindow() const;
    KisStudioFind *find() const;
    /// Resolves the tag's items again
    void refresh();
    /// The tiles as they show: with what is dragged in its place, without the tile dragged out
    QVector<KisStudioFind::Item> shown() const;
    QRect tileRect(int index, int width) const;
    int tileAt(const QPoint &pos) const;
    int columns(int width) const;
    bool isOn(const KisStudioFind::Item &item) const;
    void startDrag(int index);
    void showCard(int index);
    void remove(const QString &key);
    /// The place among the items a drop at \p pos goes to
    int dropIndex(const QPoint &pos) const;

    QString m_tag;
    QString m_search;
    QVector<KisStudioFind::Item> m_items;
    int m_hovered {-1};
    int m_pressed {-1};
    QPoint m_pressPos;
    /// The key of the tile being dragged
    QString m_dragging;
    /// What is dragged over it, and where it would go; -1: not over it
    KisStudioFind::Item m_incoming;
    int m_incomingAt {-1};
    int m_dragSteps {0};
};

#endif // KISSTUDIOITEMSTRIP_H
