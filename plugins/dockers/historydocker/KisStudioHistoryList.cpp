/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioHistoryList.h"

#include "KisStudioHistoryModel.h"

#include <KConfigGroup>
#include <KSharedConfig>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QWheelEvent>
#include <QtMath>

#include <KisKineticScroller.h>
#include <KisLanczos.h>
#include <KisModernStyle.h>

namespace
{
constexpr int pad = KisModernStyle::space1;

KConfigGroup historyGroup()
{
    return KSharedConfig::openConfig()->group(QStringLiteral("StudioHistory"));
}

QColor inkAt(QColor ink, qreal alpha)
{
    ink.setAlphaF(alpha);
    return ink;
}

/// A row's picture; its name and the light are the list's, since they reach across rows
class PictureDelegate : public QStyledItemDelegate
{
public:
    explicit PictureDelegate(KisStudioHistoryList *list)
        : QStyledItemDelegate(list)
        , m_list(list)
    {
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        m_list->paintPicture(painter, option.rect, index);
    }

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override
    {
        return QSize(m_list->rowHeight(), m_list->rowHeight());
    }

private:
    KisStudioHistoryList *m_list;
};
} // namespace

KisStudioHistoryList::KisStudioHistoryList(QWidget *parent)
    : QListView(parent)
    , m_model(new KisStudioHistoryModel(this))
    , m_shown(400)
{
    m_model->setDevicePixelRatio(devicePixelRatioF());
    m_pictureSize = qBound(20, historyGroup().readEntry("PictureSize", 35), 128);
    setModel(m_model);
    setSelectionModel(m_model->selectionModel());
    setItemDelegate(new PictureDelegate(this));
    setUniformItemSizes(true);
    setAutoScroll(false);
    setVerticalScrollMode(ScrollPerPixel);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setMouseTracking(true);

    for (QVariantAnimation *motion : {&m_gliding, &m_scrolling}) {
        motion->setDuration(KisModernStyle::changeDuration);
        motion->setEasingCurve(KisModernStyle::motionCurve());
    }
    m_gliding.setStartValue(1.0);
    m_gliding.setEndValue(0.0);
    connect(&m_gliding, &QVariantAnimation::valueChanged, viewport(), QOverload<>::of(&QWidget::update));
    connect(&m_scrolling, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        verticalScrollBar()->setValue(value.toInt());
    });
    // the hand on the bar wins over a scroll still going
    connect(verticalScrollBar(), &QAbstractSlider::sliderPressed, this, [this]() {
        m_scrolling.stop();
        m_atNewest = false;
    });
    connect(verticalScrollBar(), &QAbstractSlider::rangeChanged, this, [this]() {
        if (m_atNewest) scrollTo(verticalScrollBar()->maximum(), true);
    });
    connect(m_model, &KisStudioHistoryModel::stepsChanged, this, &KisStudioHistoryList::follow);

    // the left button slides through time, so only a finger or the middle button flicks the list
    if (KisKineticScroller::getConfiguredGestureType() != QScroller::LeftMouseButtonGesture) {
        if (QScroller *scroller = KisKineticScroller::createPreconfiguredScroller(this)) {
            connect(scroller, &QScroller::stateChanged, this, [this](QScroller::State state) {
                m_scrolling.stop();
                m_atNewest = false;
                KisKineticScroller::updateCursor(this, state);
            });
        }
    }
}

KisStudioHistoryModel *KisStudioHistoryList::steps() const
{
    return m_model;
}

int KisStudioHistoryList::rowHeight() const
{
    return qMax(m_pictureSize, fontMetrics().height()) + 2 * pad;
}

int KisStudioHistoryList::rowAt(int y) const
{
    const int row = qFloor(qreal(y + verticalOffset()) / rowHeight());
    return row >= 0 && row < m_model->rowCount() ? row : -1;
}

int KisStudioHistoryList::scrolledTo() const
{
    return m_scrolling.state() == QAbstractAnimation::Running ? m_scrolling.endValue().toInt() : verticalScrollBar()->value();
}

qreal KisStudioHistoryList::lightTop() const
{
    return m_lightTarget + (m_gliding.state() == QAbstractAnimation::Running ? m_lightBehind * m_gliding.currentValue().toReal() : 0.0);
}

