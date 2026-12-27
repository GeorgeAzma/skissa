/*
 *  SPDX-FileCopyrightText: 2011 Dmitry Kazakov <dimula73@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "kis_tool_freehand_helper.h"

#include "KisPenLatency.h"
#include "KisPenRecorder.h"
#include "kis_image_animation_interface.h"

#include "KisLastStrokeReplay.h"

#include <QTimer>
#include <QElapsedTimer>
#include <QQueue>

#include <klocalizedstring.h>

#include <KoPointerEvent.h>
#include <KoCanvasResourceProvider.h>

#include "kis_algebra_2d.h"
#include "kis_distance_information.h"
#include <KoCompositeOpRegistry.h>
#include "kis_painting_information_builder.h"
#include "kis_image.h"
#include "kis_painter.h"
#include <brushengine/kis_paintop_preset.h>
#include <brushengine/kis_paintop_utils.h>

#include "kis_update_time_monitor.h"
#include "kis_stabilized_events_sampler.h"
#include "KisStabilizerDelayedPaintHelper.h"
#include "kis_config.h"

#include "kis_random_source.h"
#include "KisPerStrokeRandomSource.h"

#include "strokes/freehand_stroke.h"
#include "strokes/KisFreehandStrokeInfo.h"
#include "KisAsynchronousStrokeUpdateHelper.h"
#include "kis_canvas_resource_provider.h"
#include <KisOptimizedBrushOutline.h>
#include "KisColorDrop.h"
#include "KisSteadyLine.h"
#include "KisStudioBrushMemory.h"
#include "KisStudioSmoothing.h"

#include <math.h>

//#define DEBUG_BEZIER_CURVES

// Factor by which to scale the airbrush timer's interval, relative to the actual airbrushing rate.
// Setting this less than 1 makes the timer-generated pseudo-events happen faster than the desired
// airbrush rate, which can improve responsiveness.
const qreal AIRBRUSH_INTERVAL_FACTOR = 0.5;

// The amount of time, in milliseconds, to allow between updates of the spacing information. Only
// used when spacing updates between dabs are enabled.
const qreal SPACING_UPDATE_INTERVAL = 50.0;

// The amount of time, in milliseconds, to allow between updates of the timing information. Only
// used when airbrushing.
const qreal TIMING_UPDATE_INTERVAL = 50.0;

struct KisToolFreehandHelper::Private
{
    /// What a stroke painted, piece by piece, to paint it again
    struct Piece {
        enum Kind { At, Line, Bezier } kind {At};
        int strokeInfoId {0};
        KisPaintInformation pi1;
        QPointF control1;
        QPointF control2;
        KisPaintInformation pi2;
    };
    QVector<Piece> pieces;
    qreal piecesStartAngle {0};
    KisPaintInformation piecesStart;
    KisImageWSP piecesImage;
    KisNodeWSP piecesNode;
    /// The animation frame it was painted on: on another one, painting it again would undo it there and paint here
    int piecesTime {0};
    KisDefaultBoundsBaseSP piecesBounds;
    KoColor piecesColor;
    /// The pen's own path, before any smoothing: painted again when the smoothing changes
    QVector<KisPaintInformation> rawInputs;
    /// The pen's last report, as it came
    KisPaintInformation lastInput;
    /// The smoothing the pieces were painted with
    QString piecesSmoothing;
    bool replaying {false};
    /// Painting it again from the pen's path: what is painted is the stroke's pieces from now on
    bool rerecording {false};
    /// Whether this stroke is kept to be painted again (only while that is on)
    bool recording {false};

    /// Keeps \p piece of the stroke; a stroke too long to keep (a pen held down for minutes, many symmetry
    /// copies) is dropped as a whole instead of taking hundreds of megabytes
    void record(Piece &&piece)
    {
        if (!rerecording && pieces.size() >= 100000) {
            forget();
            return;
        }
        pieces.append(std::move(piece));
    }

    void recordInput(const KisPaintInformation &info)
    {
        if (rawInputs.size() >= 100000) {
            forget();
            return;
        }
        rawInputs << info;
    }

    void forget()
    {
        recording = false;
        pieces.clear();
        pieces.squeeze();
        rawInputs.clear();
        rawInputs.squeeze();
    }

    KoCanvasResourceProvider *resourceManager;
    KisPaintingInformationBuilder *infoBuilder;
    KisStrokesFacade *strokesFacade;
    KisAsynchronousStrokeUpdateHelper asyncUpdateHelper;

    KUndo2MagicString transactionText;

    bool haveTangent;
    QPointF previousTangent;

    bool hasPaintAtLeastOnce;

    QElapsedTimer strokeTime;
    /// When the stroke began, as its step in the history records it
    QTime startedAt;
    QTimer strokeTimeoutTimer;
    /// The longest recent time between the pen's reports, ms, fading slowly: a device that pauses between bursts of
    /// reports (a mouse, a busy driver) keeps a longer wait than its usual spacing
    qreal reportSpacing {-1};
    /// The pen's pressure without its waver (see KisSmoothingOptions::pressureStrength)
    QScopedPointer<KisSteadyPressure> pressure;

    QVector<KisFreehandStrokeInfo*> strokeInfos;
    KisResourcesSnapshotSP resources;
    KisStrokeId strokeId;

    KisPaintInformation previousPaintInformation;
    // Used only by basic, weighted and pixel smoothing.
    KisPaintInformation olderPaintInformation;
    // Used only by pixel smoothing.
    KisPaintInformation tentativePaintInformation;

    QPoint lastDrawnPixel;
    QPoint tentativePixel;
    bool hasLastDrawnPixel;
    bool hasTentativePixel;

    KisSmoothingOptionsSP smoothingOptions;

    /// The stroke being steadied (KisSmoothingOptions::STEADY), and the pen's readings not painted yet
    QScopedPointer<KisSteadyLine> steady;
    QQueue<KisPaintInformation> steadyWaiting;
    /// Which way the line goes where it is painted up to
    QPointF steadyDirection;
    /// Paints what waits once the pen rests
    QTimer steadyTimer;
    /// The pen hasn't left the place it touched yet, and what it felt strongest there
    bool tapping {false};
    KisPaintInformation strongest;
    /// The strongest pressure painted there
    qreal tapPainted {0.0};

    /// The pen's path on screen, for the Studio to show how it is steadied
    QVector<KisPenSample> penPath;

    // fake random sources for hovering outline *only*
    KisRandomSourceSP fakeDabRandomSource;
    KisPerStrokeRandomSourceSP fakeStrokeRandomSource;

    // Timer used to generate paint updates periodically even without input events. This is only
    // used for paintops that depend on timely updates even when the cursor is not moving, e.g. for
    // airbrushing effects.
    QTimer airbrushingTimer;

    QList<KisPaintInformation> history;
    QList<qreal> distanceHistory;

    // Keeps track of past cursor positions. This is used to determine the drawing angle when
    // drawing the brush outline or starting a stroke.
    KisPaintOpUtils::PositionHistory lastCursorPos;


    // Stabilizer data
    bool usingStabilizer;
    QQueue<KisPaintInformation> stabilizerDeque;
    QTimer stabilizerPollTimer;
    KisStabilizedEventsSampler stabilizedSampler;
    KisStabilizerDelayedPaintHelper stabilizerDelayedPaintHelper;

    qreal effectiveSmoothnessDistance(qreal speed) const;

    bool isTentativePixel(const QPoint &currentPixelPos) const
    {
        return abs(currentPixelPos.x() - lastDrawnPixel.x()) <= 1 && abs(currentPixelPos.y() - lastDrawnPixel.y()) <= 1;
    }

    static QPoint toPixelPos(const QPointF &pos)
    {
        // Don't replace this with QPointF::toPoint, that rounds! Flooring is
        // the correct operation here.
        return QPoint(qFloor(pos.x()), qFloor(pos.y()));
    }

    static void setPaintInfoPixelPos(KisPaintInformation &info, const QPoint &pixelPos)
    {
        // Offset the position to the center of the pixel.
        info.setPos(QPointF(qreal(pixelPos.x()) + 0.5, qreal(pixelPos.y()) + 0.5));
    }
};


KisToolFreehandHelper::KisToolFreehandHelper(KisPaintingInformationBuilder *infoBuilder,
                                             KoCanvasResourceProvider *resourceManager,
                                             const KUndo2MagicString &transactionText,
                                             KisSmoothingOptions *smoothingOptions)
    : m_d(new Private())
{
    m_d->resourceManager = resourceManager;
    m_d->infoBuilder = infoBuilder;
    m_d->transactionText = transactionText;
    m_d->smoothingOptions = KisSmoothingOptionsSP(
                smoothingOptions ? smoothingOptions : new KisSmoothingOptions());

    m_d->fakeDabRandomSource = new KisRandomSource();
    m_d->fakeStrokeRandomSource = new KisPerStrokeRandomSource();

    m_d->strokeTimeoutTimer.setSingleShot(true);
    connect(&m_d->strokeTimeoutTimer, SIGNAL(timeout()), SLOT(finishStroke()));
    m_d->steadyTimer.setSingleShot(true);
    m_d->steadyTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_d->steadyTimer, &QTimer::timeout, this, [this]() {
        if (m_d->steady && isRunning()) paintSteady(true);
    });
    connect(&m_d->airbrushingTimer, SIGNAL(timeout()), SLOT(doAirbrushing()));
    connect(&m_d->stabilizerPollTimer, SIGNAL(timeout()), SLOT(stabilizerPollAndPaint()));
    connect(m_d->smoothingOptions.data(), SIGNAL(sigSmoothingTypeChanged()), SLOT(slotSmoothingTypeChanged()));

    m_d->stabilizerDelayedPaintHelper.setPaintLineCallback(
                [this](const KisPaintInformation &pi1, const KisPaintInformation &pi2) {
                    paintLine(pi1, pi2);
                });
    m_d->stabilizerDelayedPaintHelper.setUpdateOutlineCallback(
                [this]() {
                    Q_EMIT requestExplicitUpdateOutline();
                });
}

KisToolFreehandHelper::~KisToolFreehandHelper()
{
    delete m_d;
}

void KisToolFreehandHelper::setSmoothness(KisSmoothingOptionsSP smoothingOptions)
{
    m_d->smoothingOptions = smoothingOptions;
}

KisSmoothingOptionsSP KisToolFreehandHelper::smoothingOptions() const
{
    return m_d->smoothingOptions;
}

KisOptimizedBrushOutline KisToolFreehandHelper::paintOpOutline(const QPointF &savedCursorPos,
                                                               const KoPointerEvent *event,
                                                               const KisPaintOpSettingsSP globalSettings,
                                                               KisPaintOpSettings::OutlineMode mode) const
{
    KisPaintOpSettingsSP settings = globalSettings;
    QPointF prevPoint = m_d->lastCursorPos.pushThroughHistory(savedCursorPos, currentZoom());
    qreal startAngle = KisAlgebra2D::directionBetweenPoints(prevPoint, savedCursorPos, 0);
    KisDistanceInformation distanceInfo(prevPoint, startAngle);

    KisPaintInformation info;

    if (!m_d->strokeInfos.isEmpty()) {
        settings = m_d->resources->currentPaintOpPreset()->settings();
        if (m_d->stabilizerDelayedPaintHelper.running() &&
                m_d->stabilizerDelayedPaintHelper.hasLastPaintInformation()) {
            info = m_d->stabilizerDelayedPaintHelper.lastPaintInformation();
        } else {
            info = m_d->previousPaintInformation;
        }

        /**
         * When LoD mode is active it may happen that the helper has
         * already started a stroke, but it painted noting, because
         * all the work is being calculated by the scaled-down LodN
         * stroke. So at first we try to fetch the data from the lodN
         * stroke ("buddy") and then check if there is at least
         * something has been painted with this distance information
         * object.
         */
        KisDistanceInformation *buddyDistance =
            m_d->strokeInfos.first()->buddyDragDistance();

        if (buddyDistance) {
            /**
             * Tiny hack alert: here we fetch the distance information
             * directly from the LodN stroke. Ideally, we should
             * upscale its data, but here we just override it with our
             * local copy of the coordinates.
             */
            distanceInfo = *buddyDistance;
            distanceInfo.overrideLastValues(prevPoint, startAngle);

        } else if (m_d->strokeInfos.first()->dragDistance->isStarted()) {
            distanceInfo = *m_d->strokeInfos.first()->dragDistance;
        }
    } else {
        info = m_d->infoBuilder->hover(savedCursorPos, event, !m_d->strokeInfos.isEmpty());
    }

    KisPaintInformation::DistanceInformationRegistrar registrar =
        info.registerDistanceInformation(&distanceInfo);

    info.setRandomSource(m_d->fakeDabRandomSource);
    info.setPerStrokeRandomSource(m_d->fakeStrokeRandomSource);

    KisOptimizedBrushOutline outline = settings->brushOutline(info, mode, currentPhysicalZoom());

    if (m_d->resources &&
        m_d->smoothingOptions->smoothingType() == KisSmoothingOptions::STABILIZER &&
        m_d->smoothingOptions->useDelayDistance()) {

        const qreal R = m_d->smoothingOptions->delayDistance() /
            m_d->resources->effectiveZoom();

        outline.addEllipse(info.pos(), R, R);
    }

    return outline;
}

