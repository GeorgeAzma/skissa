/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisSelectionEdgePicture.h"

#include <QFutureWatcher>
#include <QPainter>
#include <QtConcurrent>

#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
/// More pieces than this are stroked slower than a frame lasts
constexpr int mostPieces = 4000;
/// How far outside the edge its shadow reaches, in screen pixels
constexpr float reach = 40;
constexpr int stepsPerPixel = 16;

/// The edge's color \p distance screen pixels from it, premultiplied: as the strokes KisSelectionDecoration draws
QRgb colorAt(float distance, bool outside)
{
    auto covered = [distance](float width) { return qBound(0.0f, width / 2 - distance + 0.5f, 1.0f); };
    float clear = 1;
    // five faint strokes one over the other, their steps smoothed
    if (outside && distance < reach) clear = std::pow(1 - 20 / 255.0f, 5 * (1 - std::sqrt(distance / reach)));
    clear *= 1 - covered(3.25f) * 110 / 255;
    const float light = covered(1.25f) * 235 / 255;
    const int white = qRound(light * 255);
    return qRgba(white, white, white, qBound(white, qRound((light + (1 - clear) * (1 - light)) * 255), 255));
}
}

KisSelectionEdgePicture::KisSelectionEdgePicture(QObject *parent)
    : QObject(parent)
{
}

bool KisSelectionEdgePicture::needed(const QPainterPath &outline)
{
    return outline.elementCount() > mostPieces;
}

void KisSelectionEdgePicture::setOutline(const QPainterPath &outline)
{
    // a path of its own for the thread: reading one works out its bounds, which two threads can't do at once
    auto own = std::make_shared<QPainterPath>();
    own->addPath(outline);
    own->setFillRule(Qt::OddEvenFill);
    m_outline = own;
    m_wanted.outline++;
    m_picture = QImage();
}

void KisSelectionEdgePicture::draw(QPainter &gc, const QTransform &imageToWidget, const QSize &size, qreal pixelRatio)
{
    m_wanted.transform = imageToWidget;
    m_wanted.size = size;
    m_wanted.pixelRatio = pixelRatio;
    if (!m_picture.isNull()) {
        gc.save();
        const bool moved = !(m_shown == m_wanted);
        gc.setRenderHint(QPainter::SmoothPixmapTransform, moved);
        gc.setTransform(moved ? m_shown.transform.inverted() * imageToWidget : QTransform());
        gc.drawImage(QPointF(), m_picture);
        gc.restore();
    }
    make();
}

void KisSelectionEdgePicture::make()
{
    if (m_making || !m_outline || m_wanted.size.isEmpty() || (!m_picture.isNull() && m_shown == m_wanted)) return;
    m_making = true;
    const View view = m_wanted;
    auto *watcher = new QFutureWatcher<QImage>(this);
    connect(watcher, &QFutureWatcher<QImage>::finished, this, [this, watcher, view]() {
        m_making = false;
        if (view.outline == m_wanted.outline) {
            m_picture = watcher->result();
            m_shown = view;
        }
        watcher->deleteLater();
        // drawn again, it asks for the next one if the view moved on
        Q_EMIT made();
    });
    watcher->setFuture(QtConcurrent::run([outline = m_outline, view]() { return render(*outline, view); }));
}

QImage KisSelectionEdgePicture::render(const QPainterPath &outline, const View &view)
{
    const int margin = int(reach) + 1;
    const int w = int(std::ceil(view.size.width() * view.pixelRatio)) + 2 * margin;
    const int h = int(std::ceil(view.size.height() * view.pixelRatio)) + 2 * margin;

    // what is selected, as the screen's pixels are covered by it
    QImage covered(w, h, QImage::Format_ARGB32_Premultiplied);
    if (covered.isNull()) return QImage();
    covered.fill(Qt::transparent);
    {
        QPainter painter(&covered);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setTransform(view.transform * QTransform::fromScale(view.pixelRatio, view.pixelRatio) * QTransform::fromTranslate(margin, margin));
        painter.fillPath(outline, Qt::white);
    }

    std::vector<uchar> inside(size_t(w) * h);
    // specks smaller than a pixel show too
    for (int y = 0; y < h; y++) {
        const QRgb *row = reinterpret_cast<const QRgb *>(covered.constScanLine(y));
        for (int x = 0; x < w; x++) inside[size_t(y) * w + x] = qAlpha(row[x]) > 50;
    }
    // how far each pixel is from the nearest one the edge runs through, handed from neighbor to neighbor in two sweeps
    struct Step {
        short x;
        short y;
        int length2() const { return int(x) * x + int(y) * y; }
    };
    constexpr Step far {10000, 10000};
    std::vector<Step> nearest(size_t(w) * h, far);
    std::vector<float> within(size_t(w) * h, 0.0f);
    for (int y = 1; y < h - 1; y++) {
        const QRgb *row = reinterpret_cast<const QRgb *>(covered.constScanLine(y));
        for (int x = 1; x < w - 1; x++) {
            const size_t i = size_t(y) * w + x;
            const uchar in = inside[i];
            if (inside[i - 1] == in && inside[i + 1] == in && inside[i - w] == in && inside[i + w] == in) continue;
            nearest[i] = {0, 0};
            within[i] = std::abs(qAlpha(row[x]) / 255.0f - 0.5f);
        }
    }
    const auto take = [&nearest, w](size_t i, int dx, int dy) {
        Step step = nearest[i + ptrdiff_t(dy) * w + dx];
        if (step.x == far.x) return;
        step.x = short(step.x + dx);
        step.y = short(step.y + dy);
        if (step.length2() < nearest[i].length2()) nearest[i] = step;
    };
    for (int y = 1; y < h - 1; y++) {
        const size_t line = size_t(y) * w;
        for (int x = 1; x < w - 1; x++) {
            take(line + x, -1, 0);
            take(line + x, 0, -1);
            take(line + x, -1, -1);
            take(line + x, 1, -1);
        }
        for (int x = w - 2; x > 0; x--) take(line + x, 1, 0);
    }
    for (int y = h - 2; y > 0; y--) {
        const size_t line = size_t(y) * w;
        for (int x = w - 2; x > 0; x--) {
            take(line + x, 1, 0);
            take(line + x, 0, 1);
            take(line + x, 1, 1);
            take(line + x, -1, 1);
        }
        for (int x = 1; x < w - 1; x++) take(line + x, -1, 0);
    }

    const int steps = int((reach + 1) * stepsPerPixel) + 1;
    std::vector<QRgb> colors[2];
    for (int outside = 0; outside < 2; outside++) {
        for (int i = 0; i < steps; i++) {
            colors[outside].push_back(colorAt(float(i) / stepsPerPixel / float(view.pixelRatio), outside));
        }
    }
    QImage picture(w - 2 * margin, h - 2 * margin, QImage::Format_ARGB32_Premultiplied);
    if (picture.isNull()) return QImage();
    for (int y = 0; y < picture.height(); y++) {
        QRgb *row = reinterpret_cast<QRgb *>(picture.scanLine(y));
        for (int x = 0; x < picture.width(); x++) {
            const size_t i = size_t(y + margin) * w + x + margin;
            const float at = (std::sqrt(float(nearest[i].length2())) + within[i]) * stepsPerPixel;
            row[x] = at < steps ? colors[inside[i] ? 0 : 1][size_t(at)] : 0;
        }
    }
    picture.setDevicePixelRatio(view.pixelRatio);
    return picture;
}
