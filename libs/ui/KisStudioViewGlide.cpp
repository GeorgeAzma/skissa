/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioViewGlide.h"

#include <QPointer>
#include <QVariantAnimation>

#include <KisModernStyle.h>
#include <KoViewTransformStillPoint.h>
#include <KoZoomState.h>

#include "KisView.h"
#include "canvas/kis_canvas2.h"
#include "canvas/kis_canvas_controller.h"
#include "canvas/kis_coordinates_converter.h"

#include <cmath>

namespace
{

using KisStudioViewGlide::Place;

const char *const gliderName = "studioViewGlider";

qreal turnBetween(qreal from, qreal to)
{
    return std::remainder(to - from, 360.0);
}

bool same(const Place &a, const Place &b)
{
    // the view lies on whole screen pixels, so its middle is known to about one of them
    const qreal pixel = 2.0 / qMax<qreal>(1e-6, qMin(a.zoom, b.zoom));
    const QPointF apart = a.middle - b.middle;
    return qAbs(a.zoom - b.zoom) <= 1e-3 * a.zoom && qAbs(turnBetween(a.rotation, b.rotation)) < 0.05
        && qAbs(apart.x()) <= pixel && qAbs(apart.y()) <= pixel;
}

bool canLook(KisView *view)
{
    return view && view->canvasBase() && view->canvasController() && view->image();
}

Place lookingAt(KisView *view)
{
    const KisCoordinatesConverter *converter = view->canvasBase()->coordinatesConverter();
    const KoZoomState zoom = view->canvasController()->zoomState();
    return {zoom.mode, zoom.zoom, converter->rotationAngle(), converter->widgetToImage(converter->widgetCenterPoint())};
}

void look(KisView *view, const Place &place)
{
    KisCanvasController *controller = view->canvasController();
    const KisCoordinatesConverter *converter = view->canvasBase()->coordinatesConverter();
    const qreal turn = turnBetween(converter->rotationAngle(), place.rotation);
    if (qAbs(turn) > 1e-6) controller->rotateCanvas(turn, converter->makeWidgetStillPoint(converter->widgetCenterPoint()));
    if (place.mode != KoZoomMode::ZOOM_CONSTANT) {
        // fitted: it stays so when the window's size changes
        controller->setZoom(place.mode, place.zoom);
        return;
    }
    controller->setZoom(KoZoomMode::ZOOM_CONSTANT, place.zoom,
                        KoViewTransformStillPoint(converter->imageToDocument(place.middle), converter->widgetCenterPoint()));
}

class Glider : public QVariantAnimation
{
public:
    Glider(KisView *view, const Place &from, const Place &to, const std::function<void()> &arrive)
        : QVariantAnimation(view)
        , m_view(view)
        , m_from(from)
        , m_to(to)
        , m_last(from)
        , m_arrive(arrive)
    {
        setObjectName(QLatin1String(gliderName));
        setStartValue(0.0);
        setEndValue(1.0);
        setDuration(KisModernStyle::enterDuration);
        setEasingCurve(KisModernStyle::motionCurve());
        connect(this, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) { step(value.toReal()); });
        connect(this, &QVariantAnimation::finished, this, [this]() {
            if (canLook(m_view) && same(lookingAt(m_view), m_last)) {
                m_arriving = true;
                const std::function<void()> arrive = m_arrive;
                arrive();
                m_arriving = false;
            }
            deleteLater();
        });
    }

    Place target() const { return m_to; }
    bool isOnItsWay() const { return state() == Running || m_arriving; }

private:
    void step(qreal share)
    {
        if (state() != Running || share >= 1.0) return;
        if (!canLook(m_view) || !same(lookingAt(m_view), m_last)) {
            // moved by hand: the hand has it
            stop();
            deleteLater();
            return;
        }
        Place next;
        next.zoom = m_from.zoom * std::pow(m_to.zoom / m_from.zoom, share);
        next.rotation = m_from.rotation + turnBetween(m_from.rotation, m_to.rotation) * share;
        // one point of the picture holds still while the rest grows from it: the middle then moves with the inverse of
        // the zoom
        const qreal widths = 1 / m_to.zoom - 1 / m_from.zoom;
        const qreal along = qAbs(widths) > 0.02 / m_from.zoom ? (1 / next.zoom - 1 / m_from.zoom) / widths : share;
        next.middle = m_from.middle + (m_to.middle - m_from.middle) * along;
        look(m_view, next);
        m_last = lookingAt(m_view);
    }

    QPointer<KisView> m_view;
    Place m_from;
    Place m_to;
    /// Where the last step left the view
    Place m_last;
    std::function<void()> m_arrive;
    bool m_arriving {false};
};

Glider *gliderOf(KisView *view)
{
    // one that has arrived or was stopped waits to be deleted
    for (QObject *child : view->children()) {
        if (child->objectName() != QLatin1String(gliderName)) continue;
        auto *glider = static_cast<Glider *>(child);
        if (glider->isOnItsWay()) return glider;
    }
    return nullptr;
}

} // namespace

namespace KisStudioViewGlide
{

Place placeOf(KisView *view)
{
    if (!canLook(view)) return Place();
    if (Glider *glider = gliderOf(view)) return glider->target();
    return lookingAt(view);
}

bool isAt(KisView *view, const Place &place)
{
    return canLook(view) && same(placeOf(view), place);
}

void goTo(KisView *view, const Place &place)
{
    QPointer<KisView> guarded = view;
    glide(view, [guarded, place]() {
        if (canLook(guarded)) look(guarded, place);
    });
}

void glide(KisView *view, const std::function<void()> &change)
{
    if (!canLook(view)) return;
    if (Glider *before = gliderOf(view)) {
        before->stop();
        before->deleteLater();
    }
    // nothing is painted before the glide's first step, so the place it goes to is taken by going there
    const Place from = lookingAt(view);
    change();
    if (!canLook(view) || !view->isVisible()) return;
    const Place to = lookingAt(view);
    if (same(from, to)) return;
    Place start = from;
    start.mode = KoZoomMode::ZOOM_CONSTANT;
    look(view, start);
    (new Glider(view, lookingAt(view), to, change))->start();
}

}
