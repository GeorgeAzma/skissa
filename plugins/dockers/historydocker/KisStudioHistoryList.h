/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOHISTORYLIST_H
#define KISSTUDIOHISTORYLIST_H

#include <QBasicTimer>
#include <QCache>
#include <QListView>
#include <QPixmap>
#include <QVariantAnimation>

class KisStudioHistoryModel;

/**
 * How the image got here, a picture of what changed for each step. Pressing a row goes to that moment, and sliding
 * along the rows goes through time with the image following.
 */
class KisStudioHistoryList : public QListView
{
    Q_OBJECT
public:
    explicit KisStudioHistoryList(QWidget *parent = nullptr);

    KisStudioHistoryModel *steps() const;

    int rowHeight() const;
    /// A row's picture, quieter for a step undone
    void paintPicture(QPainter *painter, const QRect &rect, const QModelIndex &index);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    /// Ctrl+wheel makes the pictures larger or smaller, as in the layer panel
    void wheelEvent(QWheelEvent *event) override;
    void timerEvent(QTimerEvent *event) override;
    void scrollContentsBy(int dx, int dy) override;

private:
    void follow(bool added);
    void rest(bool reveal = true);
    void slideTo(int y);
    void setHovered(int row);
    int rowAt(int y) const;
    /// Where the list is, or is on its way to
    int scrolledTo() const;
    qreal lightTop() const;
    void moveLight(qreal top, bool glide);
    void scrollTo(int value, bool glide);
    void paintNames(QPainter &painter, const QRect &area, bool lit);

    KisStudioHistoryModel *m_model {nullptr};
    int m_pictureSize {35};
    QCache<QString, QPixmap> m_shown;

    /// The light on the current row: where it is going, in the list, and how far from there it still is
    qreal m_lightTarget {0};
    qreal m_lightBehind {0};
    QVariantAnimation m_gliding;
    QVariantAnimation m_scrolling;
    /// At the newest step: the list stays there as it grows, until scrolled away
    bool m_atNewest {true};

    bool m_sliding {false};
    qreal m_grip {0}; ///< from the pointer to the light's top while sliding
    int m_pointerY {0};
    QBasicTimer m_edgeScroll;
    int m_hovered {-1};
};

#endif // KISSTUDIOHISTORYLIST_H
