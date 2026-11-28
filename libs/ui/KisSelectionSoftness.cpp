/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisSelectionSoftness.h"

#include <QCoreApplication>
#include <QPointer>

#include <kis_image.h>
#include <kis_pixel_selection.h>
#include <kis_selection.h>
#include <kis_spontaneous_job.h>

namespace {

class SoftBandJob : public KisSpontaneousJob
{
public:
    SoftBandJob(KisSelectionSP selection, const QColor &color, QObject *receiver,
                const std::function<void(const QImage &, const QTransform &)> &done)
        : m_selection(selection), m_color(color), m_receiver(receiver), m_done(done)
    {
    }

    bool overrides(const KisSpontaneousJob *otherJob) override
    {
        return dynamic_cast<const SoftBandJob *>(otherJob);
    }

    void run() override
    {
        QImage band;
        QTransform at;
        KisPixelSelectionSP pixels = m_selection->pixelSelection();
        const QRect rc = pixels ? pixels->selectedExactRect() : QRect();
        if (!rc.isEmpty()) {
            // a big selection is read smaller: the veil is a hint, not the pixels
            const int largest = 1500;
            KisPaintDeviceSP source = pixels;
            QRect read = rc;
            at = QTransform::fromTranslate(rc.x(), rc.y());
            if (rc.width() > largest || rc.height() > largest) {
                const qreal factor = qreal(largest) / qMax(rc.width(), rc.height());
                read = QRect(0, 0, qMax(1, qRound(rc.width() * factor)), qMax(1, qRound(rc.height() * factor)));
                source = pixels->createThumbnailDevice(read.width(), read.height(), rc);
                at = QTransform::fromScale(qreal(rc.width()) / read.width(), qreal(rc.height()) / read.height()) * at;
            }
            QImage image(read.size(), QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::transparent);
            bool soft = false;
            const int w = read.width();
            const int h = read.height();
            QByteArray values(w * h, 0);
            source->readBytes(reinterpret_cast<quint8 *>(values.data()), read);
            auto at = [&](int x, int y) -> int {
                return x < 0 || y < 0 || x >= w || y >= h ? 0 : quint8(values[y * w + x]);
            };
            for (int y = 0; y < h; y++) {
                for (int x = 0; x < w; x++) {
                    const int selected = at(x, y);
                    if (selected == 0 || selected == MAX_SELECTED) continue;
                    // a smoothed hard edge jumps most of the way to a neighbour; a soft one fades over pixels
                    const int jump = qMax(qMax(qAbs(selected - at(x - 1, y)), qAbs(selected - at(x + 1, y))),
                                          qMax(qAbs(selected - at(x, y - 1)), qAbs(selected - at(x, y + 1))));
                    if (jump >= 100) continue;
                    soft = true;
                    // clear where nearly selected, deepest where it is about to end
                    const qreal veil = 0.55 * (MAX_SELECTED - selected) / qreal(MAX_SELECTED);
                    image.setPixel(x, y, qPremultiply(qRgba(m_color.red(), m_color.green(), m_color.blue(), qRound(255 * veil))));
                }
            }
            if (soft) band = image;
        }
        // checked on the GUI thread, where the receiver may have gone
        const QPointer<QObject> receiver = m_receiver;
        const auto done = m_done;
        QMetaObject::invokeMethod(qApp, [receiver, done, band, at]() {
            if (receiver) done(band, at);
        }, Qt::QueuedConnection);
    }

    int levelOfDetail() const override
    {
        return 0;
    }

    QString debugName() const override
    {
        return QStringLiteral("SoftBandJob");
    }

private:
    KisSelectionSP m_selection;
    QColor m_color;
    QPointer<QObject> m_receiver;
    std::function<void(const QImage &, const QTransform &)> m_done;
};

}

void KisSelectionSoftness::start(KisImageSP image, KisSelectionSP selection, const QColor &color, QObject *receiver,
                                 const std::function<void(const QImage &, const QTransform &)> &done)
{
    if (!image || !selection) return;
    image->addSpontaneousJob(new SoftBandJob(selection, color, receiver, done));
}
