/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioStripLayout.h"

#include <QWidget>

#include <KisModernStyle.h>

KisStudioStripLayout::KisStudioStripLayout()
{
    setContentsMargins(0, 0, 0, 0);
    m_glide.setStartValue(0.0);
    m_glide.setEndValue(1.0);
    m_glide.setDuration(KisModernStyle::changeDuration);
    m_glide.setEasingCurve(KisModernStyle::motionCurve());
    QObject::connect(&m_glide, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) { step(value.toReal()); });
}

KisStudioStripLayout::~KisStudioStripLayout()
{
    qDeleteAll(m_items);
}

void KisStudioStripLayout::setThickness(int thickness)
{
    m_thickness = thickness;
    invalidate();
}

void KisStudioStripLayout::addItem(QLayoutItem *item)
{
    m_glide.stop();
    m_fresh = true;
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
    m_glide.stop();
    m_open = m_lifted = -1;
    m_fresh = true;
    QLayoutItem *item = m_items.takeAt(index);
    invalidate();
    return item;
}

KisStudioStripLayout::Places KisStudioStripLayout::places(int thickness, int open) const
{
    Places all;
    // the ones of the line being filled
    QVector<QRect *> lineItems;
    all.items.resize(m_items.size());
    int across = 0;
    int line = 0;
    int longest = 0;
    // a line of smaller things in the middle of its line's length
    auto finish = [&]() {
        for (QRect *r : qAsConst(lineItems)) r->translate(0, (longest - r->height()) / 2);
        lineItems.clear();
    };
    auto place = [&](QRect *at, const QSize &size) {
        if (across > 0 && across + size.width() > thickness) {
            finish();
            line += longest + spacing();
            across = 0;
            longest = 0;
        }
        *at = QRect(QPoint(across, line), size);
        lineItems << at;
        across += size.width() + spacing();
        longest = qMax(longest, size.height());
    };
    for (int i = 0; i <= m_items.size(); i++) {
        if (i == open) place(&all.room, m_openSize);
        if (i == m_items.size() || i == m_lifted) continue;
        // sizes the strip gave its widgets, shown yet or not
        const QWidget *widget = m_items[i]->widget();
        place(&all.items[i], widget ? widget->minimumSize() : m_items[i]->sizeHint());
    }
    finish();
    all.length = line + longest;
    return all;
}

QSize KisStudioStripLayout::sizeHint() const
{
    return QSize(thicknessNow(), places(thicknessNow(), m_open).length);
}

QSize KisStudioStripLayout::closedSize() const
{
    return QSize(m_thickness, places(m_thickness, -1).length);
}

QSize KisStudioStripLayout::minimumSize() const
{
    return sizeHint();
}

void KisStudioStripLayout::open(int index, const QSize &size, int thickness)
{
    if (m_open == index && m_openSize == size && m_openThickness == thickness) return;
    m_open = index;
    m_openSize = size;
    m_openThickness = thickness;
    m_glides = true;
    invalidate();
}

void KisStudioStripLayout::close()
{
    if (m_open < 0) return;
    m_open = -1;
    m_glides = true;
    invalidate();
}

QRect KisStudioStripLayout::room() const
{
    return m_open < 0 ? QRect() : places(m_openThickness, m_open).room.translated(geometry().topLeft());
}

void KisStudioStripLayout::setLifted(int index)
{
    if (m_lifted == index) return;
    m_lifted = index;
    invalidate();
}

void KisStudioStripLayout::setGeometry(const QRect &rect)
{
    QLayout::setGeometry(rect);
    const QVector<QRect> all = places(thicknessNow(), m_open).items;
    QVector<QPoint> to;
    for (int i = 0; i < all.size(); i++) {
        const QRect at = all[i].translated(rect.topLeft());
        // where it is now, for one in the hand
        to << (all[i].isValid() ? at.topLeft() : m_items[i]->geometry().topLeft());
    }
    if (m_glide.state() == QAbstractAnimation::Running && to == m_to) return;
    const bool glides = !m_fresh && (m_glides || m_glide.state() == QAbstractAnimation::Running);
    m_glides = m_fresh = false;
    m_glide.stop();
    m_from.clear();
    m_to = to;
    for (int i = 0; i < all.size(); i++) {
        if (glides) m_from << m_items[i]->geometry().topLeft();
        else if (all[i].isValid()) m_items[i]->setGeometry(QRect(to[i], all[i].size()));
    }
    if (glides) m_glide.start();
}

void KisStudioStripLayout::step(qreal progress)
{
    if (m_from.size() != m_items.size() || m_to.size() != m_items.size()) return;
    for (int i = 0; i < m_items.size(); i++) {
        QWidget *widget = m_items[i]->widget();
        if (widget) widget->move(m_from[i] + ((m_to[i] - m_from[i]) * progress));
    }
    // what is drawn behind them goes along
    QWidget *strip = parentWidget();
    if (strip && strip->parentWidget()) strip->parentWidget()->update();
}

bool KisStudioStripLayout::fillsLine(int index) const
{
    return m_items[index]->geometry().width() >= m_thickness;
}

int KisStudioStripLayout::indexAt(const QPoint &pos) const
{
    const QVector<QRect> all = places(m_thickness, -1).items;
    const QPoint from = pos - geometry().topLeft();
    for (int i = 0; i < all.size(); i++) {
        const QRect r = all[i];
        if (!r.isValid()) continue;
        const int middle = r.center().y();
        const int half = (r.height() + spacing()) / 2;
        // before one with a line to itself, or before one further along its line or on a line below
        const bool before = r.width() >= m_thickness ? from.y() < middle
                                                     : from.y() < middle - half || (from.y() <= middle + half && from.x() < r.center().x());
        if (before) return i;
    }
    return m_items.size();
}

QRect KisStudioStripLayout::markBefore(int index, int thickness) const
{
    const bool atEnd = index >= m_items.size();
    const QRect r = m_items.isEmpty() ? QRect() : m_items[atEnd ? m_items.size() - 1 : index]->geometry();
    // between two in a line of a grid: a bar beside the one it goes before, or after the last
    if (!m_items.isEmpty() && !fillsLine(atEnd ? m_items.size() - 1 : index)) {
        return QRect(atEnd ? r.right() + 2 : qMax(0, r.left() - 3), r.top() + 2, thickness, r.height() - 4);
    }
    const int along = m_items.isEmpty() ? 6 : atEnd ? r.bottom() + 2 : r.top() - 3;
    const QSize strip = parentWidget() ? parentWidget()->size() : geometry().size();
    return QRect(8, along - thickness / 2, strip.width() - 16, thickness);
}