void KisToolFreehandHelper::cursorMoved(const QPointF &cursorPos)
{
    m_d->lastCursorPos.pushThroughHistory(cursorPos, currentZoom());
}

void KisToolFreehandHelper::initPaint(KoPointerEvent *event,
                                      const QPointF &pixelCoords,
                                      KisImageWSP image, KisNodeSP currentNode,
                                      KisStrokesFacade *strokesFacade,
                                      KisNodeSP overrideNode,
                                      KisDefaultBoundsBaseSP bounds)
{
    // When using touch drawing, we only get coordinates when the finger is
    // actually pressed down, never when the finger is in the air. That means we
    // have to clear the distance and speed information in this case, otherwise
    // strokes start in a state depending on where the last stroke left off,
    // which is useless. Resetting these at least makes it predictable. This
    // can't sensibly be done in endPaint since there can be stylus or mouse
    // events in the meantime, whose distance and speed is also unrelated.
    if (event->isTouchEvent()) {
        m_d->lastCursorPos.reset(pixelCoords);
        m_d->infoBuilder->reset();
    }

    QPointF prevPoint = m_d->lastCursorPos.pushThroughHistory(pixelCoords, currentZoom());
    m_d->strokeTime.start();
    m_d->startedAt = QTime::currentTime();
    KisPaintInformation pi =
        m_d->infoBuilder->startStroke(event, elapsedStrokeTime(), m_d->resourceManager);
    KisPenLatency::strokeStarted();
    KisPenLatency::arrived(pi.currentTime(), pi.pos(), event->time());
    KisPenRecorder::begin(event, pi.pos(), currentZoom());
    m_d->lastInput = pi;
    m_d->penPath = {{event->pos(), pi.pressure(), pi.currentTime()}};
    qreal startAngle = KisAlgebra2D::directionBetweenPoints(prevPoint, pixelCoords, 0.0);

    initPaintImpl(startAngle,
                  pi,
                  m_d->resourceManager,
                  image,
                  currentNode,
                  strokesFacade,
                  overrideNode,
                  bounds);
}

bool KisToolFreehandHelper::isRunning() const
{
    return bool(m_d->strokeId);
}

