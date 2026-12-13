/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioPeek.h"

#include <QAction>
#include <QApplication>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QPainter>
#include <QPointer>
#include <QTimer>

#include <QThreadPool>

#include <KisModernStyle.h>
#include <kis_canvas2.h>
#include <kis_canvas_decoration.h>
#include <kis_config.h>
#include <kis_coordinates_converter.h>
#include <kis_image.h>
#include <kis_paint_device.h>
#include <KisFrameRate.h>

namespace
{
class Springs : public QObject
{
public:
    QVector<QPointer<QAction>> actions;
    QPointer<QAction> pressed;
    int key {0};
    bool wasOn {false};
    QElapsedTimer held;

    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() != QEvent::ShortcutOverride && event->type() != QEvent::KeyRelease) return false;
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        if (event->type() == QEvent::ShortcutOverride) {
            // held, the key repeats: the switch turns once
            if (keyEvent->isAutoRepeat()) {
                if (keyEvent->key() != key || !pressed) return false;
                keyEvent->accept();
                return true;
            }
            const QKeySequence sequence(int(keyEvent->modifiers() & ~Qt::KeypadModifier) | keyEvent->key());
            for (const QPointer<QAction> &action : qAsConst(actions)) {
                if (!action || !action->isEnabled() || action->shortcut() != sequence) continue;
                pressed = action;
                key = keyEvent->key();
                wasOn = action->isChecked();
                held.start();
                break;
            }
            return false;
        }
        if (keyEvent->isAutoRepeat() || keyEvent->key() != key) return false;
        key = 0;
        QPointer<QAction> action = pressed;
        pressed.clear();
        if (action && held.elapsed() >= KisModernStyle::holdInterval() && action->isChecked() != wasOn) action->trigger();
        return false;
    }
};

/// Box blurs \p image (premultiplied) three times along each axis, close to a gaussian
void blur(QImage &image, int radius)
{
    const int w = image.width();
    const int h = image.height();
    QVector<QRgb> line(qMax(w, h));
    auto pass = [&](QRgb *start, int count, int stride) {
        for (int i = 0; i < count; i++) line[i] = start[i * stride];
        const int span = 2 * radius + 1;
        int sum[4] = {0, 0, 0, 0};
        auto at = [&](int i) { return line[qBound(0, i, count - 1)]; };
        for (int i = -radius; i <= radius; i++) {
            const QRgb c = at(i);
            sum[0] += qAlpha(c); sum[1] += qRed(c); sum[2] += qGreen(c); sum[3] += qBlue(c);
        }
        for (int i = 0; i < count; i++) {
            start[i * stride] = qRgba(sum[1] / span, sum[2] / span, sum[3] / span, sum[0] / span);
            const QRgb in = at(i + radius + 1);
            const QRgb out = at(i - radius);
            sum[0] += qAlpha(in) - qAlpha(out); sum[1] += qRed(in) - qRed(out);
            sum[2] += qGreen(in) - qGreen(out); sum[3] += qBlue(in) - qBlue(out);
        }
    };
    QRgb *bits = reinterpret_cast<QRgb *>(image.bits());
    for (int times = 0; times < 3; times++) {
        for (int y = 0; y < h; y++) pass(bits + y * w, w, 1);
        for (int x = 0; x < w; x++) pass(bits + x, h, w);
    }
}

/// The picture blurred, drawn by the canvas under every other decoration and under the glass, so it follows the view
/// as the canvas does; the picture itself is read again on a worker thread now and then
class Squint : public KisCanvasDecoration
{
public:
    static QString id() { return QStringLiteral("studio_squint"); }

    explicit Squint(KisCanvas2 *canvas)
        : KisCanvasDecoration(id(), canvas->imageView())
        , m_canvas(canvas)
    {
        setPriority(-1000);
        m_watch.setInterval(50);
        QObject::connect(&m_watch, &QTimer::timeout, this, [this]() {
            if (!m_canvas || m_busy) return;
            if (m_sinceRead.elapsed() < 60) return;
            // the image goes before the canvas when a view closes
            const KisImageSP image = m_canvas->image();
            if (!image) return;
            const KisCoordinatesConverter *converter = m_canvas->coordinatesConverter();
            const QRect rect = converter->widgetRectInImagePixels().toAlignedRect() & image->bounds();
            const qreal shownSize = converter->imageToWidgetTransform().mapRect(QRectF(rect)).size().width();
            // read again when the image changed, or the view shows another part or at another size
            const bool moved = rect != m_rect || qAbs(shownSize - m_shownSize) > 0.5;
            if (m_dirty || moved) refresh();
        });
        m_fadeTick.setInterval(KisFrameRate::frameMs());
        QObject::connect(&m_fadeTick, &QTimer::timeout, this, [this]() {
            if (m_fade.elapsed() >= KisModernStyle::changeDuration) {
                m_fadeTick.stop();
                m_previous = QImage();
            }
            if (m_canvas) m_canvas->updateCanvas();
        });
        QObject::connect(canvas->image().data(), &KisImage::sigImageUpdated, this, [this]() { m_dirty = true; });
    }

    void start()
    {
        KisConfig config(true);
        const QColor a = config.checkersColor1();
        const QColor b = config.checkersColor2();
        m_checkers = QColor((a.red() + b.red()) / 2, (a.green() + b.green()) / 2, (a.blue() + b.blue()) / 2);
        refresh();
        setVisible(true);
        m_watch.start();
    }

