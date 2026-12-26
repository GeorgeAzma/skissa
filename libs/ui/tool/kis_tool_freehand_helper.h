/*
 *  SPDX-FileCopyrightText: 2011 Dmitry Kazakov <dimula73@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef __KIS_TOOL_FREEHAND_HELPER_H
#define __KIS_TOOL_FREEHAND_HELPER_H

#include <QObject>
#include <QTime>
#include <QVector>

#include "kis_types.h"
#include "kritaui_export.h"
#include <brushengine/kis_paint_information.h>
#include "kis_default_bounds.h"
#include <brushengine/kis_paintop_settings.h>
#include "kis_smoothing_options.h"
#include "kundo2magicstring.h"


class KoPointerEvent;
class KoCanvasResourceProvider;
class KisPaintingInformationBuilder;
class KisStrokesFacade;
class KisPostExecutionUndoAdapter;
class KisPaintOp;
class KisFreehandStrokeInfo;


class KRITAUI_EXPORT KisToolFreehandHelper : public QObject
{
    Q_OBJECT

public:
    /// The stabilizer evens the pen's pressure and tilt out over this many samples (milliseconds) either side
    static constexpr int stabilizedSensorsReach = 12;

    KisToolFreehandHelper(KisPaintingInformationBuilder *infoBuilder,
                          KoCanvasResourceProvider *resourceManager,
                          const KUndo2MagicString &transactionText = KUndo2MagicString(),
                          KisSmoothingOptions *smoothingOptions = 0);
    ~KisToolFreehandHelper() override;

    void setSmoothness(KisSmoothingOptionsSP smoothingOptions);
    KisSmoothingOptionsSP smoothingOptions() const;

    bool isRunning() const;

    void cursorMoved(const QPointF &cursorPos);

    /**
     * @param event The event
     * @param pixelCoords The position of the KoPointerEvent, in pixel coordinates.
     * @param resourceManager The canvas resource manager
     * @param image The image
     * @param currentNode The current node
     * @param strokesFacade The strokes facade
     * @param overrideNode The override node
     * @param bounds The bounds
     */
    void initPaint(KoPointerEvent *event,
                   const QPointF &pixelCoords,
                   KisImageWSP image,
                   KisNodeSP currentNode,
                   KisStrokesFacade *strokesFacade,
                   KisNodeSP overrideNode = 0,
                   KisDefaultBoundsBaseSP bounds = 0);
    void paintEvent(KoPointerEvent *event );
    void endPaint();
    void cancelPaint();
    /// Drops the stroke so far, paints \p points in its place and ends it
    void repaintAs(const QVector<KisPaintInformation> &points);
    /// Paints \p points as a stroke of its own on \p node, with the brush as it is now (a shape edited after its stroke)
    void paintPoints(const QVector<KisPaintInformation> &points, KisImageWSP image, KisNodeSP node);
    /// The pen's last report in the stroke being painted, as it came, before any smoothing
    KisPaintInformation lastInput() const;

    /// Whether the last stroke painted can be painted again (replayLastStroke())
    bool hasLastStroke() const;
    /// Whether replayLastStroke() would paint it now, with the brush and smoothing as they are
    bool canReplayLastStroke() const;
    /// The image the last stroke was painted on
    KisImageWSP lastStrokeImage() const;
    /// The layer the last stroke painted
    KisNodeSP lastStrokeNode() const;
    /// The name of the step a stroke leaves in the history
    QString transactionText() const;
    /// When the last stroke began (its step's time() is no earlier)
    QTime strokeStartedAt() const;
    /**
     * Paints the last stroke again, as it was drawn, with the brush as it is now (in the color it had).
     * With the smoothing changed since, the pen's own path is smoothed again as it is now set.
     * Taking the first one back is the caller's (see KisLastStrokeReplay). Returns false if it can't.
     */
    bool replayLastStroke();
    /// The smoothing as it is set, as text that changes when any of it does
    QString smoothingKey() const;

    KisOptimizedBrushOutline paintOpOutline(const QPointF &savedCursorPos,
                                            const KoPointerEvent *event,
                                            const KisPaintOpSettingsSP globalSettings,
                                            KisPaintOpSettings::OutlineMode mode) const;

Q_SIGNALS:
    /**
     * The signal is emitted when the outline should be updated
     * explicitly by the tool. Used by Stabilizer option, because it
     * paints on internal timer events instead of the on every paint()
     * event
     */
    void requestExplicitUpdateOutline();
    /// A stroke was painted to its end (not when a stroke was painted again)
    void sigStrokeEnded();

protected:
    int elapsedStrokeTime() const;

    void initPaintImpl(qreal startAngle,
                       const KisPaintInformation &pi,
                       KoCanvasResourceProvider *resourceManager,
                       KisImageWSP image,
                       KisNodeSP node,
                       KisStrokesFacade *strokesFacade,
                       KisNodeSP overrideNode = 0,
                       KisDefaultBoundsBaseSP bounds = 0);

    KoCanvasResourceProvider *resourceManager() const;

protected:

    virtual void createPainters(QVector<KisFreehandStrokeInfo*> &strokeInfos,
                                const KisDistanceInformation &startDist);

    // lo-level methods for painting primitives

    void paintAt(int strokeInfoId, const KisPaintInformation &pi);

    void paintLine(int strokeInfoId,
                   const KisPaintInformation &pi1,
                   const KisPaintInformation &pi2);

    void paintBezierCurve(int strokeInfoId,
                          const KisPaintInformation &pi1,
                          const QPointF &control1,
                          const QPointF &control2,
                          const KisPaintInformation &pi2);

    // hi-level methods for painting primitives

    virtual void paintAt(const KisPaintInformation &pi);

    virtual void paintLine(const KisPaintInformation &pi1,
                           const KisPaintInformation &pi2);

    virtual void paintBezierCurve(const KisPaintInformation &pi1,
                                  const QPointF &control1,
                                  const QPointF &control2,
                                  const KisPaintInformation &pi2);

private:
    void paint(KisPaintInformation &info );
    void paintBezierSegment(KisPaintInformation pi1, KisPaintInformation pi2,
                                                    QPointF tangent1, QPointF tangent2 
                                                  );

    /**
     * Publishes the current brush position (in image pixel coordinates) to
     * the canvas resource provider, so scripts can follow where the brush
     * actually is during a stroke (including stabilization delay).
     */
    void updateCurrentBrushPosition(const QPointF &pixelPos);

    void stabilizerStart(KisPaintInformation firstPaintInfo);
    void stabilizerEnd();
    KisPaintInformation getStabilizedPaintInfo(const QQueue<KisPaintInformation> &queue,
                                               const KisPaintInformation &lastPaintInfo);
    int computeAirbrushTimerInterval() const;

    qreal currentZoom() const;
    qreal currentPhysicalZoom() const;

private Q_SLOTS:
    void finishStroke();
    void doAirbrushing();
    void stabilizerPollAndPaint();
    void slotSmoothingTypeChanged();

private:
    /// The pen's reading joins the line being steadied, and what is steady by now is painted
    void addSteady(const KisPaintInformation &info);
    /// A pen pressed without going anywhere makes a dot as strong as the press
    void feelTap(const KisPaintInformation &info);
    void paintTap();
    /// Paints what the pen is far enough ahead of, or \p all that waits
    void paintSteady(bool all);
    /// replayLastStroke() from the pen's own path, through the smoothing as it is now
    void replayFromInput();

    struct Private;
    Private * const m_d;
};

#endif /* __KIS_TOOL_FREEHAND_HELPER_H */