void KisToolFreehandHelper::initPaintImpl(qreal startAngle,
                                          const KisPaintInformation &pi,
                                          KoCanvasResourceProvider *resourceManager,
                                          KisImageWSP image,
                                          KisNodeSP currentNode,
                                          KisStrokesFacade *strokesFacade,
                                          KisNodeSP overrideNode,
                                          KisDefaultBoundsBaseSP bounds)
{
    m_d->strokesFacade = strokesFacade;

    m_d->haveTangent = false;
    m_d->previousTangent = QPointF();
    m_d->reportSpacing = -1;

    m_d->hasPaintAtLeastOnce = false;

    m_d->previousPaintInformation = pi;
    m_d->pressure.reset(new KisSteadyPressure(m_d->smoothingOptions->pressureStrength()));
    m_d->pressure->add(pi.pressure(), pi.currentTime());
    // a pixel brush draws whole pixels, each once
    m_d->tapping = m_d->smoothingOptions->smoothingType() != KisSmoothingOptions::PIXEL_PERFECT;
    m_d->strongest = pi;
    m_d->tapPainted = pi.pressure();

    m_d->resources = new KisResourcesSnapshot(image,
                                              currentNode,
                                              resourceManager,
                                              bounds);
    if(overrideNode) {
        m_d->resources->setCurrentNode(overrideNode);
    }
    // Stay inside the lines: the stroke keeps to the area of the line art it starts in
    if (KisStudioBrushMemory::insideLines(m_d->resources->currentPaintOpPreset())) {
        if (KisSelectionSP inside = KisColorDrop::insideLines(KisImageSP(image), m_d->resources->currentNode(), pi.pos().toPoint(),
                                                              m_d->resources->activeSelection(),
                                                              m_d->resources->compositeOpId() == COMPOSITE_ERASE)) {
            m_d->resources->setSelectionOverride(inside);
        }
    }

    if (m_d->replaying) {
        // in the color it had
        m_d->resources->setFGColorOverride(m_d->piecesColor);
    } else {
        m_d->pieces.clear();
        m_d->piecesStartAngle = startAngle;
        m_d->piecesStart = pi;
        m_d->piecesImage = image;
        // the scratchpad has no image
        m_d->piecesTime = image ? image->animationInterface()->currentUITime() : 0;
        m_d->piecesNode = overrideNode ? overrideNode : currentNode;
        m_d->piecesBounds = bounds;
        m_d->piecesColor = m_d->resources->currentFgColor();
        m_d->rawInputs.clear();
        m_d->piecesSmoothing = smoothingKey();
        m_d->recording = KisLastStrokeReplay::isEnabled();
    }

    const bool airbrushing = m_d->resources->needsAirbrushing();
    const bool useSpacingUpdates = m_d->resources->needsSpacingUpdates();

    KisDistanceInitInfo startDistInfo(m_d->previousPaintInformation.pos(),
                                      startAngle,
                                      useSpacingUpdates ? SPACING_UPDATE_INTERVAL : LONG_TIME,
                                      airbrushing ? TIMING_UPDATE_INTERVAL : LONG_TIME,
                                      0);
    KisDistanceInformation startDist = startDistInfo.makeDistInfo();

    createPainters(m_d->strokeInfos,
                   startDist);

    FreehandStrokeStrategy *stroke =
        new FreehandStrokeStrategy(m_d->resources,
                                   m_d->strokeInfos,
                                   m_d->transactionText,
                                   FreehandStrokeStrategy::SupportsContinuedInterstrokeData |
                                   FreehandStrokeStrategy::SupportsTimedMergeId);


    m_d->strokeId = m_d->strokesFacade->startStroke(stroke);

    m_d->history.clear();
    m_d->distanceHistory.clear();
    m_d->hasLastDrawnPixel = false;
    m_d->hasTentativePixel = false;

    if (airbrushing) {
        m_d->airbrushingTimer.setInterval(computeAirbrushTimerInterval());
        m_d->airbrushingTimer.start();
    } else if (m_d->resources->presetNeedsAsynchronousUpdates()) {
        m_d->asyncUpdateHelper.startUpdateStream(m_d->strokesFacade, m_d->strokeId);
    }

    if (m_d->smoothingOptions->smoothingType() == KisSmoothingOptions::STABILIZER) {
        stabilizerStart(m_d->previousPaintInformation);
    }

    // the whole stroke is steadied as it began
    m_d->steady.reset();
    m_d->steadyWaiting.clear();
    m_d->steadyDirection = QPointF();
    m_d->steadyTimer.stop();
    if (m_d->smoothingOptions->smoothingType() == KisSmoothingOptions::STEADY) {
        m_d->steady.reset(new KisSteadyLine(m_d->smoothingOptions->steadiness(), m_d->resources->effectiveZoom()));
        m_d->steady->begin(pi.pos(), pi.currentTime());
    }

    // If airbrushing, paint an initial dab immediately. This is a workaround for an issue where
    // some paintops (Dyna, Particle, Sketch) might never initialize their spacing/timing
    // information until paintAt is called.
    // Every brush paints its first dab at the press, so a tap shows at once rather than when the pen lifts.
    if (!m_d->replaying) {
        paintAt(pi);
    }
}

KoCanvasResourceProvider *KisToolFreehandHelper::resourceManager() const
{
    return m_d->resourceManager;
}

void KisToolFreehandHelper::updateCurrentBrushPosition(const QPointF &pixelPos)
{
    // Store on the flake-level resource provider (the only provider this
    // helper holds), keyed by a Krita-specific resource id.
    if (KoCanvasResourceProvider *manager = resourceManager()) {
        manager->setResource(KoCanvasResource::CurrentBrushPosition,
                             QVariant::fromValue(pixelPos));
    }
}

void KisToolFreehandHelper::paintBezierSegment(KisPaintInformation pi1, KisPaintInformation pi2,
                                               QPointF tangent1, QPointF tangent2)
{
    if (tangent1.isNull() || tangent2.isNull()) return;

    const qreal maxSanePoint = 1e6;

    QPointF controlTarget1;
    QPointF controlTarget2;

    // Shows the direction in which control points go
    QPointF controlDirection1 = pi1.pos() + tangent1;
    QPointF controlDirection2 = pi2.pos() - tangent2;

    // Lines in the direction of the control points
    QLineF line1(pi1.pos(), controlDirection1);
    QLineF line2(pi2.pos(), controlDirection2);

    // Lines to check whether the control points lay on the opposite
    // side of the line
    QLineF line3(controlDirection1, controlDirection2);
    QLineF line4(pi1.pos(), pi2.pos());

    QPointF intersection;
    if (line3.intersects(line4, &intersection) == QLineF::BoundedIntersection) {
        qreal controlLength = line4.length() / 2;

        line1.setLength(controlLength);
        line2.setLength(controlLength);

        controlTarget1 = line1.p2();
        controlTarget2 = line2.p2();
    } else {
        QLineF::IntersectType type = line1.intersects(line2, &intersection);

        if (type == QLineF::NoIntersection ||
            intersection.manhattanLength() > maxSanePoint) {

            intersection = 0.5 * (pi1.pos() + pi2.pos());
//            dbgKrita << "WARNING: there is no intersection point "
//                     << "in the basic smoothing algorithms";
        }

        controlTarget1 = intersection;
        controlTarget2 = intersection;
    }

    // shows how near to the controlTarget the value raises
    qreal coeff = 0.8;

    qreal velocity1 = QLineF(QPointF(), tangent1).length();
    qreal velocity2 = QLineF(QPointF(), tangent2).length();

    if (velocity1 == 0.0 || velocity2 == 0.0) {
        velocity1 = 1e-6;
        velocity2 = 1e-6;
        warnKrita << "WARNING: Basic Smoothing: Velocity is Zero! Please report a bug:" << ppVar(velocity1) << ppVar(velocity2);
    }

    qreal similarity = qMin(velocity1/velocity2, velocity2/velocity1);

    // the controls should not differ more than 50%
    similarity = qMax(similarity, qreal(0.5));

    // when the controls are symmetric, their size should be smaller
    // to avoid corner-like curves
    coeff *= 1 - qMax(qreal(0.0), similarity - qreal(0.8));

    Q_ASSERT(coeff > 0);


    QPointF control1;
    QPointF control2;

    if (velocity1 > velocity2) {
        control1 = pi1.pos() * (1.0 - coeff) + coeff * controlTarget1;
        coeff *= similarity;
        control2 = pi2.pos() * (1.0 - coeff) + coeff * controlTarget2;
    } else {
        control2 = pi2.pos() * (1.0 - coeff) + coeff * controlTarget2;
        coeff *= similarity;
        control1 = pi1.pos() * (1.0 - coeff) + coeff * controlTarget1;
    }

    paintBezierCurve(pi1,
                     control1,
                     control2,
                     pi2);
}

qreal KisToolFreehandHelper::Private::effectiveSmoothnessDistance(qreal speed) const
{
    qreal zoomingCoeff = 1.0;

    /// stabilizer has inverted meaning of the "scalable distance", because
    /// it measures "samples", but not "distance"

    if ((smoothingOptions->smoothingType() == KisSmoothingOptions::STABILIZER) ^
         smoothingOptions->useScalableDistance()) {

        zoomingCoeff = 1.0 / resources->effectiveZoom();
    }

    return zoomingCoeff * ((1.0 - speed) * smoothingOptions->smoothnessDistanceMax() + speed * smoothingOptions->smoothnessDistanceMin());
}

