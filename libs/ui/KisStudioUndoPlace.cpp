/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioUndoPlace.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <QtMath>

#include <KisModernStyle.h>
#include <kis_image.h>

#include "KisMainWindow.h"
#include "KisStudioGlass.h"
#include "KisStudioLayout.h"
#include "KisStudioMotion.h"
#include "KisStudioViewGlide.h"
#include "KisView.h"
#include "canvas/kis_canvas2.h"
#include "canvas/kis_coordinates_converter.h"

namespace
{

/// The image reports a step's changes in pieces: they are all in once none came for this long
constexpr int settled = 150;
/// A step that has changed nothing by now (a hidden layer, a name) has no place
constexpr int patience = 1500;
constexpr int stays = 3000;
/// Less than this of it in view, in widget pixels, is out of sight
constexpr qreal glimpse = 12;
constexpr int side = 36;

class Arrow : public QWidget
{
public:
    explicit Arrow(QWidget *area)
        : QWidget(area)
    {
        setObjectName(QStringLiteral("studioUndoArrow"));
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(side, side);
        hide();
        m_leave.setSingleShot(true);
        m_leave.setInterval(stays);
        connect(&m_leave, &QTimer::timeout, this, [this]() {
            if (underMouse()) m_leave.start();
            else KisStudioMotion::hideFaded(this);
        });
    }

    /// Points from the middle of what is seen to \p rect of the image
    void point(KisView *view, const QRect &rect)
    {
        m_view = view;
        m_rect = rect;
        QWidget *canvas = view->canvasBase()->canvasWidget();
        const KisCoordinatesConverter *converter = view->canvasBase()->coordinatesConverter();
        const QPoint corner = canvas->mapTo(parentWidget(), QPoint());
        const QRectF seen = converter->unobscuredWidgetRect().translated(corner);
        const QPointF way = converter->imageToWidget(QRectF(rect).center()) + corner - seen.center();
        m_angle = qRadiansToDegrees(std::atan2(way.y(), way.x()));
        // along that line, just inside the edge
        const qreal inset = side / 2.0 + KisModernStyle::space4;
        const qreal across = qAbs(way.x()) > 1e-6 ? (seen.width() / 2 - inset) / qAbs(way.x()) : 1e9;
        const qreal down = qAbs(way.y()) > 1e-6 ? (seen.height() / 2 - inset) / qAbs(way.y()) : 1e9;
        const QPointF middle = seen.center() + way * qMax(0.0, qMin(across, down));
        const QRect wanted((middle - QPointF(side, side) / 2).toPoint(), size());
        move(KisStudioLayout::clearOfOthers(this, wanted, parentWidget()->rect()).topLeft());
        KisStudioMotion::stopFade(this);
        show();
        KisStudioLayout::keepAbove(this, KisStudioLayout::Level::Floating);
        update();
        m_leave.start();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const QPainterPath shape = KisStudioGlass::paint(painter, this, box, KisModernStyle::cardRadius);
        QColor ink = palette().color(QPalette::WindowText);
        QColor border = ink;
        border.setAlphaF(0.14);
        KisStudioGlass::paintBorder(painter, this, shape, border);
        if (underMouse()) {
            QColor lit = ink;
            lit.setAlphaF(0.1);
            painter.fillPath(shape, lit);
        }
        painter.translate(box.center());
        painter.rotate(m_angle);
        painter.setPen(QPen(ink, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawLine(QPointF(-7, 0), QPointF(7, 0));
        painter.drawPolyline(QPolygonF() << QPointF(1.5, -5.5) << QPointF(7, 0) << QPointF(1.5, 5.5));
    }

    void mousePressEvent(QMouseEvent *event) override { event->accept(); }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        event->accept();
        if (event->button() != Qt::LeftButton || !rect().contains(event->pos())) return;
        m_leave.stop();
        hide();
        if (!m_view) return;
        KisStudioViewGlide::Place place = KisStudioViewGlide::placeOf(m_view);
        place.mode = KoZoomMode::ZOOM_CONSTANT;
        place.middle = QRectF(m_rect).center();
        KisStudioViewGlide::goTo(m_view, place);
    }

private:
    QPointer<KisView> m_view;
    QRect m_rect;
    qreal m_angle {0};
    QTimer m_leave;
};

Arrow *arrowOf(KisView *view, bool make)
{
    QWidget *area = view->mainWindow() ? view->mainWindow()->centralWidget() : nullptr;
    if (!area) return nullptr;
    auto *arrow = static_cast<Arrow *>(area->findChild<QWidget *>(QStringLiteral("studioUndoArrow"), Qt::FindDirectChildrenOnly));
    return arrow || !make ? arrow : new Arrow(area);
}

/// Gathers what one step changes in the image
class Watch : public QObject
{
public:
    explicit Watch(KisView *view)
        : QObject(view)
        , m_view(view)
    {
        setObjectName(QStringLiteral("studioUndoWatch"));
        m_quiet.setSingleShot(true);
        connect(&m_quiet, &QTimer::timeout, this, [this]() {
            disconnect(m_updates);
            show();
        });
    }

    void begin()
    {
        disconnect(m_updates);
        m_rect = QRect();
        m_updates = connect(m_view->image().data(), &KisImage::sigImageUpdated, this, [this](const QRect &rect) {
            m_rect |= rect;
            m_quiet.start(settled);
        }, Qt::QueuedConnection);
        m_quiet.start(patience);
    }

private:
    void show()
    {
        KisStudioUndoPlace::point(m_view, m_rect);
    }

    KisView *m_view;
    QRect m_rect;
    QTimer m_quiet;
    QMetaObject::Connection m_updates;
};

} // namespace

void KisStudioUndoPlace::watch(KisView *view)
{
    if (!view || !view->image() || !view->canvasBase() || !KisStudioLayout::isEnabledInConfig()) return;
    auto *watch = static_cast<Watch *>(view->findChild<QObject *>(QStringLiteral("studioUndoWatch"), Qt::FindDirectChildrenOnly));
    if (!watch) watch = new Watch(view);
    watch->begin();
}

void KisStudioUndoPlace::point(KisView *view, const QRect &rect)
{
    KisCanvas2 *canvas = view ? view->canvasBase() : nullptr;
    if (!canvas || !view->image() || !view->isVisible()) return;
    const QRect there = rect & view->image()->bounds();
    const KisCoordinatesConverter *converter = canvas->coordinatesConverter();
    const QRectF shown = converter->imageToWidget(QRectF(there));
    const QRectF seen = shown & converter->unobscuredWidgetRect();
    const bool hidden = !there.isEmpty() && (seen.width() < qMin(glimpse, shown.width()) || seen.height() < qMin(glimpse, shown.height()));
    if (hidden && !canvas->wrapAroundViewingMode()) {
        if (Arrow *arrow = arrowOf(view, true)) arrow->point(view, there);
    } else if (Arrow *arrow = arrowOf(view, false)) {
        if (arrow->isVisible()) KisStudioMotion::hideFaded(arrow);
    }
}