    void stop()
    {
        m_watch.stop();
        m_fadeTick.stop();
        setVisible(false);
        m_picture = QImage();
        m_previous = QImage();
        if (m_canvas) m_canvas->updateCanvas();
    }

protected:
    void drawDecoration(QPainter &gc, const QRectF &, const KisCoordinatesConverter *converter, KisCanvas2 *) override
    {
        if (m_picture.isNull()) return;
        gc.save();
        gc.setTransform(converter->imageToWidgetTransform());
        gc.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const qreal fade = m_previous.isNull() ? 1.0 : KisModernStyle::motionCurve().valueForProgress(qMin<qreal>(1.0, m_fade.elapsed() / qreal(KisModernStyle::changeDuration)));
        if (fade < 1.0) {
            gc.drawImage(QRectF(m_previousRect), m_previous);
            gc.setOpacity(fade);
        }
        // blurred and over the checkers already: the GPU's smooth stretch is enough
        gc.drawImage(QRectF(m_pictureRect), m_picture);
        gc.restore();
    }

private:
    void refresh()
    {
        if (!m_canvas || m_busy) return;
        m_dirty = false;
        m_sinceRead.restart();
        const KisCoordinatesConverter *converter = m_canvas->coordinatesConverter();
        KisImageSP image = m_canvas->image();
        m_rect = converter->widgetRectInImagePixels().toAlignedRect() & image->bounds();
        const QRectF shown = converter->imageToWidgetTransform().mapRect(QRectF(m_rect));
        m_shownSize = shown.width();
        if (m_rect.isEmpty()) {
            m_picture = QImage();
            m_canvas->updateCanvas();
            return;
        }
        // a fifth of the view across: big shapes and values, little detail
        const int across = qMax(8, int(qMax(shown.width(), shown.height()) / 5));
        // a margin around the view, so a zoom out or a pan shows the blur while the next one is read
        const QRect rect = m_rect.adjusted(-m_rect.width() / 4, -m_rect.height() / 4, m_rect.width() / 4, m_rect.height() / 4) & image->bounds();
        const int wide = qMax(8, across * 3 / 2);
        KisPaintDeviceSP projection = image->projection();
        m_busy = true;
        QPointer<KisCanvas2> canvas = m_canvas;
        QPointer<Squint> self(this);
        const QColor checkers = m_checkers;
        QThreadPool::globalInstance()->start([self, canvas, projection, wide, rect, checkers]() mutable {
            // read at three times the size and averaged down: nearest samples alone shimmer as the zoom changes
            // never more than the pixels there are: zoomed in far, a larger read comes back mostly empty
            QImage picture = projection->createThumbnailUncached(qMin(wide * 3, rect.width()), qMin(wide * 3, rect.height()), rect).convertToFormat(QImage::Format_ARGB32_Premultiplied);
            const QSize size = picture.size().scaled(QSize(wide, wide), Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
            // to the same size at any zoom, so the blur is as strong
            if (size != picture.size()) {
                picture = picture.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            }
            blur(picture, 3);
            // see-through parts over the checkers as they look from afar, so nothing sharp shows through; one opaque
            // picture, so a fade between two never lets the checkers' light through
            QImage opaque(picture.size(), QImage::Format_RGB32);
            opaque.fill(checkers);
            {
                QPainter painter(&opaque);
                painter.drawImage(0, 0, picture);
            }
            picture = opaque;
            QMetaObject::invokeMethod(qApp, [self, canvas, picture, rect]() {
                if (!self) return;
                Squint *squint = self.data();
                squint->m_busy = false;
                if (!squint->visible() || !canvas) return;
                // the new picture fades in over the last one
                if (!squint->m_picture.isNull()) {
                    squint->m_previous = squint->m_picture;
                    squint->m_previousRect = squint->m_pictureRect;
                    squint->m_fade.restart();
                    squint->m_fadeTick.start();
                }
                squint->m_picture = picture;
                squint->m_pictureRect = rect;
                canvas->updateCanvas();
            }, Qt::QueuedConnection);
        });
    }

    QPointer<KisCanvas2> m_canvas;
    QTimer m_watch;
    QElapsedTimer m_sinceRead;
    QColor m_checkers;
    /// The part of the image the view shows, as last read, and how wide it was shown then
    QRect m_rect;
    qreal m_shownSize {0};
    /// The picture drawn and where in the image it is
    QImage m_picture;
    QRect m_pictureRect;
    /// The picture before, fading out under the new one
    QImage m_previous;
    QRect m_previousRect;
    QElapsedTimer m_fade;
    QTimer m_fadeTick;
    bool m_dirty {false};
    bool m_busy {false};
};
} // namespace

void KisStudioPeek::springBack(QAction *action)
{
    static Springs *springs = nullptr;
    if (!springs) {
        springs = new Springs;
        qApp->installEventFilter(springs);
    }
    springs->actions.append(action);
}

void KisStudioPeek::setSquint(KisCanvas2 *canvas, bool on)
{
    if (!canvas || !canvas->imageView()) return;
    KisCanvasDecorationSP found = canvas->decoration(Squint::id());
    auto *squint = static_cast<Squint *>(found.data());
    if (!on) {
        if (squint) squint->stop();
        return;
    }
    if (!squint) {
        squint = new Squint(canvas);
        canvas->addDecoration(KisCanvasDecorationSP(squint));
    }
    squint->start();
}
