/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOSTRIPLAYOUT_H
#define KISSTUDIOSTRIPLAYOUT_H

#include <QLayout>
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

    /// Whether item \p index has a line of the strip to itself
    bool fillsLine(int index) const;
    /// The item something dropped at \p pos goes before, or count() for after the last
    int indexAt(const QPoint &pos) const;
    /// The bar, \p thickness thick, that shows a place before item \p index
    QRect markBefore(int index, int thickness) const;

private:
    /// The items' places as if the strip stood, from its top left; \p length: how long it comes out
    QVector<QRect> places(int *length) const;

    QVector<QLayoutItem *> m_items;
    bool m_flat {false};
    int m_thickness {40};
};

#endif // KISSTUDIOSTRIPLAYOUT_H