void KisToolFreehandHelper::paintEvent(KoPointerEvent *event)
{
    KisPaintInformation info =
            m_d->infoBuilder->continueStroke(event,
                                             elapsedStrokeTime());
    KisUpdateTimeMonitor::instance()->reportMouseMove(info.pos());
    KisPenLatency::arrived(info.currentTime(), info.pos(), event->time());
    KisPenRecorder::add(event, info.pos());
    m_d->lastInput = info;
    if (m_d->recording) m_d->recordInput(info);
    if (m_d->penPath.size() < 20000) m_d->penPath.append({event->pos(), info.pressure(), info.currentTime()});

    paint(info);
}


void KisToolFreehandHelper::paint(KisPaintInformation &info)
{
    const qreal spacing = qMin(qreal(100), info.currentTime() - m_d->previousPaintInformation.currentTime());
    m_d->reportSpacing = qMax(spacing, 0.9 * m_d->reportSpacing);

    feelTap(info);

    // pressure evened out on its own, whatever smooths the line; a steadied line asks for it as it is laid
    m_d->pressure->add(info.pressure(), info.currentTime());
    if (m_d->steady) {
        addSteady(info);
        return;
    }
    if (m_d->pressure->evens()) info.setPressure(m_d->pressure->at(info.currentTime()));

    /**
     * Smooth the coordinates out using the history and the
     * distance. This is a heavily modified version of an algo used in
     * Gimp and described in https://bugs.kde.org/show_bug.cgi?id=281267 and
     * https://w.atwiki.jp/sigetch_2007/pages/17.html.  The main
     * differences are:
     *
     * 1) It uses 'distance' instead of 'velocity', since time
     *    measurements are too unstable in realworld environment
     *
     * 2) There is no 'Quality' parameter, since the number of samples
     *    is calculated automatically
     *
     * 3) 'Tail Aggressiveness' is used for controlling the end of the
     *    stroke
     *
     * 4) The formula is a little bit different: 'Distance' parameter
     *    stands for $3 \Sigma$
     */

    KisPaintInformation lastUsedPaintInformation;

    if (m_d->smoothingOptions->smoothingType() == KisSmoothingOptions::WEIGHTED_SMOOTHING
        && (m_d->smoothingOptions->smoothnessDistanceMin() > 0.0
            || m_d->smoothingOptions->smoothnessDistanceMax() > 0.0)) {

        { // initialize current distance
            QPointF prevPos;

            if (!m_d->history.isEmpty()) {
                const KisPaintInformation &prevPi = m_d->history.last();
                prevPos = prevPi.pos();
            } else {
                prevPos = m_d->previousPaintInformation.pos();
            }

            qreal currentDistance = QVector2D(info.pos() - prevPos).length();
            m_d->distanceHistory.append(currentDistance);
        }

        m_d->history.append(info);

        qreal x = 0.0;
        qreal y = 0.0;

        if (m_d->history.size() > 3) {
            const qreal sigma = m_d->effectiveSmoothnessDistance(m_d->previousPaintInformation.drawingSpeed()) / 3.0; // '3.0' for (3 * sigma) range

            qreal gaussianWeight = 1 / (sqrt(2 * M_PI) * sigma);
            qreal gaussianWeight2 = sigma * sigma;
            qreal distanceSum = 0.0;
            qreal scaleSum = 0.0;
            qreal baseRate = 0.0;

            Q_ASSERT(m_d->history.size() == m_d->distanceHistory.size());

            for (int i = m_d->history.size() - 1; i >= 0; i--) {
                qreal rate = 0.0;

                const KisPaintInformation nextInfo = m_d->history.at(i);
                double distance = m_d->distanceHistory.at(i);
                Q_ASSERT(distance >= 0.0);

                qreal pressureGrad = 0.0;
                if (i < m_d->history.size() - 1) {
                    pressureGrad = nextInfo.pressure() - m_d->history.at(i + 1).pressure();

                    const qreal tailAggressiveness = 40.0 * m_d->smoothingOptions->tailAggressiveness();

                    if (pressureGrad > 0.0 ) {
                        pressureGrad *= tailAggressiveness * (1.0 - nextInfo.pressure());
                        distance += pressureGrad * 3.0 * sigma; // (3 * sigma) --- holds > 90% of the region
                    }
                }

                if (gaussianWeight2 != 0.0) {
                    distanceSum += distance;
                    rate = gaussianWeight * exp(-distanceSum * distanceSum / (2 * gaussianWeight2));
                }

                if (m_d->history.size() - i == 1) {
                    baseRate = rate;
                } else if (baseRate / rate > 100) {
                    break;
                }

                scaleSum += rate;
                x += rate * nextInfo.pos().x();
                y += rate * nextInfo.pos().y();

            }

            if (scaleSum != 0.0) {
                x /= scaleSum;
                y /= scaleSum;
            }

            if ((x != 0.0 && y != 0.0) || (x == info.pos().x() && y == info.pos().y())) {
                info.setPos(QPointF(x, y));
                m_d->history.last() = info;
            }
        }
    }
 
    if (m_d->smoothingOptions->smoothingType() == KisSmoothingOptions::SIMPLE_SMOOTHING
            || m_d->smoothingOptions->smoothingType() == KisSmoothingOptions::WEIGHTED_SMOOTHING)
        {
            // Now paint between the coordinates, using the bezier curve interpolation
            if (!m_d->haveTangent) {
                m_d->haveTangent = true;
                m_d->previousTangent =
                    (info.pos() - m_d->previousPaintInformation.pos()) /
                    qMax(qreal(1.0), info.currentTime() - m_d->previousPaintInformation.currentTime());
            } else {
                QPointF newTangent = (info.pos() - m_d->olderPaintInformation.pos()) /
                    qMax(qreal(1.0), info.currentTime() - m_d->olderPaintInformation.currentTime());

                if (newTangent.isNull() || m_d->previousTangent.isNull())
                {
                    paintLine(m_d->previousPaintInformation, info);
                } else {
                    paintBezierSegment(m_d->olderPaintInformation, m_d->previousPaintInformation,
                                    m_d->previousTangent, newTangent);
                }

                m_d->previousTangent = newTangent;
            }
            m_d->olderPaintInformation = m_d->previousPaintInformation;

            // Enable stroke timeout only when not airbrushing.
            // The last piece waits for the next report; a pen quiet for three of its longest recent gaps has stopped.
            if (!m_d->airbrushingTimer.isActive()) {
                m_d->strokeTimeoutTimer.start(qBound(20, qRound(3 * m_d->reportSpacing), 100));
            }
        }

    else if (m_d->smoothingOptions->smoothingType() == KisSmoothingOptions::NO_SMOOTHING){
        paintLine(m_d->previousPaintInformation, info);
    }

    if (m_d->smoothingOptions->smoothingType() == KisSmoothingOptions::PIXEL_PERFECT) {
        QPoint currentPixelPos = Private::toPixelPos(info.pos());

        // First pixel is always perfect.
        if (!m_d->hasLastDrawnPixel) {
            Private::setPaintInfoPixelPos(info, currentPixelPos);
            paintLine(info, info);
            m_d->lastDrawnPixel = currentPixelPos;
            m_d->hasLastDrawnPixel = true;
            m_d->hasTentativePixel = false;
            m_d->olderPaintInformation = info;

        } else {
            // Check if we need to flush a currently stashed tentative pixel.
            bool lastTentative = m_d->isTentativePixel(currentPixelPos);
            if (m_d->hasTentativePixel && !lastTentative) {
                Private::setPaintInfoPixelPos(m_d->tentativePaintInformation, m_d->tentativePixel);
                paintLine(m_d->olderPaintInformation, m_d->tentativePaintInformation);
                m_d->hasTentativePixel = false;
                m_d->lastDrawnPixel = m_d->tentativePixel;
                m_d->olderPaintInformation = m_d->tentativePaintInformation;
                lastTentative = m_d->isTentativePixel(currentPixelPos);
            }

            // If this pixel is too close to the previously drawn one, we mark
            // it as tentative and wait for further movements to make sure we
            // don't put it down in a place that generates a jag. If there is
            // already a tentative pixel, it will be clobbered.
            if (lastTentative) {
                m_d->hasTentativePixel = true;
                m_d->tentativePixel = currentPixelPos;
                m_d->tentativePaintInformation = info;
            } else {
                Private::setPaintInfoPixelPos(info, currentPixelPos);
                paintLine(m_d->olderPaintInformation, info);
                m_d->lastDrawnPixel = currentPixelPos;
                m_d->olderPaintInformation = info;
                // Don't need to fiddle with hasLastTentativePixel here, it can
                // only ever be false here due to the previous condition.
            }
        }
    }

    if (m_d->smoothingOptions->smoothingType() == KisSmoothingOptions::STABILIZER) {
        m_d->stabilizedSampler.addEvent(info);
        if (m_d->stabilizerDelayedPaintHelper.running()) {
            // Paint here so we don't have to rely on the timer
            // This is just a tricky source for a relatively stable 7ms "timer"
            m_d->stabilizerDelayedPaintHelper.paintSome();
        }
    } else {
        m_d->previousPaintInformation = info;
    }

    if(m_d->airbrushingTimer.isActive()) {
        m_d->airbrushingTimer.start();
    }
}

