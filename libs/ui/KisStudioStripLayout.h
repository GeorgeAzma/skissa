/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOSTRIPLAYOUT_H
#define KISSTUDIOSTRIPLAYOUT_H

#include <QLayout>
#include <QVariantAnimation>
#include <QVector>

/**
 * Lays a strip's items out from its shape: as thick as \c thickness, they fill line after line, each at its own size. One
 * item thick it is a column (or a row, lying flat), thicker a grid; an item as wide as the strip (a gap, a slider)
 * has a line of its own.
 */
class KisStudioStripLayout : public QLayout
{
public:
    KisStudioStripLayout();
    ~KisStudioStripLayout() override;

    /// Its lines run down a standing strip (across it), or along a lying one
    void setFlat(bool flat);
    void setThickness(int thickness);
    int thickness() const { return m_thickness; }

    void addItem(QLayoutItem *item) override;
    int count() const override;
    QLayoutItem *itemAt(int index) const override;
    QLayoutItem *takeAt(int index) override;
    QSize sizeHint() const override;
    QSize minimumSize() const override;
    void setGeometry(const QRect &rect) override;

    /// Makes room for something of \p size before item \p index, the strip as thick as \p thickness for it; the others
    /// glide aside. The places something is dropped at stay those of the strip closed
    void open(int index, const QSize &size, int thickness);
    void close();
    bool isOpen() const { return m_open >= 0; }
    /// The room made, in the strip's own coordinates
    QRect room() const;
    /// Item \p index is in the hand: the strip is laid out without it; -1 for none
    void setLifted(int index);
    /// How large it is closed, without what is in the hand
    QSize closedSize() const;

    /// Whether item \p index has a line of the strip to itself
    bool fillsLine(int index) const;
    /// The item something dropped at \p pos goes before, or count() for after the last
    int indexAt(const QPoint &pos) const;
    /// The bar, \p thickness thick, that shows a place before item \p index
    QRect markBefore(int index, int thickness) const;

private:
    struct Places {
        /// As if the strip stood, from its top left; null for one in the hand
        QVector<QRect> items;
        QRect room;
        int length {0};
    };
    Places places(int thickness, int open) const;
    QRect turned(const QRect &standing) const;
    int thicknessNow() const { return m_open >= 0 ? m_openThickness : m_thickness; }
    void step(qreal progress);

    QVector<QLayoutItem *> m_items;
    bool m_flat {false};
    int m_thickness {40};
    int m_open {-1};
    int m_openThickness {40};
    QSize m_openSize;
    int m_lifted {-1};
    /// The next layout glides to its places
    bool m_glides {false};
    /// Items came or went since the last layout: nothing to glide from
    bool m_fresh {true};
    QVariantAnimation m_glide;
    QVector<QPoint> m_from;
    QVector<QPoint> m_to;
};

#endif // KISSTUDIOSTRIPLAYOUT_H
