/*
 *  SPDX-FileCopyrightText: 2009 Cyrille Berger <cberger@cberger.net>
 *  SPDX-FileCopyrightText: 2014 Sven Langkamp <sven.langkamp@gmail.com>
 *
 *  SPDX-License-Identifier: LGPL-2.0-or-later
 */


#include "overviewwidget.h"

#include <QMouseEvent>
#include <QPainter>
#include <QCursor>

#include <KoCanvasController.h>

#include <kis_canvas2.h>
#include <KisViewManager.h>
#include <kis_image.h>
#include <kis_signal_compressor.h>
#include <kis_config.h>
#include <QApplication>
#include "KisImageThumbnailStrokeStrategy.h"
#include <kis_display_color_converter.h>
#include <KisMainWindow.h>
#include "KisIdleTasksManager.h"
#include <KisDisplayConfig.h>
#include "OverviewLive.h"
#include "kis_canvas_controller.h"
#include <KisModernStyle.h>
#include <QAction>
#include <QContextMenuEvent>
#include <KisMainWindow.h>
#include <kactioncollection.h>
#include <KoViewTransformStillPoint.h>
#include <kis_coordinates_converter.h>
#include <QtMath>
#include <cmath>


OverviewWidget::OverviewWidget(QWidget * parent)
    : KisWidgetWithIdleTask<QWidget>(parent)
    , m_dragging(false)
{
    setMouseTracking(true);
    // No context menu here. Setting this avoids long-presses from delaying
    // inputs or dismissing the palette, see KisLongPressEventFilter.cpp.
    setContextMenuPolicy(Qt::PreventContextMenu);
    KisConfig cfg(true);
    slotThemeChanged();
    recalculatePreviewDimensions();
    m_live = new OverviewLive(this);
}

OverviewWidget::~OverviewWidget()
{
}

void OverviewWidget::setCanvas(KisCanvas2 *canvas)
{
    if (m_canvas) {
        m_canvas->image()->disconnect(this);
        m_canvas->displayColorConverter()->disconnect(this);
    }

    KisWidgetWithIdleTask<QWidget>::setCanvas(canvas);
    m_live->setCanvas(m_canvas);

    if (m_canvas) {
        connect(m_canvas->displayColorConverter(), SIGNAL(displayConfigurationChanged()), SLOT(startUpdateCanvasProjection()));
        connect(m_canvas->canvasController()->proxyObject, SIGNAL(canvasStateChanged()), this, SLOT(update()), Qt::UniqueConnection);
        connect(m_canvas->viewManager()->mainWindow(), SIGNAL(themeChanged()), this, SLOT(slotThemeChanged()), Qt::UniqueConnection);
    }
}

void OverviewWidget::recalculatePreviewDimensions()
{
    if (!m_canvas || !m_canvas->image()) {
        return;
    }

    QSize imageSize(m_canvas->image()->bounds().size());

    const qreal hScale = 1.0 * this->width() / imageSize.width();
    const qreal vScale = 1.0 * this->height() / imageSize.height();

    m_previewScale = qMin(hScale, vScale);
    m_previewSize = imageSize * m_previewScale;
    m_previewOrigin = calculatePreviewOrigin(m_previewSize);

}

KisIdleTasksManager::TaskGuard OverviewWidget::registerIdleTask(KisCanvas2 *canvas)
{
    return
        canvas->viewManager()->idleTasksManager()->
        addIdleTaskWithGuard([this](KisImageSP image) {
            const KisDisplayConfig config = m_canvas->displayColorConverter()->displayConfig();

            // If the widget is presented on a device with a pixel ratio > 1.0, we must compensate for it
            // by increasing the thumbnail's resolution. Otherwise it will appear blurry.
            QSize thumbnailSize = m_previewSize * devicePixelRatioF();

            if ((thumbnailSize.width() > image->width()) || (thumbnailSize.height() > image->height())) {
                thumbnailSize.scale(image->size(), Qt::KeepAspectRatio);
            }

            KisImageThumbnailStrokeStrategy *strategy =
                new KisImageThumbnailStrokeStrategy(image->projection(), image->bounds(), thumbnailSize, isPixelArt(), config.profile, config.intent, config.conversionFlags);

            // a picture of an image left meanwhile is dropped: live parts of the new one would be painted over it
            KisImageWSP made(image);
            connect(strategy, &KisImageThumbnailStrokeStrategy::thumbnailUpdated, this, [this, made](QImage picture) {
                if (!m_canvas || m_canvas->image().data() != made.data()) return;
                m_pixmapImage = made;
                updateThumbnail(picture);
            });

            return strategy;
        });
}

