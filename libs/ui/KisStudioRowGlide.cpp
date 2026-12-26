/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioRowGlide.h"

#include <QAbstractItemModel>
#include <QCoreApplication>
#include <QHash>
#include <QListView>
#include <QPaintEvent>
#include <QPainter>
#include <QPixmap>
#include <QScrollBar>
#include <QSet>
#include <QTreeView>
#include <QVariantAnimation>

#include <private/qwidget_p.h>

#include <KisModernStyle.h>

namespace
{

/// More rows than this in sight aren't followed
constexpr int mostRows = 400;

class RowGlide : public QObject
{
public:
    RowGlide(QAbstractItemView *view, const std::function<QString(const QModelIndex &)> &keyOf)
        : QObject(view->viewport())
        , m_view(view)
        , m_keyOf(keyOf)
    {
        setObjectName(QStringLiteral("studioRowGlide"));
        m_glide.setStartValue(1.0);
        m_glide.setEndValue(0.0);
        m_glide.setDuration(KisModernStyle::changeDuration);
        m_glide.setEasingCurve(KisModernStyle::motionCurve());
        auto step = [this]() { m_view->viewport()->update(); };
        connect(&m_glide, &QVariantAnimation::valueChanged, this, step);
        connect(&m_glide, &QVariantAnimation::finished, this, step);
        view->viewport()->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched != m_view->viewport() || m_painting) return false;
        switch (event->type()) {
        case QEvent::Paint:
            return paint();
        case QEvent::Show:
            stop();
            m_rows.clear();
            break;
        case QEvent::MouseButtonPress:
        case QEvent::TabletPress:
            // what is pressed is where it is shown
            if (stop()) m_view->viewport()->update();
            break;
        default:
            break;
        }
        return false;
    }

private:
    using Rows = QHash<QString, QRect>;

    bool isRunning() const { return m_glide.state() == QAbstractAnimation::Running; }

    bool stop()
    {
        const bool ran = isRunning();
        m_glide.stop();
        m_away.clear();
        m_new.clear();
        return ran;
    }

    QModelIndex firstInSight() const
    {
        if (auto *tree = qobject_cast<QTreeView *>(m_view)) return tree->indexAt(QPoint(1, 0));
        const QAbstractItemModel *model = m_view->model();
        const QModelIndex root = m_view->rootIndex();
        int from = 0;
        int to = model->rowCount(root);
        if (to <= mostRows) return model->index(0, 0, root);
        // laid out in order, so the first one in sight is found by halves
        while (from < to) {
            const int middle = (from + to) / 2;
            if (m_view->visualRect(model->index(middle, 0, root)).bottom() < 0) from = middle + 1;
            else to = middle;
        }
        return model->index(from, 0, root);
    }

    Rows rowsNow() const
    {
        Rows rows;
        if (!m_view->model()) return rows;
        const auto *tree = qobject_cast<QTreeView *>(m_view);
        const auto *list = qobject_cast<QListView *>(m_view);
        const QSize size = m_view->viewport()->size();
        const bool across = tree || (list && list->viewMode() == QListView::ListMode && list->flow() == QListView::TopToBottom && !list->isWrapping());
        for (QModelIndex index = firstInSight(); index.isValid() && rows.size() < mostRows;
             index = tree ? tree->indexBelow(index) : index.sibling(index.row() + 1, index.column())) {
            QRect at = m_view->visualRect(index);
            if (at.isEmpty() || at.bottom() < 0) continue;
            if (at.top() >= size.height()) break;
            if (across) at = QRect(0, at.y(), size.width(), at.height());
            const QString name = m_keyOf ? m_keyOf(index) : index.data().toString();
            // of those that look the same, each in its turn
            QString key = name;
            for (int same = 1; rows.contains(key); same++) key = name + QLatin1Char('\n') + QString::number(same);
            rows.insert(key, at);
        }
        return rows;
    }

    QPoint awayNow(const QString &key) const
    {
        if (!isRunning()) return QPoint();
        const QPointF away = m_away.value(key);
        return (away * m_glide.currentValue().toReal()).toPoint();
    }