void KisStudioHistoryList::moveLight(qreal top, bool glide)
{
    if (qFuzzyCompare(1 + top, 1 + m_lightTarget)) return;
    m_lightBehind = lightTop() - top;
    m_lightTarget = top;
    m_gliding.stop();
    if (glide && isVisible()) m_gliding.start();
    viewport()->update();
}

void KisStudioHistoryList::scrollTo(int value, bool glide)
{
    QScrollBar *bar = verticalScrollBar();
    value = qBound(bar->minimum(), value, bar->maximum());
    m_scrolling.stop();
    if (value == bar->value()) return;
    if (!glide || !isVisible()) {
        bar->setValue(value);
        return;
    }
    m_scrolling.setStartValue(bar->value());
    m_scrolling.setEndValue(value);
    m_scrolling.start();
}

void KisStudioHistoryList::follow(bool added)
{
    // in sight, with the row after it
    const int height = rowHeight();
    const bool inSight = m_lightTarget + 2 * height > scrolledTo() && m_lightTarget < scrolledTo() + viewport()->height();
    executeDelayedItemsLayout();
    updateGeometries();
    if (m_sliding && !added) {
        // the hand has the light
        viewport()->update();
        return;
    }
    m_sliding = false;
    m_edgeScroll.stop();
    rest(!added);
    // a new step shows itself where the last one was seen; reading elsewhere stays undisturbed
    if (added && (inSight || m_atNewest)) {
        m_atNewest = true;
        scrollTo(verticalScrollBar()->maximum(), true);
    }
    viewport()->update();
}

/// The light on the current row, and the row in sight if \p reveal
void KisStudioHistoryList::rest(bool reveal)
{
    const int height = rowHeight();
    const int top = m_model->step() * height;
    const bool moved = !qFuzzyCompare(1 + m_lightTarget, 1.0 + top);
    moveLight(top, true);
    if (!reveal || !moved) return;
    const int seen = scrolledTo();
    if (top < seen || top + height > seen + viewport()->height()) {
        m_atNewest = false;
        scrollTo(top < seen ? top : top + height - viewport()->height(), true);
    }
}

void KisStudioHistoryList::paintPicture(QPainter *painter, const QRect &rect, const QModelIndex &index)
{
    const QImage picture = index.data(KisStudioHistoryModel::ChangeRole).value<QImage>();
    const qreal ratio = devicePixelRatioF();
    const QColor ink = palette().color(QPalette::Text);
    const QString key = QStringLiteral("%1/%2/%3/%4").arg(picture.cacheKey()).arg(m_pictureSize).arg(ratio).arg(ink.rgba());
    QPixmap *shown = m_shown.object(key);
    if (!shown) {
        const QSize size = QSize(m_pictureSize, m_pictureSize) * ratio;
        shown = new QPixmap(size);
        shown->setDevicePixelRatio(ratio);
        shown->fill(Qt::transparent);
        QPainter tile(shown);
        tile.setRenderHint(QPainter::Antialiasing, true);
        const QRectF whole(0, 0, m_pictureSize, m_pictureSize);
        const QPainterPath shape = KisModernStyle::squircle(whole, KisModernStyle::cornerRadius);
        tile.fillPath(shape, inkAt(ink, 0.08));
        if (!picture.isNull()) {
            QImage scaled = KisLanczos::scaled(picture, size);
            scaled.setDevicePixelRatio(1);
            QBrush paint(scaled);
            paint.setTransform(QTransform::fromScale(1 / ratio, 1 / ratio));
            tile.fillPath(shape, paint);
        }
        // the edge of a picture as light or as dark as the panel
        tile.setPen(QPen(inkAt(ink, 0.14), 1));
        tile.setBrush(Qt::NoBrush);
        tile.drawPath(KisModernStyle::squircle(whole.adjusted(0.5, 0.5, -0.5, -0.5), KisModernStyle::cornerRadius));
        tile.end();
        m_shown.insert(key, shown);
    }
    painter->save();
    // the steps after the light are undone
    painter->setOpacity(1.0 - 0.5 * qBound(0.0, (rect.top() + verticalOffset() - lightTop()) / rowHeight(), 1.0));
    painter->drawPixmap(QPoint(rect.left() + pad, rect.top() + (rect.height() - m_pictureSize) / 2), *shown);
    painter->restore();
}

