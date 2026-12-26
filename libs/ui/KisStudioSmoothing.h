/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOSMOOTHING_H
#define KISSTUDIOSMOOTHING_H

#include <QObject>
#include <QRect>
#include <QVector>
#include <QWidget>

#include "kritaui_export.h"
#include "tool/KisSteadyLine.h"
#include "tool/kis_smoothing_options.h"

class KisMainWindow;
class KoCanvasBase;

/**
 * How steady the brush tool in use makes the line, as one amount, 0 (the pen's own line) to 1. The brush chip on the top bar shows it behind the brush's name
 * and dragging it changes it; the brush editor's Stroke tab (KisStudioStrokePage) has the rest.
 * Each brush keeps its own smoothing, in the fork's config by the brush's name.
 */
class KRITAUI_EXPORT KisStudioSmoothing : public QObject
{
    Q_OBJECT
public:
    static KisStudioSmoothing *instance();
    /// Keeps each brush's smoothing for \p mainWindow, and gives it back when the brush is picked
    static void watch(KisMainWindow *mainWindow);

    /// The smoothing of the brush tool in use in \p mainWindow's view; null when that tool has none
    static KisSmoothingOptionsSP options(KisMainWindow *mainWindow);
    /// The brush tool's smoothing in \p canvas's view, whichever tool is in use; null without one
    static KisSmoothingOptionsSP brushOptions(KoCanvasBase *canvas);
    /// 0 when off, up to 1; -1 without smoothing to show
    static qreal amount(KisMainWindow *mainWindow);
    static void setAmount(KisMainWindow *mainWindow, qreal amount);
    /// The amount as shown, "50%"
    static QString text(KisMainWindow *mainWindow);
    /// The smoothing kind, given to the tool so its own options follow
    static void setType(KisMainWindow *mainWindow, KisSmoothingOptions::SmoothingType type);
    /// After the options were changed directly: the tool's own options and everything showing it follow
    static void changed(KisMainWindow *mainWindow);
    /// Whether \p preset was given a smoothing of its own
    static bool hasOwn(KisPaintOpPresetSP preset);
    /// \p preset takes the smoothing brushes share again
    static void forget(KisPaintOpPresetSP preset);
    /// The default amount
    static void reset(KisMainWindow *mainWindow);
    /// Whether the brush in use paints whole pixels (pixel art), where pixel perfect lines are offered
    static bool pixelBrush(KisMainWindow *mainWindow);

    /// A stroke ended that the pen drew along \p path, on screen: what the amount does is shown on it from now on
    static void strokeDrawn(const QVector<KisPenSample> &path);
    /// Shows that stroke as the amount makes it, near \p beside (on the screen) for a moment, unless the Stroke tab does
    static void showLine(KisMainWindow *mainWindow, const QRect &beside);

Q_SIGNALS:
    void sigChanged();
    void sigStrokeDrawn();
    /// Changed through changed(), in \p mainWindow
    void sigChangedIn(KisMainWindow *mainWindow);
    /// A brush lost its own smoothing
    void sigForgotten();
    /// Changed in the tool's own options
    void sigToolChanged();
    /// The tool's whole options asked for, from the Stroke tab
    void sigToolOptionsRequested(KisMainWindow *mainWindow);

private:
    KisStudioSmoothing() = default;
};

/**
 * How the brush tool lays a stroke down: how steady, shown on the artist's own last one, how evenly
 * pressed, pixel perfect lines for pixel brushes, Shapes, snapping to guides
 * when the image has some, and the tool's whole options.
 */
class KRITAUI_EXPORT KisStudioStrokePage : public QWidget
{
    Q_OBJECT
public:
    KisStudioStrokePage(KisMainWindow *mainWindow, QWidget *parent);
    ~KisStudioStrokePage() override;

    /// Whether the tool in use paints freehand with the brush, which is what this page is about
    static bool applies(KisMainWindow *mainWindow);

Q_SIGNALS:
    /// Its rows changed: the window holding it fits it again
    void sigResized();

private:
    void rebuild();

    struct Private;
    Private *const d;
};

#endif // KISSTUDIOSMOOTHING_H