void KisToolFreehandHelper::feelTap(const KisPaintInformation &info)
{
    if (!m_d->tapping) return;
    // a hand's dot, on screen: a line this short has no second dab to show how hard it was pressed
    constexpr qreal reach = 3.0;
    if (QLineF(info.pos(), m_d->piecesStart.pos()).length() * m_d->resources->effectiveZoom() > reach) {
        m_d->tapping = false;
        return;
    }
    if (info.pressure() > m_d->strongest.pressure()) m_d->strongest = info;
}

void KisToolFreehandHelper::paintTap()
{
    if (!m_d->tapping) return;
    const KisPaintOpPresetSP preset = m_d->resources->currentPaintOpPreset();
    if (preset && preset->paintOp().id() == QLatin1String("mypaintbrush")) {
        // MyPaint paints by the way gone, so a dot is a small rub on the spot
        const qreal reach = 0.08 * preset->settings()->paintOpSize();
        const QPointF center = m_d->strongest.pos();
        for (int i = 0; i < 6; i++) {
            KisPaintInformation rub = m_d->strongest;
            rub.setPos(center + QPointF(i % 2 ? reach : -reach, 0));
            rub.setCurrentTime(m_d->strongest.currentTime() + 10 * (i + 1));
            paintAt(rub);
        }
        return;
    }
    if (m_d->strongest.pressure() < m_d->tapPainted + 0.02) return;
    m_d->tapPainted = m_d->strongest.pressure();
    paintAt(m_d->strongest);
}

void KisToolFreehandHelper::addSteady(const KisPaintInformation &info)
{
    // the pen rested since its last reading; when painted live, the timer has done this
    if (m_d->steady->rested(info.currentTime())) paintSteady(true);

    if (m_d->steady->add(info.pos(), info.currentTime())) {
        m_d->steadyWaiting.enqueue(info);
        paintSteady(false);
        if (!m_d->steadyWaiting.isEmpty()) m_d->steadyTimer.start(qCeil(m_d->steady->patience()));
    } else if (m_d->steadyWaiting.isEmpty()) {
        // pressed harder in place: a dot grows as it does without smoothing
        if (info.pressure() > m_d->previousPaintInformation.pressure()) {
            paintLine(m_d->previousPaintInformation, info);
            m_d->previousPaintInformation = info;
        }
    } else if (info.pressure() > m_d->steadyWaiting.last().pressure()) {
        m_d->steadyWaiting.last().setPressure(info.pressure());
        // evened out, its pressure is the one at that moment
        m_d->steadyWaiting.last().setCurrentTime(info.currentTime());
    }

    if (m_d->airbrushingTimer.isActive()) {
        m_d->airbrushingTimer.start();
    }
}

void KisToolFreehandHelper::paintSteady(bool all)
{
    const QVector<KisSteadyLine::Laid> laid = all ? m_d->steady->takeAll() : m_d->steady->takeReady();
    if (!laid.isEmpty() && !m_d->hasPaintAtLeastOnce && m_d->pressure->evens()) {
        m_d->previousPaintInformation.setPressure(m_d->pressure->at(m_d->previousPaintInformation.currentTime()));
    }
    for (const KisSteadyLine::Laid &point : laid) {
        if (m_d->steadyWaiting.isEmpty()) break;
        KisPaintInformation info = m_d->steadyWaiting.dequeue();
        info.setPos(point.pos);
        if (m_d->pressure->evens()) info.setPressure(m_d->pressure->at(info.currentTime()));
        const QPointF from = m_d->previousPaintInformation.pos();
        const QPointF chord = info.pos() - from;
        // each end leaves along the line's own direction there; one that points back is no help
        auto handle = [&chord](const QPointF &direction) {
            const qreal length = std::hypot(chord.x(), chord.y());
            return KisAlgebra2D::dotProduct(direction, chord) > 0 ? direction * length / 3 : chord / 3;
        };
        paintBezierCurve(m_d->previousPaintInformation, from + handle(m_d->steadyDirection),
                         info.pos() - handle(point.direction), info);
        m_d->steadyDirection = point.direction;
        m_d->previousPaintInformation = info;
    }
    if (m_d->steadyWaiting.isEmpty()) m_d->steadyTimer.stop();
}

void KisToolFreehandHelper::endPaint()
{
    KisPenRecorder::end();
    if (m_d->steady) {
        paintSteady(true);
        m_d->steady.reset();
    }
    KisStudioSmoothing::strokeDrawn(m_d->penPath);
    m_d->penPath.clear();
    if (!m_d->hasPaintAtLeastOnce) {
        paintAt(m_d->previousPaintInformation);
    } else if (m_d->smoothingOptions->smoothingType() != KisSmoothingOptions::NO_SMOOTHING) {
        finishStroke();
    }
    paintTap();
    m_d->strokeTimeoutTimer.stop();
    // the last events reach the screen a moment later
    if (KisPenLatency::enabled()) QTimer::singleShot(300, []() { KisPenLatency::strokeEnded(); });

    if(m_d->airbrushingTimer.isActive()) {
        m_d->airbrushingTimer.stop();
    }

    if (m_d->smoothingOptions->smoothingType() == KisSmoothingOptions::STABILIZER) {
        stabilizerEnd();
    }

    if (m_d->asyncUpdateHelper.isActive()) {
        m_d->asyncUpdateHelper.endUpdateStream();
    }

    /**
     * There might be some timer events still pending, so
     * we should cancel them. Use this flag for the purpose.
     * Please note that we are not in MT here, so no mutex
     * is needed
     */
    m_d->strokeInfos.clear();

    // last update to complete rendering if there is still something pending
    m_d->strokesFacade->addJob(m_d->strokeId,
       new KisAsynchronousStrokeUpdateHelper::UpdateData(true));

    m_d->strokesFacade->endStroke(m_d->strokeId);
    m_d->strokeId.clear();
    m_d->infoBuilder->reset();
    Q_EMIT sigStrokeEnded();
}

void KisToolFreehandHelper::repaintAs(const QVector<KisPaintInformation> &points)
{
    if (!m_d->strokeId || points.size() < 2) return;

    KisImageSP image = m_d->resources->image();
    KisNodeSP node = m_d->resources->currentNode();
    KisStrokesFacade *strokesFacade = m_d->strokesFacade;
    cancelPaint();

    const qreal startAngle = KisAlgebra2D::directionBetweenPoints(points[0].pos(), points[1].pos(), 0.0);
    initPaintImpl(startAngle, points.first(), m_d->resourceManager, image, node, strokesFacade, node);
    // painted as given, without the stabilizer's delay
    m_d->stabilizerPollTimer.stop();
    if (m_d->stabilizerDelayedPaintHelper.running()) {
        m_d->stabilizerDelayedPaintHelper.cancel();
    }
    m_d->airbrushingTimer.stop();
    m_d->usingStabilizer = false;

    for (int i = 1; i < points.size(); i++) {
        paintLine(points[i - 1], points[i]);
    }

    if (m_d->asyncUpdateHelper.isActive()) {
        m_d->asyncUpdateHelper.endUpdateStream();
    }
    m_d->strokeInfos.clear();
    m_d->strokesFacade->addJob(m_d->strokeId,
       new KisAsynchronousStrokeUpdateHelper::UpdateData(true));
    m_d->strokesFacade->endStroke(m_d->strokeId);
    m_d->strokeId.clear();
    m_d->infoBuilder->reset();
    Q_EMIT sigStrokeEnded();
}

