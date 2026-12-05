/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISTAGCHOOSERROWS_H
#define KISTAGCHOOSERROWS_H

#include <QAbstractItemView>
#include <QCursor>
#include <QAbstractProxyModel>
#include <QPainter>
#include <QPainterPath>
#include <QStyledItemDelegate>

#include <functional>

#include <klocalizedstring.h>

#include <KisModernStyle.h>
#include <KisResourceOrder.h>
#include <KisTagModel.h>
#include <KisTouchMode.h>

// The tag chooser's list: its rows, and the "New tag…" row after them

/**
 * List rows drawn as the Studio's lists are: a soft squircle under the pointer, the tag in use selected, a delete
 * button on the hovered tag (on every tag in touch mode) and the last row, "New tag…", quieter with a plus
 */
class KisTagItemDelegate : public QStyledItemDelegate
{
public:
    std::function<bool(const QModelIndex &)> deletable;
    /// The tag shown, which the list marks
    std::function<bool(const QModelIndex &)> current;
    /// The "New tag…" row
    std::function<bool(const QModelIndex &)> adding;
    /// The row being renamed: its field shows the name, so the row doesn't
    std::function<bool(const QModelIndex &)> renaming;
    /// The fold's row: -1 not it, 0 closed, 1 open
    std::function<int(const QModelIndex &)> fold;
    /// A tag whose resources are left out of the ones shown
    std::function<bool(const QModelIndex &)> excluded;

    using QStyledItemDelegate::QStyledItemDelegate;