void KisStudioHistoryList::paintNames(QPainter &painter, const QRect &area, bool lit)
{
    const int height = rowHeight();
    const int count = m_model->rowCount();
    const int offset = verticalOffset();
    const int left = pad + m_pictureSize + KisModernStyle::space2;
    const int width = viewport()->width() - left - KisModernStyle::space2;
    if (width <= 0) return;
    const QColor ink = lit ? KisModernStyle::selectedRowInk(palette()) : palette().color(QPalette::Text);
    auto nameOf = [this](int row) { return m_model->index(row).data().toString(); };
    auto draw = [&](qreal top, const QString &name, const QColor &color) {
        painter.setPen(color);
        painter.drawText(QRectF(left, top, width, height), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                         fontMetrics().elidedText(name, Qt::ElideRight, width));
    };
    const int first = qMax(0, (area.top() + offset) / height);
    const int last = qMin(count - 1, (area.bottom() + offset) / height);
    if (lit) {
        for (int row = first; row <= last; row++) draw(row * height - offset, nameOf(row), ink);
        return;
    }
    // the same step many times in a row is named once, on the topmost of them in sight
    for (int row = first; row <= last;) {
        const QString name = nameOf(row);
        int start = row, end = row;
        while (start > 0 && nameOf(start - 1) == name) start--;
        while (end < count - 1 && nameOf(end + 1) == name) end++;
        const qreal top = qBound(qreal(start * height), qreal(offset), qreal(end * height));
        const qreal undone = qBound(0.0, (top - lightTop()) / height, 1.0);
        draw(top - offset, name, undone > 0.5 ? KisModernStyle::secondaryInk(ink) : ink);
        if (m_hovered >= start && m_hovered <= end && qAbs(m_hovered * height - top) >= height) {
            draw(m_hovered * height - offset, name, KisModernStyle::secondaryInk(ink));
        }
        row = end + 1;
    }
}

void KisStudioHistoryList::paintEvent(QPaintEvent *event)
{
    const int count = m_model->rowCount();
    if (!count) return;
    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setFont(font());
    const int height = rowHeight();
    const int offset = verticalOffset();
    const int width = viewport()->width();
    const QRect area = event->rect();

    QStyleOptionViewItem option = viewOptions();
    auto paintRows = [&](const QRect &where) {
        const int first = qMax(0, (where.top() + offset) / height);
        const int last = qMin(count - 1, (where.bottom() + offset) / height);
        for (int row = first; row <= last; row++) {
            option.rect = QRect(0, row * height - offset, width, height);
            itemDelegate()->paint(&painter, option, m_model->index(row));
        }
        return last >= first;
    };

    const QRectF light(0, lightTop() - offset, width, height);
    // everything but the light, then what the light covers in its own ink
    painter.save();
    painter.setClipRegion(QRegion(area) - light.toRect());
    if (m_hovered >= 0 && !m_sliding) {
        painter.fillPath(KisModernStyle::squircle(QRectF(0, m_hovered * height - offset, width, height), KisModernStyle::tileRadius),
                         inkAt(palette().color(QPalette::Text), 0.06));
    }
    paintRows(area);
    paintNames(painter, area, false);
    painter.restore();

    if (!light.intersects(area)) return;
    const QPainterPath shape = KisModernStyle::squircle(light, KisModernStyle::tileRadius);
    painter.fillPath(shape, KisModernStyle::selectedRow(palette()));
    painter.setClipPath(shape);
    paintRows(light.toAlignedRect());
    paintNames(painter, light.toAlignedRect(), true);
}

void KisStudioHistoryList::mousePressEvent(QMouseEvent *event)
{
    const int row = event->button() == Qt::LeftButton ? rowAt(event->pos().y()) : -1;
    if (row < 0) {
        event->accept();
        return;
    }
    m_scrolling.stop();
    m_atNewest = false;
    m_sliding = true;
    m_pointerY = event->pos().y();
    const int top = row * rowHeight();
    m_grip = top - (m_pointerY + verticalOffset());
    moveLight(top, true);
    m_model->goTo(row);
    event->accept();
}

void KisStudioHistoryList::slideTo(int y)
{
    m_pointerY = y;
    const int height = rowHeight();
    const qreal top = qBound(0.0, y + verticalOffset() + m_grip, qreal(qMax(0, m_model->rowCount() - 1)) * height);
    // under the hand at once; only the way there since the press still glides
    m_lightTarget = top;
    m_model->goTo(qRound(top / height));
    viewport()->update();
}

