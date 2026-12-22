/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioStripLayout.h"

#include <QWidget>

KisStudioStripLayout::KisStudioStripLayout()
{
    setContentsMargins(0, 0, 0, 0);
}

KisStudioStripLayout::~KisStudioStripLayout()
{
    qDeleteAll(m_items);
}

void KisStudioStripLayout::setFlat(bool flat)
{
    m_flat = flat;
    invalidate();
}

void KisStudioStripLayout::setThickness(int thickness)
{
    m_thickness = thickness;
    invalidate();
}

void KisStudioStripLayout::addItem(QLayoutItem *item)
{
    m_items << item;
    invalidate();
}

int KisStudioStripLayout::count() const
{
    return m_items.size();
}

QLayoutItem *KisStudioStripLayout::itemAt(int index) const
{
    return m_items.value(index);
}

QLayoutItem *KisStudioStripLayout::takeAt(int index)
{
    if (index < 0 || index >= m_items.size()) return nullptr;
    QLayoutItem *item = m_items.takeAt(index);
    invalidate();
    return item;
}

QVector<QRect> KisStudioStripLayout::places(int *length) const
{
    QVector<QRect> places;
    int across = 0;
    int line = 0;
    int longest = 0;
    int start = 0;
    // a line of smaller things in the middle of its line's length
    auto finish = [&]() {
        for (int i = start; i < places.size(); i++) places[i].translate(0, (longest - places[i].height()) / 2);
        start = places.size();
    };
    for (QLayoutItem *item : m_items) {
        // sizes the strip gave its widgets, shown yet or not
        const QWidget *widget = item->widget();
        const QSize own = widget ? widget->minimumSize() : item->sizeHint();
        const QSize size = m_flat ? own.transposed() : own;
        if (across > 0 && across + size.width() > m_thickness) {
            finish();
            line += longest + spacing();
            across = 0;
            longest = 0;
        }
        places << QRect(QPoint(across, line), size);
        across += size.width() + spacing();
        longest = qMax(longest, size.height());
    }
    finish();
    if (length) *length = line + longest;
    return places;
}

QSize KisStudioStripLayout::sizeHint() const
{
    int length = 0;
    places(&length);
    return m_flat ? QSize(length, m_thickness) : QSize(m_thickness, length);
}

QSize KisStudioStripLayout::minimumSize() const
{
    return sizeHint();
}

void KisStudioStripLayout::setGeometry(const QRect &rect)
{
    QLayout::setGeometry(rect);
    const QVector<QRect> all = places(nullptr);
    for (int i = 0; i < m_items.size(); i++) {
        const QRect r = m_flat ? QRect(all[i].y(), all[i].x(), all[i].height(), all[i].width()) : all[i];
        m_items[i]->setGeometry(r.translated(rect.topLeft()));
    }
}