void OverviewWidget::clearCachedState()
{
    m_pixmap = QPixmap();
    m_oldPixmap = QPixmap();
    m_pixmapImage = nullptr;
}

bool OverviewWidget::isPixelArt()
{
    return m_previewScale > 1;
}

QPointF OverviewWidget::calculatePreviewOrigin(QSize previewSize)
{
    return QPointF((width() - previewSize.width()) / 2.0f, (height() - previewSize.height()) / 2.0f);
}

QPolygonF OverviewWidget::previewPolygon()
{
    if (m_canvas) {
        const QRectF &canvasRect = QRectF(m_canvas->canvasWidget()->rect());
        return canvasToPreviewTransform().map(canvasRect);
    }
    return QPolygonF();
}

QTransform OverviewWidget::previewToCanvasTransform()
{
    QTransform previewToImage =
            QTransform::fromTranslate(-this->width() / 2.0, -this->height() / 2.0) *
            QTransform::fromScale(1.0 / m_previewScale, 1.0 / m_previewScale) *
            QTransform::fromTranslate(m_canvas->image()->width() / 2.0, m_canvas->image()->height() / 2.0);

    return previewToImage * m_canvas->coordinatesConverter()->imageToWidgetTransform();
}

QTransform OverviewWidget::canvasToPreviewTransform()
{
    return previewToCanvasTransform().inverted();
}

void OverviewWidget::startUpdateCanvasProjection()
{
    triggerCacheUpdate();
}

void OverviewWidget::resizeEvent(QResizeEvent *event)
{
    Q_UNUSED(event);
    if (m_canvas) {
        if (!m_oldPixmap.isNull()) {
            recalculatePreviewDimensions();
            m_pixmap = m_oldPixmap.scaled(m_previewSize, Qt::KeepAspectRatio, Qt::FastTransformation);
        }
        triggerCacheUpdate();
    }
}

void OverviewWidget::contextMenuEvent(QContextMenuEvent *event)
{
    event->accept();
}

namespace
{
/// Degrees turned per pixel dragged, and the pixels of travel each right angle holds
constexpr qreal turnPerPixel = 0.75;
constexpr qreal rightAngleHold = 12.0;
constexpr qreal quarterTravel = 90.0 / turnPerPixel + rightAngleHold;
}

qreal OverviewWidget::turnedBy(qreal angle, qreal travel)
{
    // travel and angle map both ways: a quarter turn is its turning plus the hold, centered on its right angle
    const bool square = qAbs(angle - std::round(angle / 90.0) * 90.0) < 0.01;
    const qreal quarters = square ? std::round(angle / 90.0) : std::floor(angle / 90.0);
    const qreal rest = angle - quarters * 90.0;
    const qreal start = quarters * quarterTravel + (square ? 0.0 : rightAngleHold / 2 + rest / turnPerPixel);
    const qreal at = start + travel;
    const qreal quarter = std::floor((at + rightAngleHold / 2) / quarterTravel);
    const qreal past = at - quarter * quarterTravel - rightAngleHold / 2;
    return quarter * 90.0 + qMax(0.0, past) * turnPerPixel;
}

void OverviewWidget::mousePressEvent(QMouseEvent* event)
{
    if (m_canvas && event->button() == Qt::RightButton) {
        m_turning = true;
        m_turned = false;
        m_turnPress = event->pos();
        if (auto *controller = dynamic_cast<KisCanvasController *>(m_canvas->canvasController())) {
            m_turnAngle = controller->rotation();
        }
        event->accept();
        return;
    }
    if (m_canvas) {
        QPointF previewPos = event->pos();

        if (!previewPolygon().containsPoint(previewPos, Qt::WindingFill)) {
            const QRect& canvasRect = m_canvas->canvasWidget()->rect();
            const QPointF newCanvasPos = previewToCanvasTransform().map(previewPos) -
                    QPointF(canvasRect.width() / 2.0f, canvasRect.height() / 2.0f);
            m_canvas->canvasController()->pan(newCanvasPos.toPoint());
        }
        m_lastPos = previewPos;
        m_dragging = true;
        Q_EMIT signalDraggingStarted();
    }
    event->accept();
    update();
}

void OverviewWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (m_turning && m_canvas) {
        if (!m_turned) {
            if ((event->pos() - m_turnPress).manhattanLength() < KisModernStyle::dragDistance(event)) return;
            // turning starts from here, without a jump
            m_turned = true;
            m_turnPress = event->pos();
        }
        // up or down turns the view smoothly; each right angle holds it for a few pixels, so it is met exactly
        const qreal target = turnedBy(m_turnAngle, m_turnPress.y() - event->pos().y());
        if (auto *controller = dynamic_cast<KisCanvasController *>(m_canvas->canvasController())) {
            qreal delta = std::fmod(target - controller->rotation(), 360.0);
            if (delta > 180.0) delta -= 360.0;
            if (delta < -180.0) delta += 360.0;
            if (qAbs(delta) > 0.01) controller->rotateCanvas(delta);
        }
        event->accept();
        return;
    }
    if (m_dragging) {
        QPointF previewPos = event->pos();
        const QPointF lastCanvasPos = previewToCanvasTransform().map(m_lastPos);
        const QPointF newCanvasPos = previewToCanvasTransform().map(event->pos());

        QPointF diff = newCanvasPos - lastCanvasPos;
        m_canvas->canvasController()->pan(diff.toPoint());
        m_lastPos = previewPos;
    }
    event->accept();
}

void OverviewWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_turning && event->button() == Qt::RightButton) {
        m_turning = false;
        if (!m_turned && m_canvas) {
            // the whole picture upright, and again: back to exactly where the view was (as F)
            KisMainWindow *window = m_canvas->viewManager()->mainWindow();
            if (QAction *whole = window ? window->actionCollection()->action(QStringLiteral("studio_fit_view")) : nullptr) whole->trigger();
            else if (auto *controller = dynamic_cast<KisCanvasController *>(m_canvas->canvasController())) controller->resetCanvasRotation();
        }
        event->accept();
        return;
    }
    if (m_dragging) {
        m_dragging = false;
        Q_EMIT signalDraggingFinished();
    }
    event->accept();
    update();
}

void OverviewWidget::wheelEvent(QWheelEvent* event)
{
    // the wheel zooms the view into the place pointed at: the box is the view, whatever moves or sizes it
    event->accept();
    if (!m_canvas) return;
    const int steps = KisModernStyle::wheelSteps(event, this);
    if (!steps) return;
    KoCanvasController *controller = m_canvas->canvasController();
    const QRectF view = m_canvas->canvasWidget()->rect();
    QPointF pointed = previewToCanvasTransform().map(event->position());
    if (!view.contains(pointed)) {
        controller->pan((pointed - view.center()).toPoint());
        pointed = view.center();
    }
    for (int i = 0; i < qAbs(steps); i++) {
        const KoViewTransformStillPoint still = m_canvas->coordinatesConverter()->makeWidgetStillPoint(pointed);
        if (steps > 0) controller->zoomIn(still);
        else controller->zoomOut(still);
    }
    update();
}

void OverviewWidget::updateThumbnail(QImage pixmap)
{
    m_pixmap = QPixmap::fromImage(pixmap);
    m_oldPixmap = m_pixmap.copy();
    update();
}

void OverviewWidget::slotThemeChanged()
{
    m_outlineColor = qApp->palette().color(QPalette::Highlight);
}


void OverviewWidget::paintEvent(QPaintEvent* event)
{
    QWidget::paintEvent(event);

    if (m_canvas) {
        recalculatePreviewDimensions();
        QPainter p(this);

        const QRectF previewRect = QRectF(m_previewOrigin, m_previewSize);
        p.drawPixmap(previewRect.toRect(), m_pixmap);

        QRect r = rect();
        QPolygonF outline;
        outline << r.topLeft() << r.topRight() << r.bottomRight() << r.bottomLeft();

        QPen pen;
        pen.setColor(m_outlineColor);
        pen.setStyle(Qt::DashLine);

        p.setPen(pen);
        p.drawPolygon(outline.intersected(previewPolygon()));

        pen.setStyle(Qt::SolidLine);
        p.setPen(pen);
        p.drawPolygon(previewPolygon());

    }
}


