/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOVIEWGLIDE_H
#define KISSTUDIOVIEWGLIDE_H

#include <QPointF>

#include <functional>

#include <KoZoomMode.h>

#include "kritaui_export.h"

class KisView;

/**
 * Takes the view from one place in the picture to another in one movement, so the eye keeps where it is. Anything else
 * that moves the view meanwhile (a pan, the wheel) takes over from it.
 */
namespace KisStudioViewGlide
{

/// Where a view looks
struct Place {
    KoZoomMode::Mode mode {KoZoomMode::ZOOM_CONSTANT};
    qreal zoom {1.0};
    qreal rotation {0.0};
    /// The point of the image, in its pixels, in the middle of what the panels leave free
    QPointF middle;
};

/// Where \p view looks, or is on its way to
KRITAUI_EXPORT Place placeOf(KisView *view);
KRITAUI_EXPORT bool isAt(KisView *view, const Place &place);
KRITAUI_EXPORT void goTo(KisView *view, const Place &place);
/// Glides to where \p change, which moves the view at once, takes it
KRITAUI_EXPORT void glide(KisView *view, const std::function<void()> &change);

}

#endif