void KisToolFreehandHelper::paintPoints(const QVector<KisPaintInformation> &points, KisImageWSP image, KisNodeSP node)
{
    if (m_d->strokeId || points.size() < 2 || !image || !node || !m_d->resourceManager || !m_d->strokesFacade) return;
    const qreal startAngle = KisAlgebra2D::directionBetweenPoints(points[0].pos(), points[1].pos(), 0.0);
    initPaintImpl(startAngle, points.first(), m_d->resourceManager, image, node, m_d->strokesFacade, node);
    m_d->stabilizerPollTimer.stop();
    if (m_d->stabilizerDelayedPaintHelper.running()) {
        m_d->stabilizerDelayedPaintHelper.cancel();
    }
    m_d->airbrushingTimer.stop();
    m_d->usingStabilizer = false;

    for (int i = 1; i < points.size(); i++) {
        paintLine(points[i - 1], points[i]);
    }

    if (m_d->asyncUpdateHelper.isActive()) {
        m_d->asyncUpdateHelper.endUpdateStream();
    }
    m_d->strokeInfos.clear();
    m_d->strokesFacade->addJob(m_d->strokeId,
       new KisAsynchronousStrokeUpdateHelper::UpdateData(true));
    m_d->strokesFacade->endStroke(m_d->strokeId);
    m_d->strokeId.clear();
    m_d->infoBuilder->reset();
}

QString KisToolFreehandHelper::transactionText() const
{
    return m_d->transactionText.toString();
}

QTime KisToolFreehandHelper::strokeStartedAt() const
{
    return m_d->startedAt;
}

bool KisToolFreehandHelper::hasLastStroke() const
{
    KisImageSP image = m_d->piecesImage;
    return !m_d->pieces.isEmpty() && image && m_d->piecesNode && image->animationInterface()->currentUITime() == m_d->piecesTime;
}

KisImageWSP KisToolFreehandHelper::lastStrokeImage() const
{
    return m_d->piecesImage;
}

KisNodeSP KisToolFreehandHelper::lastStrokeNode() const
{
    return m_d->piecesNode;
}

QString KisToolFreehandHelper::smoothingKey() const
{
    const KisSmoothingOptions &o = *m_d->smoothingOptions;
    if (o.smoothingType() == KisSmoothingOptions::STEADY) {
        return QStringLiteral("steady %1 %2").arg(o.steadiness()).arg(o.pressureStrength());
    }
    return QStringLiteral("%1 %2 %3 %4 %5 %6 %7 %8 %9 %10")
        .arg(int(o.smoothingType())).arg(o.smoothnessDistanceMin()).arg(o.smoothnessDistanceMax()).arg(o.tailAggressiveness())
        .arg(o.pressureStrength()).arg(o.useScalableDistance()).arg(o.useDelayDistance()).arg(o.delayDistance())
        .arg(o.finishStabilizedCurve()).arg(o.stabilizeSensors());
}

bool KisToolFreehandHelper::canReplayLastStroke() const
{
    KisImageSP image = m_d->piecesImage;
    KisNodeSP node = m_d->piecesNode;
    if (isRunning() || m_d->pieces.isEmpty() || !image || !node || !m_d->strokesFacade) return false;
    if (smoothingKey() != m_d->piecesSmoothing && !m_d->rawInputs.isEmpty()) {
        // the stabilizer is replayed a sample per millisecond, on this thread: not for a pen held for minutes
        const qreal duration = m_d->rawInputs.last().currentTime() - m_d->rawInputs.first().currentTime();
        if (m_d->smoothingOptions->smoothingType() == KisSmoothingOptions::STABILIZER && duration > 60000) return false;
    }
    return true;
}

KisPaintInformation KisToolFreehandHelper::lastInput() const
{
    return m_d->lastInput;
}

bool KisToolFreehandHelper::replayLastStroke()
{
    if (!canReplayLastStroke()) return false;
    KisImageSP image = m_d->piecesImage;
    KisNodeSP node = m_d->piecesNode;
    if (smoothingKey() != m_d->piecesSmoothing && !m_d->rawInputs.isEmpty()) {
        replayFromInput();
        return true;
    }

    m_d->replaying = true;
    initPaintImpl(m_d->piecesStartAngle, m_d->piecesStart, m_d->resourceManager, image, node,
                  m_d->strokesFacade, node, m_d->piecesBounds);
    // painted as it was, without timers of its own
    m_d->stabilizerPollTimer.stop();
    if (m_d->stabilizerDelayedPaintHelper.running()) {
        m_d->stabilizerDelayedPaintHelper.cancel();
    }
    m_d->airbrushingTimer.stop();
    m_d->usingStabilizer = false;

    Q_FOREACH (const Private::Piece &piece, m_d->pieces) {
        switch (piece.kind) {
        case Private::Piece::At:
            paintAt(piece.strokeInfoId, piece.pi1);
            break;
        case Private::Piece::Line:
            paintLine(piece.strokeInfoId, piece.pi1, piece.pi2);
            break;
        case Private::Piece::Bezier:
            paintBezierCurve(piece.strokeInfoId, piece.pi1, piece.control1, piece.control2, piece.pi2);
            break;
        }
    }

    if (m_d->asyncUpdateHelper.isActive()) {
        m_d->asyncUpdateHelper.endUpdateStream();
    }
    m_d->strokeInfos.clear();
    m_d->strokesFacade->addJob(m_d->strokeId,
       new KisAsynchronousStrokeUpdateHelper::UpdateData(true));
    m_d->strokesFacade->endStroke(m_d->strokeId);
    m_d->strokeId.clear();
    m_d->replaying = false;
    return true;
}

void KisToolFreehandHelper::replayFromInput()
{
    KisImageSP image = m_d->piecesImage;
    KisNodeSP node = m_d->piecesNode;

    m_d->replaying = true;
    m_d->rerecording = true;
    m_d->pieces.clear();
    initPaintImpl(m_d->piecesStartAngle, m_d->piecesStart, m_d->resourceManager, image, node,
                  m_d->strokesFacade, node, m_d->piecesBounds);
    // all at once, without timers of its own
    m_d->stabilizerPollTimer.stop();
    if (m_d->stabilizerDelayedPaintHelper.running()) {
        m_d->stabilizerDelayedPaintHelper.cancel();
    }
    m_d->airbrushingTimer.stop();
    m_d->usingStabilizer = false;

    const KisSmoothingOptions::SmoothingType type = m_d->smoothingOptions->smoothingType();
    if (type == KisSmoothingOptions::STABILIZER) {
        // the pen as the stabilizer's timer takes it: where it was, each millisecond
        QVector<KisPaintInformation> samples;
        int at = 0;
        const qreal start = m_d->rawInputs.first().currentTime();
        for (qreal time = start; time <= m_d->rawInputs.last().currentTime(); time += 1.0) {
            while (at + 1 < m_d->rawInputs.size() && m_d->rawInputs[at + 1].currentTime() <= time) at++;
            samples << m_d->rawInputs[at];
        }
        if (m_d->smoothingOptions->finishStabilizedCurve()) {
            for (int i = 0; i < m_d->stabilizerDeque.size(); i++) samples << m_d->rawInputs.last();
        }
        Q_FOREACH (const KisPaintInformation &sample, samples) {
            // as stabilizerPollAndPaint() does
            if (m_d->smoothingOptions->useDelayDistance()) {
                const qreal reach = m_d->smoothingOptions->delayDistance() / m_d->resources->effectiveZoom();
                if (QLineF(sample.pos(), m_d->previousPaintInformation.pos()).length() <= reach) {
                    if (m_d->stabilizerDeque.head().pos() != m_d->previousPaintInformation.pos()) {
                        for (KisPaintInformation &queued : m_d->stabilizerDeque) queued = m_d->previousPaintInformation;
                    }
                    continue;
                }
            }
            const KisPaintInformation info = getStabilizedPaintInfo(m_d->stabilizerDeque, sample);
            info.setCurrentTime(sample.currentTime());
            paintLine(m_d->previousPaintInformation, info);
            m_d->previousPaintInformation = info;
            m_d->stabilizerDeque.dequeue();
            m_d->stabilizerDeque.enqueue(sample);
        }
        if (!m_d->hasPaintAtLeastOnce) paintAt(m_d->previousPaintInformation);
        m_d->usingStabilizer = false;
    } else {
        Q_FOREACH (KisPaintInformation info, m_d->rawInputs) {
            paint(info);
        }
        if (m_d->steady) paintSteady(true);
        if (!m_d->hasPaintAtLeastOnce) {
            paintAt(m_d->previousPaintInformation);
        } else if (type != KisSmoothingOptions::NO_SMOOTHING) {
            finishStroke();
        }
    }
    paintTap();
    m_d->strokeTimeoutTimer.stop();
    m_d->steadyTimer.stop();
    m_d->steady.reset();

    if (m_d->asyncUpdateHelper.isActive()) {
        m_d->asyncUpdateHelper.endUpdateStream();
    }
    m_d->strokeInfos.clear();
    m_d->strokesFacade->addJob(m_d->strokeId,
       new KisAsynchronousStrokeUpdateHelper::UpdateData(true));
    m_d->strokesFacade->endStroke(m_d->strokeId);
    m_d->strokeId.clear();
    m_d->piecesSmoothing = smoothingKey();
    m_d->replaying = false;
    m_d->rerecording = false;
}

