/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "OverviewLive.h"

#include <QApplication>
#include <QImage>
#include <QPainter>
#include <QThreadPool>

#include <KisDisplayConfig.h>
#include <kis_canvas2.h>
#include <kis_display_color_converter.h>
#include <kis_image.h>
#include <kis_paint_device.h>
#include <kis_filter_strategy.h>
#include <kis_transform_worker.h>
#include <KoUpdater.h>

#include "overviewwidget.h"

namespace {
/// How often a part is made while the image keeps changing
constexpr int interval = 50;
}

OverviewLive::OverviewLive(OverviewWidget *widget)
    : QObject(widget)
    , m_widget(widget)
    , m_compressor(interval, KisSignalCompressor::FIRST_ACTIVE, this)
{
    connect(&m_compressor, &KisSignalCompressor::timeout, this, [this]() { start(); });
}

void OverviewLive::setCanvas(KisCanvas2 *canvas)
{
    disconnect(m_updated);
    m_canvas = canvas;
    m_dirty = QRect();
    if (!canvas || !canvas->image()) return;
    // reported from the image's own threads: queued to this one
    m_updated = connect(canvas->image().data(), &KisImage::sigImageUpdated, this, [this](const QRect &rect) {
        m_dirty |= rect;
        // a change over much of it (a layer's opacity), not dabs beside a stroke, which only add
        const QRect over = rect & m_reading;
        if (m_busy && qint64(over.width()) * over.height() * 4 >= qint64(m_reading.width()) * m_reading.height()) m_torn = true;
        m_compressor.start();
    });
}

void OverviewLive::start()
{
    if (m_busy || m_dirty.isEmpty() || !m_canvas || !m_canvas->image() || !m_widget->isVisible()) return;
    KisImageSP image = m_canvas->image();
    // the picture as Krita's update last made it, in its own pixels; until there is one, nothing to add to
    const QSize thumbnail = m_widget->m_pixmap.size();
    if (m_widget->m_pixmapImage.data() != image.data()) return;
    const QRect bounds = image->bounds();
    if (thumbnail.isEmpty() || bounds.isEmpty()) return;

    const qreal sx = qreal(thumbnail.width()) / bounds.width();
    const qreal sy = qreal(thumbnail.height()) / bounds.height();
    const QRectF changed = m_dirty.translated(-bounds.topLeft());
    const QRect whole(QPoint(), thumbnail);
    // a pixel around it, as the downscale spreads; made from a little more, so its edge pixels aren't half empty
    const QRect target = QRectF(changed.x() * sx, changed.y() * sy, changed.width() * sx, changed.height() * sy)
                             .toAlignedRect().adjusted(-1, -1, 1, 1) & whole;
    // Lanczos reaches three pixels out: a part made from less would differ at its edge from the whole picture
    const QRect sampled = target.adjusted(-4, -4, 4, 4) & whole;
    if (target.isEmpty()) {
        m_dirty = QRect();
        return;
    }
    // what the part reads, with Lanczos' reach, in image pixels
    m_reading = QRectF(sampled.x() / sx, sampled.y() / sy, sampled.width() / sx, sampled.height() / sy).toAlignedRect().translated(bounds.topLeft());
    m_dirty = QRect();
    m_torn = false;
    m_busy = true;
    const KisDisplayConfig config = m_canvas->displayColorConverter()->displayConfig();
    KisPaintDeviceSP projection = image->projection();
    QPointer<OverviewLive> self(this);
    KisImageWSP made(image);
    const bool pixelArt = m_widget->isPixelArt();
    QThreadPool::globalInstance()->start([self, made, projection, bounds, thumbnail, target, sampled, config, pixelArt]() {
        // made as Krita makes the whole picture (KisImageThumbnailStrokeStrategy), so the two match when it lands
        QSize oversampled = thumbnail * 2;
        if (oversampled.width() > bounds.width() || oversampled.height() > bounds.height()) {
            oversampled.scale(bounds.size(), Qt::KeepAspectRatio);
        }
        const qreal xscale = qreal(thumbnail.width()) / oversampled.width();
        const qreal yscale = qreal(thumbnail.height()) / oversampled.height();
        const QRect read = QRectF(sampled.x() / xscale, sampled.y() / yscale, sampled.width() / xscale, sampled.height() / yscale)
                               .toAlignedRect() & QRect(QPoint(), oversampled);
        KisPaintDeviceSP part = projection->createThumbnailDeviceOversampled(oversampled.width(), oversampled.height(), 1, bounds, read);
        KoDummyUpdaterHolder updaterHolder;
        KisTransformWorker worker(part, xscale, yscale, 0.0, 0.0, 0.0, 0.0, 0.0, updaterHolder.updater(),
                                  KisFilterStrategyRegistry::instance()->value(pixelArt ? QStringLiteral("Box") : QStringLiteral("Lanczos3")));
        worker.run();
        const QImage picture = part->convertToQImage(config.profile, target, config.intent, config.conversionFlags);
        QMetaObject::invokeMethod(qApp, [self, made, picture, target, thumbnail]() {
            if (!self) return;
            self->m_busy = false;
            QPixmap &pixmap = self->m_widget->m_pixmap;
            // made again meanwhile at another size, or of another image: Krita's update has it
            // a part read while the image changed under it may be half old and half new, a flicker: the next one
            // replaces it, so it isn't shown
            if (!self->m_torn && pixmap.size() == thumbnail && self->m_widget->m_pixmapImage.data() == made.data() && !picture.isNull()) {
                QPainter painter(&pixmap);
                painter.setCompositionMode(QPainter::CompositionMode_Source);
                painter.drawImage(target.topLeft(), picture);
                painter.end();
                self->m_widget->update();
            }
            if (!self->m_dirty.isEmpty()) self->m_compressor.start();
        }, Qt::QueuedConnection);
    });
}
