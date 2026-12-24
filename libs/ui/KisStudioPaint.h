/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOPAINT_H
#define KISSTUDIOPAINT_H

#include <functional>

#include <KoResource.h>
#include <QWidget>
#include <kis_types.h>

#include "kritaui_export.h"

class KisCanvasResourceProvider;
class KisStudioChips;
class KoCanvasResourceProvider;
class QScrollArea;

/**
 * What is painted with: the current color, or the current pattern or gradient in its place, until a color is picked.
 * Brushes take it for their strokes only: the preset keeps its own source, and one with a source of its own keeps that.
 */
namespace KisStudioPaint
{
enum Kind { Color, Pattern, Gradient };

/// The canvas resource that holds the kind
constexpr int resourceKey = 9100;

KRITAUI_EXPORT Kind kind(const KoCanvasResourceProvider *resources);
KRITAUI_EXPORT void setKind(KoCanvasResourceProvider *resources, Kind kind);
/// Paints with \p resource, a pattern or a gradient
KRITAUI_EXPORT void use(KisCanvasResourceProvider *provider, KoResourceSP resource);
/// The pattern or the gradient painted with; null while it is the color
KRITAUI_EXPORT KoResourceSP current(const KoCanvasResourceProvider *resources);
/// Whether \p preset can paint with something other than the plain color
KRITAUI_EXPORT bool takenBy(KisPaintOpPresetSP preset);
/// Makes \p preset, a stroke's own copy, paint with \p kind; whether it does
bool applyTo(KisPaintOpPresetSP preset, Kind kind);
/// \p resource as a swatch filling \p shape
KRITAUI_EXPORT void paint(QPainter &painter, const QPainterPath &shape, KoResourceSP resource);
/// Drags \p resource from \p source
KRITAUI_EXPORT void startDrag(QWidget *source, KoResourceSP resource);
/// Opens the choice of color, pattern or gradient beside \p anchor; \p chosen is told what was picked
KRITAUI_EXPORT void openPicker(QWidget *anchor, KisCanvasResourceProvider *provider, const std::function<void(Kind)> &chosen);
}

/// The patterns or the gradients there are, as swatches: a click paints with one, a drag drops it
class KRITAUI_EXPORT KisStudioPaintGrid : public QWidget
{
    Q_OBJECT
public:
    explicit KisStudioPaintGrid(QWidget *parent);
    ~KisStudioPaintGrid() override;

    void show(KisStudioPaint::Kind kind);
    void setCurrent(KoResourceSP resource);
    /// How tall it is with every swatch shown
    int fullHeight() const;

Q_SIGNALS:
    void picked(KoResourceSP resource);

private:
    class Swatches;
    void refreshActions();

    KisStudioPaint::Kind m_kind {KisStudioPaint::Color};
    QScrollArea *m_scroll;
    Swatches *m_swatches;
    KisStudioChips *m_actions;
};

#endif // KISSTUDIOPAINT_H