void KisToolFreehandHelper::cancelPaint()
{
    if (!m_d->strokeId) return;
    KisPenRecorder::end();
    // nothing of it to paint again with the next brush
    m_d->forget();

    m_d->strokeTimeoutTimer.stop();
    m_d->steadyTimer.stop();
    m_d->steady.reset();
    m_d->steadyWaiting.clear();
    m_d->penPath.clear();

    if (m_d->airbrushingTimer.isActive()) {
        m_d->airbrushingTimer.stop();
    }

    if (m_d->asyncUpdateHelper.isActive()) {
        m_d->asyncUpdateHelper.cancelUpdateStream();
    }

    if (m_d->stabilizerPollTimer.isActive()) {
        m_d->stabilizerPollTimer.stop();
    }

    if (m_d->stabilizerDelayedPaintHelper.running()) {
        m_d->stabilizerDelayedPaintHelper.cancel();
    }

    // see a comment in endPaint()
    m_d->strokeInfos.clear();

    m_d->strokesFacade->cancelStroke(m_d->strokeId);
    m_d->strokeId.clear();

}

int KisToolFreehandHelper::elapsedStrokeTime() const
{
    return m_d->strokeTime.elapsed();
}

void KisToolFreehandHelper::stabilizerStart(KisPaintInformation firstPaintInfo)
{
    m_d->usingStabilizer = true;
    // FIXME: Ugly hack, this is no a "distance" in any way
    int sampleSize = qRound(m_d->effectiveSmoothnessDistance(firstPaintInfo.drawingSpeed()));
    sampleSize = qMax(3, sampleSize);

    // Fill the deque with the current value repeated until filling the sample
    m_d->stabilizerDeque.clear();
    for (int i = sampleSize; i > 0; i--) {
        m_d->stabilizerDeque.enqueue(firstPaintInfo);
    }

    // Poll and draw regularly
    KisConfig cfg(true);
    int stabilizerSampleSize = cfg.stabilizerSampleSize();
    m_d->stabilizerPollTimer.setInterval(stabilizerSampleSize);
    m_d->stabilizerPollTimer.start();

    bool delayedPaintEnabled = cfg.stabilizerDelayedPaint();
    if (delayedPaintEnabled) {
        m_d->stabilizerDelayedPaintHelper.start(firstPaintInfo);
    }

    m_d->stabilizedSampler.clear();
    m_d->stabilizedSampler.addEvent(firstPaintInfo);
}

KisPaintInformation
KisToolFreehandHelper::getStabilizedPaintInfo(const QQueue<KisPaintInformation> &queue,
                                              const KisPaintInformation &lastPaintInfo)
{
    KisPaintInformation result(lastPaintInfo.pos(),
                               lastPaintInfo.pressure(),
                               lastPaintInfo.xTilt(),
                               lastPaintInfo.yTilt(),
                               lastPaintInfo.rotation(),
                               lastPaintInfo.tangentialPressure(),
                               lastPaintInfo.perspective(),
                               elapsedStrokeTime(),
                               lastPaintInfo.drawingSpeed());

    result.setCanvasRotation(lastPaintInfo.canvasRotation());
    result.setCanvasMirroredH(lastPaintInfo.canvasMirroredH());
    result.setCanvasMirroredV(lastPaintInfo.canvasMirroredV());
    result.setTiltDirectionOffset(lastPaintInfo.tiltDirectionOffset());

    if (queue.size() > 1) {
        QQueue<KisPaintInformation>::const_iterator it = queue.constBegin();
        QQueue<KisPaintInformation>::const_iterator end = queue.constEnd();

        /**
         * The first point is going to be overridden by lastPaintInfo, skip it.
         */
        it++;
        int i = 2;

        while (it != end) {
            qreal k = qreal(i - 1) / i; // coeff for uniform averaging
            result.KisPaintInformation::mixOtherOnlyPosition(k, *it);
            it++;
            i++;
        }

        if (m_d->smoothingOptions->stabilizeSensors()) {
            /**
             * The pen's sensors are evened out only over a few milliseconds around the middle of the queue,
             * where the pen was at the averaged position: pressure still follows the hand at any strength.
             * The samples in time order are the queue without its oldest one, then lastPaintInfo.
             */
            const int count = queue.size();
            auto sample = [&](int index) -> const KisPaintInformation & {
                return index < count - 1 ? queue[index + 1] : lastPaintInfo;
            };
            const int middle = count / 2;
            const int reach = qMin(middle, stabilizedSensorsReach);
            KisPaintInformation sensors(sample(middle - reach));
            int mixed = 1;
            for (int index = middle - reach + 1; index <= qMin(count - 1, middle + reach); index++) {
                mixed++;
                sensors.mixOtherWithoutTime(qreal(mixed - 1) / mixed, sample(index));
            }
            result = KisPaintInformation(result.pos(),
                                         sensors.pressure(),
                                         sensors.xTilt(),
                                         sensors.yTilt(),
                                         sensors.rotation(),
                                         sensors.tangentialPressure(),
                                         sensors.perspective(),
                                         elapsedStrokeTime(),
                                         sensors.drawingSpeed());
            result.setCanvasRotation(lastPaintInfo.canvasRotation());
            result.setCanvasMirroredH(lastPaintInfo.canvasMirroredH());
            result.setCanvasMirroredV(lastPaintInfo.canvasMirroredV());
            result.setTiltDirectionOffset(lastPaintInfo.tiltDirectionOffset());
        }
    }

    return result;
}