    /// A tag's delete button in its list row
    static QRect deleteButtonRect(const QRect &row)
    {
        return QRect(row.right() - 30, row.center().y() - 12, 24, 24);
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        return QStyledItemDelegate::sizeHint(option, index).expandedTo(QSize(0, 30));
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        const bool shown = current && current(index);
        // the tag in use on the selected rows' fill: an emoji name can't look bolder
        const QColor ink = shown ? KisModernStyle::selectedRowInk(option.palette) : option.palette.color(QPalette::Text);
        auto faded = [&ink](qreal alpha) {
            QColor c = ink;
            c.setAlphaF(alpha);
            return c;
        };
        const QRectF row = QRectF(option.rect).adjusted(4, 1, -4, -1);
        const bool pointed = option.state & (QStyle::State_MouseOver | QStyle::State_Selected);
        if (shown) painter->fillPath(KisModernStyle::squircle(row, KisModernStyle::cornerRadius + 1), KisModernStyle::selectedRow(option.palette));
        if (pointed) painter->fillPath(KisModernStyle::squircle(row, KisModernStyle::cornerRadius + 1), faded(0.09));

        const bool add = adding && adding(index);
        QFont font = option.font;
        if (shown) font.setWeight(QFont::DemiBold);
        painter->setFont(font);
        QRect text = option.rect.adjusted(12, 0, -36, 0);
        if (add) {
            // a plus before it, drawn
            const QPointF plus(text.left() + 5, option.rect.center().y() + 0.5);
            painter->setPen(QPen(faded(0.6), 1.3, Qt::SolidLine, Qt::RoundCap));
            painter->drawLine(plus - QPointF(4, 0), plus + QPointF(4, 0));
            painter->drawLine(plus - QPointF(0, 4), plus + QPointF(0, 4));
            text.setLeft(text.left() + 16);
        }
        const int folding = fold ? fold(index) : -1;
        if (folding >= 0) {
            // a bare chevron in the middle: down to open what is folded, up to close it again
            const QPointF tip(QRectF(option.rect).center() + QPointF(0, 0.5));
            painter->setPen(QPen(faded(0.6), 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(Qt::NoBrush);
            if (folding) painter->drawPolyline(QPolygonF({tip + QPointF(-4.5, 2.2), tip + QPointF(0, -2.2), tip + QPointF(4.5, 2.2)}));
            else painter->drawPolyline(QPolygonF({tip + QPointF(-4.5, -2.2), tip + QPointF(0, 2.2), tip + QPointF(4.5, -2.2)}));
        }
        const bool out = excluded && excluded(index);
        painter->setPen(add || folding >= 0 || out ? KisModernStyle::secondaryInk(ink) : ink);
        if (!(renaming && renaming(index))) {
            const QString name = QFontMetrics(font).elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, text.width());
            painter->drawText(text, Qt::AlignVCenter | Qt::AlignLeft, name);
            if (out) {
                // struck through: its resources are left out
                const qreal y = option.rect.center().y() + 0.5;
                painter->drawLine(QPointF(text.left() - 2, y), QPointF(text.left() + QFontMetrics(font).horizontalAdvance(name) + 2, y));
            }
        }

        if ((pointed || KisTouchMode::isActive()) && deletable && deletable(index)) {
            const QRectF button = deleteButtonRect(option.rect);
            const QAbstractItemView *view = qobject_cast<const QAbstractItemView *>(option.widget);
            const bool onButton = view && button.contains(view->viewport()->mapFromGlobal(QCursor::pos()));
            if (onButton) painter->fillPath(KisModernStyle::squircle(button, KisModernStyle::cornerRadius), faded(0.12));
            // a bin in the ink, clear on any theme
            painter->setPen(QPen(faded(onButton ? 0.95 : 0.6), 1.3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter->setBrush(Qt::NoBrush);
            const QPointF c = button.center();
            painter->drawLine(c + QPointF(-5, -3.5), c + QPointF(5, -3.5));
            painter->drawLine(c + QPointF(-1.5, -5.5), c + QPointF(1.5, -5.5));
            QPainterPath bin;
            bin.moveTo(c + QPointF(-3.8, -3.5));
            bin.lineTo(c + QPointF(-3.1, 5));
            bin.lineTo(c + QPointF(3.1, 5));
            bin.lineTo(c + QPointF(3.8, -3.5));
            painter->drawPath(bin);
        }
        painter->restore();
    }
};

/**
 * The tags shown, the "New tag…" row, and a fold: the tags the user folded away and the extra rows (kinds of
 * resources, made by whoever lists them) after it, while it is open. A row past them all names a choice of several
 * tags while one is made: the list hides it, the closed box shows it.
 */
class KisNewTagRow : public QAbstractProxyModel
{
public:
    enum Type { Source, NewTag, Fold, Extra, Combined };

    explicit KisNewTagRow(QObject *parent = nullptr)
        : QAbstractProxyModel(parent)
    {
    }

    void setSourceModel(QAbstractItemModel *model) override
    {
        if (sourceModel()) disconnect(sourceModel(), nullptr, this, nullptr);
        QAbstractProxyModel::setSourceModel(model);
        if (model) {
            connect(model, &QAbstractItemModel::modelAboutToBeReset, this, [this]() {
                beginResetModel();
                m_resetting = true;
            });
            connect(model, &QAbstractItemModel::modelReset, this, [this]() {
                m_resetting = false;
                layOut();
                endResetModel();
            });
            connect(model, &QAbstractItemModel::rowsInserted, this, [this]() { rebuild(); });
            connect(model, &QAbstractItemModel::rowsRemoved, this, [this]() { rebuild(); });
            connect(model, &QAbstractItemModel::rowsMoved, this, [this]() { rebuild(); });
            connect(model, &QAbstractItemModel::layoutChanged, this, [this]() { rebuild(); });
            connect(model, &QAbstractItemModel::dataChanged, this, [this]() {
                if (rowCount() > 0) Q_EMIT dataChanged(index(0, 0), index(rowCount() - 1, 0));
            });
        }
        rebuild();
    }

    /// Rows after the fold: (key, name)
    void setExtras(const QVector<QPair<QString, QString>> &extras)
    {
        m_extras = extras;
        rebuild();
    }
    /// The urls of the tags folded away
    void setFolded(const QStringList &urls)
    {
        if (m_folded == urls) return;
        m_folded = urls;
        rebuild();
    }
    bool isFolded(const QString &url) const { return m_folded.contains(url); }
    void setOpen(bool open)
    {
        if (m_open == open) return;
        m_open = open;
        rebuild();
    }
    bool isOpen() const { return m_open; }
    /// What the box shows for a choice of several; empty: none
    void setCombined(const QString &text)
    {
        if (m_combined == text) return;
        m_combined = text;
        const QModelIndex row = index(combinedRow(), 0);
        Q_EMIT dataChanged(row, row);
    }

    Type typeOf(const QModelIndex &index) const
    {
        return index.isValid() && index.row() < m_rows.size() ? m_rows[index.row()].first : Source;
    }
    int rowOf(Type type) const
    {
        for (int row = 0; row < m_rows.size(); row++) {
            if (m_rows[row].first == type) return row;
        }
        return -1;
    }
    int newTagRow() const { return rowOf(NewTag); }
    int foldRow() const { return rowOf(Fold); }
    int combinedRow() const { return rowOf(Combined); }
    bool isNewTag(const QModelIndex &index) const { return index.isValid() && typeOf(index) == NewTag; }
    bool isFoldRow(const QModelIndex &index) const { return index.isValid() && typeOf(index) == Fold; }
    /// Whether the row is in the fold (a folded tag or an extra), between "New tag…" and the chevron
    bool isInFold(const QModelIndex &index) const
    {
        const int fold = foldRow();
        return fold >= 0 && index.isValid() && index.row() > newTagRow() && index.row() < fold;
    }
    /// The tag's url or the extra's key; empty for the other rows
    QString keyAt(const QModelIndex &index) const
    {
        if (!index.isValid() || index.row() >= m_rows.size()) return QString();
        const auto &row = m_rows[index.row()];
        if (row.first == Extra) return m_extras[row.second].first;
        if (row.first != Source || !sourceModel()) return QString();
        return sourceModel()->data(sourceModel()->index(row.second, 0), Qt::UserRole + KisAllTagsModel::Url).toString();
    }
    int rowOfKey(const QString &key) const
    {
        for (int row = 0; row < m_rows.size(); row++) {
            if (keyAt(index(row, 0)) == key) return row;
        }
        return -1;
    }
    /// A tag's or extra's name, also while it is folded away
    QString nameOfKey(const QString &key) const
    {
        for (const auto &extra : m_extras) {
            if (extra.first == key) return extra.second;
        }
        const int count = sourceModel() ? sourceModel()->rowCount() : 0;
        for (int row = 0; row < count; row++) {
            const QModelIndex at = sourceModel()->index(row, 0);
            if (sourceModel()->data(at, Qt::UserRole + KisAllTagsModel::Url).toString() != key) continue;
            return key == KisAllTagsModel::urlAll() ? KisResourceOrder::allName() : sourceModel()->data(at, Qt::DisplayRole).toString();
        }
        return key;
    }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : m_rows.size();
    }
    int columnCount(const QModelIndex &parent = QModelIndex()) const override
    {
        return parent.isValid() ? 0 : 1;
    }
    QModelIndex index(int row, int column, const QModelIndex &parent = QModelIndex()) const override
    {
        if (parent.isValid() || row < 0 || row >= m_rows.size() || column != 0) return QModelIndex();
        return createIndex(row, column);
    }
    QModelIndex parent(const QModelIndex &) const override
    {
        return QModelIndex();
    }
    QModelIndex mapToSource(const QModelIndex &proxyIndex) const override
    {
        if (!proxyIndex.isValid() || !sourceModel() || proxyIndex.row() >= m_rows.size()) return QModelIndex();
        const auto &row = m_rows[proxyIndex.row()];
        return row.first == Source ? sourceModel()->index(row.second, 0) : QModelIndex();
    }
    QModelIndex mapFromSource(const QModelIndex &sourceIndex) const override
    {
        if (!sourceIndex.isValid()) return QModelIndex();
        for (int row = 0; row < m_rows.size(); row++) {
            if (m_rows[row].first == Source && m_rows[row].second == sourceIndex.row()) return index(row, 0);
        }
        return QModelIndex();
    }

    QVariant data(const QModelIndex &index, int role) const override
    {
        if (!index.isValid() || index.row() >= m_rows.size()) return QVariant();
        const auto &row = m_rows[index.row()];
        switch (row.first) {
        case NewTag:
            return role == Qt::DisplayRole ? QVariant(i18nc("@item:inlistbox", "New tag…")) : QVariant();
        case Fold:
            return QVariant();
        case Extra:
            if (role == Qt::ToolTipRole) return i18nc("@info:tooltip a kind of brush in the tag list", "Ctrl+click: add\nAlt+click: leave out");
            return role == Qt::DisplayRole ? QVariant(m_extras[row.second].second) : QVariant();
        case Combined:
            return role == Qt::DisplayRole ? QVariant(m_combined) : QVariant();
        case Source:
            break;
        }
        if (role == Qt::DisplayRole && isAll(index)) return KisResourceOrder::allName();
        if (role == Qt::ToolTipRole && QAbstractProxyModel::data(index, Qt::UserRole + KisAllTagsModel::Id).toInt() < 0) {
            return i18nc("@info:tooltip a kind of brush in the tag list", "Ctrl+click: add\nAlt+click: leave out");
        }
        if (role == Qt::ToolTipRole) {
            return i18nc("@info:tooltip a tag in the tag list; the chevron is the fold at the list's end",
                         "Ctrl+click: add\nAlt+click: leave out\nDrag to the chevron: fold away\nDrag onto a brush: tag it\nRight-click: rename");
        }
        return QAbstractProxyModel::data(index, role);
    }

    /// The row of all resources, which the user may name
    bool isAll(const QModelIndex &index) const
    {
        return index.isValid() && typeOf(index) == Source && keyAt(index) == KisAllTagsModel::urlAll();
    }

    Qt::ItemFlags flags(const QModelIndex &index) const override
    {
        if (!index.isValid()) return Qt::NoItemFlags;
        if (typeOf(index) == Combined && m_combined.isEmpty()) return Qt::NoItemFlags;
        if (typeOf(index) != Source) return Qt::ItemIsEnabled | Qt::ItemIsSelectable;
        return QAbstractProxyModel::flags(index);
    }

private:
    void rebuild()
    {
        if (m_resetting) return;
        beginResetModel();
        layOut();
        endResetModel();
    }

    void layOut()
    {
        m_rows.clear();
        QVector<int> folded;
        const int count = sourceModel() ? sourceModel()->rowCount() : 0;
        for (int row = 0; row < count; row++) {
            const QString url = sourceModel()->data(sourceModel()->index(row, 0), Qt::UserRole + KisAllTagsModel::Url).toString();
            if (m_folded.contains(url)) folded << row;
            else m_rows.append({Source, row});
        }
        m_rows.append({NewTag, 0});
        // opened, what it holds shows above the chevron, which stays the list's last row
        if (!folded.isEmpty() || !m_extras.isEmpty()) {
            if (m_open) {
                for (int row : folded) m_rows.append({Source, row});
                for (int extra = 0; extra < m_extras.size(); extra++) m_rows.append({Extra, extra});
            }
            m_rows.append({Fold, 0});
        }
        // always there, hidden from the list: naming a choice of several doesn't lay the rows out again
        m_rows.append({Combined, 0});
    }

    QVector<QPair<Type, int>> m_rows;
    QVector<QPair<QString, QString>> m_extras;
    QStringList m_folded;
    QString m_combined;
    bool m_open {false};
    bool m_resetting {false};
};


#endif // KISTAGCHOOSERROWS_H
