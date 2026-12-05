/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOCHIPS_H
#define KISSTUDIOCHIPS_H

#include <QVector>
#include <QWidget>

#include <functional>

#include "kritaui_export.h"

class QPainter;

/**
 * A row of small choices drawn as chips, wrapping onto more rows when they don't fit.
 * As tabs, they share the row's width equally.
 */
class KRITAUI_EXPORT KisStudioChips : public QWidget
{
    Q_OBJECT
public:
    struct Chip {
        QString text;
        QString toolTip;
        /// Drawn instead of the text (a tip shape, a pattern); on a tile with text, the text is written under it
        std::function<void(QPainter &, const QRectF &)> picture;
        /// Lit, as a choice that is on
        bool on {false};
        /// A dot before the text: in use
        bool dot {false};
        /// Shown faded and not pressable; its tooltip says why
        bool disabled {false};
        /// Names the picture (its image's QImage::cacheKey()): chips set again unchanged, these keys too, aren't
        /// repainted, as a drag sets them at every step; 0: unknown, always repainted
        qint64 pictureKey {0};
    };

    explicit KisStudioChips(QWidget *parent = nullptr);

    void setChips(const QVector<Chip> &chips);
    /// Shares the width equally in one row
    void setTabs(bool tabs);
    /// Square chips of this side holding pictures; 0: sized to their text
    void setTileSize(int side);
    /// Tiles of this height, \p columns to a row sharing its width
    void setTileColumns(int columns, int height);
    /// Each chip a row as wide as the widget, with a switch showing whether it is on: switches among value rows
    void setSwitches(bool switches);
    /// The chip outlined as the one being edited; -1: none
    void setCurrent(int index);
    /// The chip at \p pos, or -1
    int chipAt(const QPoint &pos) const { return at(pos); }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int width) const override;

Q_SIGNALS:
    void clicked(int index);
    /// A right click on a chip: reset what it stands for
    void rightClicked(int index);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    bool event(QEvent *event) override;

private:
    QVector<QRectF> layoutFor(int width) const;
    int at(const QPoint &pos) const;
    /// The chip at \p pos that can be pressed; -1: none or a disabled one
    int live(const QPoint &pos) const;
    int chipHeight() const;

    QVector<Chip> m_chips;
    bool m_switches {false};
    bool m_tabs {false};
    int m_tile {0};
    /// The chip under a press, drawn darker until the release
    int m_pressed {-1};
    int m_columns {0};
    int m_current {-1};
    int m_hovered {-1};
};

#endif // KISSTUDIOCHIPS_H