void KisToolFreehandHelper::stabilizerPollAndPaint()
{
    KisStabilizedEventsSampler::iterator it;
    KisStabilizedEventsSampler::iterator end;
    std::tie(it, end) = m_d->stabilizedSampler.range();
    QVector<KisPaintInformation> delayedPaintTodoItems;

    for (; it != end; ++it) {
        KisPaintInformation sampledInfo = *it;

        bool canPaint = true;

        if (m_d->smoothingOptions->useDelayDistance()) {
            const qreal R = m_d->smoothingOptions->delayDistance() /
                    m_d->resources->effectiveZoom();

            QPointF diff = sampledInfo.pos() - m_d->previousPaintInformation.pos();
            qreal dx = sqrt(pow2(diff.x()) + pow2(diff.y()));

            if (!(dx > R)) {
                if (m_d->resources->needsAirbrushing()) {
                    sampledInfo.setPos(m_d->previousPaintInformation.pos());
                }
                else {
                    canPaint = false;
                }
            }
        }

        if (canPaint) {
            KisPaintInformation newInfo = getStabilizedPaintInfo(m_d->stabilizerDeque, sampledInfo);

            if (m_d->stabilizerDelayedPaintHelper.running()) {
                delayedPaintTodoItems.append(newInfo);
            } else {
                paintLine(m_d->previousPaintInformation, newInfo);
            }
            m_d->previousPaintInformation = newInfo;

            // Push the new entry through the queue
            m_d->stabilizerDeque.dequeue();
            m_d->stabilizerDeque.enqueue(sampledInfo);
        } else if (m_d->stabilizerDeque.head().pos() != m_d->previousPaintInformation.pos()) {
            QQueue<KisPaintInformation>::iterator it = m_d->stabilizerDeque.begin();
            QQueue<KisPaintInformation>::iterator end = m_d->stabilizerDeque.end();

            while (it != end) {
                *it = m_d->previousPaintInformation;
                ++it;
            }
        }
    }

    m_d->stabilizedSampler.clear();

    if (m_d->stabilizerDelayedPaintHelper.running()) {
        m_d->stabilizerDelayedPaintHelper.update(delayedPaintTodoItems);
    } else {
        Q_EMIT requestExplicitUpdateOutline();
    }
}

void KisToolFreehandHelper::stabilizerEnd()
{
    // Stop the timer
    m_d->stabilizerPollTimer.stop();

    // Finish the line
    if (m_d->smoothingOptions->finishStabilizedCurve()) {
        // Process all the existing events first
        stabilizerPollAndPaint();

        // Draw the finish line with pending events and a time override
        m_d->stabilizedSampler.addFinishingEvent(m_d->stabilizerDeque.size());
        stabilizerPollAndPaint();
    }

    if (m_d->stabilizerDelayedPaintHelper.running()) {
        m_d->stabilizerDelayedPaintHelper.end();
    }
    m_d->usingStabilizer = false;
}

void KisToolFreehandHelper::slotSmoothingTypeChanged()
{
    if (!isRunning() || m_d->steady) {
        return;
    }
    KisSmoothingOptions::SmoothingType currentSmoothingType =
            m_d->smoothingOptions->smoothingType();
    if (m_d->usingStabilizer
            && (currentSmoothingType != KisSmoothingOptions::STABILIZER)) {
        stabilizerEnd();
    } else if (!m_d->usingStabilizer
            && (currentSmoothingType == KisSmoothingOptions::STABILIZER)) {
        stabilizerStart(m_d->previousPaintInformation);
    }
}

void KisToolFreehandHelper::finishStroke()
{
    if (m_d->haveTangent) {
        m_d->haveTangent = false;

        QPointF newTangent = (m_d->previousPaintInformation.pos() - m_d->olderPaintInformation.pos()) /
            qMax(qreal(1.0), m_d->previousPaintInformation.currentTime() - m_d->olderPaintInformation.currentTime());

        paintBezierSegment(m_d->olderPaintInformation,
                           m_d->previousPaintInformation,
                           m_d->previousTangent,
                           newTangent);
    }
    
}

void KisToolFreehandHelper::doAirbrushing()
{
    // Check that the stroke hasn't ended.
    if (!m_d->strokeInfos.isEmpty()) {

        // Add a new painting update at a point identical to the previous one, except for the time
        // and speed information.
        const KisPaintInformation &prevPaint = m_d->previousPaintInformation;
        KisPaintInformation nextPaint(prevPaint.pos(),
                                      prevPaint.pressure(),
                                      prevPaint.xTilt(),
                                      prevPaint.yTilt(),
                                      prevPaint.rotation(),
                                      prevPaint.tangentialPressure(),
                                      prevPaint.perspective(),
                                      elapsedStrokeTime(),
                                      0.0);
        nextPaint.setCanvasRotation(prevPaint.canvasRotation());
        nextPaint.setCanvasMirroredH(prevPaint.canvasMirroredH());
        nextPaint.setCanvasMirroredV(prevPaint.canvasMirroredV());
        if (m_d->steady) {
            // more paint where the line has got to; the pen itself didn't move
            if (m_d->steadyWaiting.isEmpty()) {
                paintLine(prevPaint, nextPaint);
                m_d->previousPaintInformation = nextPaint;
            }
            m_d->airbrushingTimer.start();
            return;
        }
        paint(nextPaint);
    }
}

int KisToolFreehandHelper::computeAirbrushTimerInterval() const
{
    qreal realInterval = m_d->resources->airbrushingInterval() * AIRBRUSH_INTERVAL_FACTOR;
    return qMax(1, qFloor(realInterval));
}

qreal KisToolFreehandHelper::currentZoom() const
{
    return m_d->resourceManager ? m_d->resourceManager->resource(KoCanvasResource::EffectiveZoom).toReal() : 1.0;
}

qreal KisToolFreehandHelper::currentPhysicalZoom() const
{
    return m_d->resourceManager ? m_d->resourceManager->resource(KoCanvasResource::EffectivePhysicalZoom).toReal() : 1.0;
}

void KisToolFreehandHelper::paintAt(int strokeInfoId,
                                    const KisPaintInformation &pi)
{
    updateCurrentBrushPosition(pi.pos());
    m_d->hasPaintAtLeastOnce = true;
    if ((m_d->recording && !m_d->replaying) || m_d->rerecording) m_d->record({Private::Piece::At, strokeInfoId, pi, {}, {}, {}});
    m_d->strokesFacade->addJob(m_d->strokeId,
                               new FreehandStrokeStrategy::Data(strokeInfoId, pi));

}

void KisToolFreehandHelper::paintLine(int strokeInfoId,
                                      const KisPaintInformation &pi1,
                                      const KisPaintInformation &pi2)
{
    updateCurrentBrushPosition(pi2.pos());
    m_d->hasPaintAtLeastOnce = true;
    if ((m_d->recording && !m_d->replaying) || m_d->rerecording) m_d->record({Private::Piece::Line, strokeInfoId, pi1, {}, {}, pi2});
    m_d->strokesFacade->addJob(m_d->strokeId,
                               new FreehandStrokeStrategy::Data(strokeInfoId, pi1, pi2));

}

void KisToolFreehandHelper::paintBezierCurve(int strokeInfoId,
                                             const KisPaintInformation &pi1,
                                             const QPointF &control1,
                                             const QPointF &control2,
                                             const KisPaintInformation &pi2)
{
    updateCurrentBrushPosition(pi2.pos());

#ifdef DEBUG_BEZIER_CURVES
    KisPaintInformation tpi1;
    KisPaintInformation tpi2;

    tpi1 = pi1;
    tpi2 = pi2;

    tpi1.setPressure(0.3);
    tpi2.setPressure(0.3);

    paintLine(tpi1, tpi2);

    tpi1.setPressure(0.6);
    tpi2.setPressure(0.3);

    tpi1.setPos(pi1.pos());
    tpi2.setPos(control1);
    paintLine(tpi1, tpi2);

    tpi1.setPos(pi2.pos());
    tpi2.setPos(control2);
    paintLine(tpi1, tpi2);
#endif

    m_d->hasPaintAtLeastOnce = true;
    if ((m_d->recording && !m_d->replaying) || m_d->rerecording) m_d->record({Private::Piece::Bezier, strokeInfoId, pi1, control1, control2, pi2});
    m_d->strokesFacade->addJob(m_d->strokeId,
                               new FreehandStrokeStrategy::Data(strokeInfoId,
                                                                pi1, control1, control2, pi2));

}

void KisToolFreehandHelper::createPainters(QVector<KisFreehandStrokeInfo*> &strokeInfos,
                                           const KisDistanceInformation &startDist)
{
    strokeInfos << new KisFreehandStrokeInfo(startDist);
}

void KisToolFreehandHelper::paintAt(const KisPaintInformation &pi)
{
    paintAt(0, pi);
}

void KisToolFreehandHelper::paintLine(const KisPaintInformation &pi1,
                                      const KisPaintInformation &pi2)
{
    paintLine(0, pi1, pi2);
}

void KisToolFreehandHelper::paintBezierCurve(const KisPaintInformation &pi1,
                                             const QPointF &control1,
                                             const QPointF &control2,
                                             const KisPaintInformation &pi2)
{
    paintBezierCurve(0, pi1, control1, control2, pi2);
}