void KisStudioHistoryList::mouseMoveEvent(QMouseEvent *event)
{
    if (m_sliding && !(event->buttons() & Qt::LeftButton)) {
        // let go of where it could not be heard
        m_sliding = false;
        m_edgeScroll.stop();
        rest();
    }
    if (!m_sliding) {
        setHovered(event->buttons() ? -1 : rowAt(event->pos().y()));
        return;
    }
    slideTo(event->pos().y());
    const bool past = m_pointerY < 0 || m_pointerY > viewport()->height();
    if (past && !m_edgeScroll.isActive()) m_edgeScroll.start(8, this);
    else if (!past) m_edgeScroll.stop();
}

void KisStudioHistoryList::mouseReleaseEvent(QMouseEvent *event)
{
    event->accept();
    if (event->button() != Qt::LeftButton || !m_sliding) return;
    m_sliding = false;
    m_edgeScroll.stop();
    rest();
    setHovered(rowAt(event->pos().y()));
}

void KisStudioHistoryList::mouseDoubleClickEvent(QMouseEvent *event)
{
    mousePressEvent(event);
}

void KisStudioHistoryList::timerEvent(QTimerEvent *event)
{
    if (event->timerId() != m_edgeScroll.timerId()) {
        QListView::timerEvent(event);
        return;
    }
    // faster the further past the edge the hand is
    const int past = m_pointerY < 0 ? m_pointerY : m_pointerY - viewport()->height();
    verticalScrollBar()->setValue(verticalScrollBar()->value() + past / 6 + (past > 0 ? 1 : -1));
    slideTo(m_pointerY);
}

void KisStudioHistoryList::setHovered(int row)
{
    if (row == m_hovered) return;
    m_hovered = row;
    viewport()->update();
}

void KisStudioHistoryList::leaveEvent(QEvent *event)
{
    setHovered(-1);
    QListView::leaveEvent(event);
}

void KisStudioHistoryList::hideEvent(QHideEvent *event)
{
    m_sliding = false;
    m_edgeScroll.stop();
    m_gliding.stop();
    m_hovered = -1;
    m_lightTarget = m_model->step() * rowHeight();
    QListView::hideEvent(event);
}

void KisStudioHistoryList::resizeEvent(QResizeEvent *event)
{
    QListView::resizeEvent(event);
    if (!m_atNewest) return;
    executeDelayedItemsLayout();
    updateGeometries();
    scrollTo(verticalScrollBar()->maximum(), false);
}

void KisStudioHistoryList::keyPressEvent(QKeyEvent *event)
{
    if (event->modifiers() == Qt::NoModifier && (event->key() == Qt::Key_Up || event->key() == Qt::Key_Down)) {
        m_model->goTo(m_model->step() + (event->key() == Qt::Key_Up ? -1 : 1));
        rest();
        event->accept();
        return;
    }
    event->ignore();
}

void KisStudioHistoryList::wheelEvent(QWheelEvent *event)
{
    m_scrolling.stop();
    m_atNewest = false;
    if (!(event->modifiers() & Qt::ControlModifier)) {
        QListView::wheelEvent(event);
        return;
    }
    event->accept();
    const int notches = event->angleDelta().y() / 120;
    const int size = qBound(20, m_pictureSize + 5 * notches, 128);
    if (size == m_pictureSize) return;
    // the row under the pointer stays there
    const qreal y = event->position().y();
    const qreal row = (y + verticalOffset()) / rowHeight();
    m_pictureSize = size;
    historyGroup().writeEntry("PictureSize", size);
    m_shown.clear();
    m_gliding.stop();
    m_lightTarget = m_model->step() * rowHeight();
    scheduleDelayedItemsLayout();
    executeDelayedItemsLayout();
    updateGeometries();
    verticalScrollBar()->setValue(qRound(row * rowHeight() - y));
    viewport()->update();
}

void KisStudioHistoryList::scrollContentsBy(int dx, int dy)
{
    QListView::scrollContentsBy(dx, dy);
    // names stay in sight and the row under the pointer changes, which moving the pixels can't show
    if (m_hovered >= 0) m_hovered = rowAt(viewport()->mapFromGlobal(QCursor::pos()).y());
    viewport()->update();
}