    /// Whether it painted the view itself
    bool paint()
    {
        const Rows rows = rowsNow();
        const QSize size = m_view->viewport()->size();
        const QPoint scrolled(m_view->horizontalScrollBar()->value(), m_view->verticalScrollBar()->value());
        const bool still = !m_rows.isEmpty() && scrolled == m_scrolled && size.width() == m_size.width();
        if (!still) stop();
        else if (rows != m_rows) follow(rows, size.height() == m_size.height());
        m_rows = rows;
        m_scrolled = scrolled;
        m_size = size;
        if (!isRunning()) return false;
        paintOnTheWay();
        return true;
    }

    /// The rows are at \p rows from now on; \p fades: those that weren't in sight are new
    void follow(const Rows &rows, bool fades)
    {
        QHash<QString, QPoint> away;
        QSet<QString> fresh;
        int kept = 0;
        for (auto row = rows.cbegin(); row != rows.cend(); ++row) {
            const auto before = m_rows.constFind(row.key());
            if (before == m_rows.cend()) {
                if (fades) fresh << row.key();
                continue;
            }
            kept++;
            const QPoint from = before->topLeft() + awayNow(row.key()) - row->topLeft();
            if (!from.isNull()) away.insert(row.key(), from);
            // one still coming in goes on doing so
            if (m_new.contains(row.key()) && isRunning()) fresh << row.key();
        }
        // another list than before isn't a list whose rows moved
        if (2 * kept < qMin(rows.size(), m_rows.size()) || (away.isEmpty() && fresh.isEmpty())) {
            stop();
            return;
        }
        m_glide.stop();
        m_away = away;
        m_new = fresh;
        m_glide.start();
        m_view->viewport()->update();
    }

    void paintOnTheWay()
    {
        QWidget *viewport = m_view->viewport();
        QPixmap picture(viewport->size() * viewport->devicePixelRatioF());
        picture.setDevicePixelRatio(viewport->devicePixelRatioF());
        picture.fill(Qt::transparent);
        // the view paints itself, with its rows where they are going, into the picture
        auto *inside = static_cast<QWidgetPrivate *>(QObjectPrivate::get(viewport));
        QPoint offset;
        QPaintDevice *device = inside->redirected(&offset);
        inside->setRedirected(&picture, QPoint());
        m_painting = true;
        QPaintEvent whole(viewport->rect());
        QCoreApplication::sendEvent(viewport, &whole);
        m_painting = false;
        if (device) inside->setRedirected(device, offset);
        else inside->restoreRedirected();

        // tiles are framed a little outside their places
        const auto *list = qobject_cast<QListView *>(m_view);
        const int out = list && list->isWrapping() ? KisModernStyle::hairline : 0;
        const QMargins frame(out, out, out, out);
        const qreal dpr = picture.devicePixelRatio();
        QPainter painter(viewport);
        QRegion rest(viewport->rect());
        for (const QRect &row : qAsConst(m_rows)) rest -= row.marginsAdded(frame);
        for (const QRect &part : rest) painter.drawPixmap(QRectF(part), picture, QRectF(QPointF(part.topLeft()) * dpr, QSizeF(part.size()) * dpr));
        const qreal come = 1.0 - m_glide.currentValue().toReal();
        // those that move over those that come in
        for (const bool fresh : {true, false}) {
            painter.setOpacity(fresh ? come : 1.0);
            for (auto row = m_rows.cbegin(); row != m_rows.cend(); ++row) {
                if (m_new.contains(row.key()) != fresh) continue;
                const QRect tile = row->marginsAdded(frame);
                painter.drawPixmap(QRectF(tile.translated(awayNow(row.key()))), picture, QRectF(QPointF(tile.topLeft()) * dpr, QSizeF(tile.size()) * dpr));
            }
        }
    }

    QAbstractItemView *m_view;
    std::function<QString(const QModelIndex &)> m_keyOf;
    QVariantAnimation m_glide; ///< the part of the way left
    /// The rows in sight as last painted, at their places
    Rows m_rows;
    QPoint m_scrolled;
    QSize m_size;
    /// How far each was from its place as the glide began
    QHash<QString, QPoint> m_away;
    QSet<QString> m_new;
    bool m_painting {false};
};

} // namespace

void KisStudioRowGlide::watch(QAbstractItemView *view, const std::function<QString(const QModelIndex &)> &keyOf)
{
    if (!view || view->viewport()->findChild<QObject *>(QStringLiteral("studioRowGlide"), Qt::FindDirectChildrenOnly)) return;
    new RowGlide(view, keyOf);
}
