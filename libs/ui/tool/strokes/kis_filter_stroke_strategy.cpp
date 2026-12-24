/*
 *  SPDX-FileCopyrightText: 2013 Dmitry Kazakov <dimula73@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "kis_filter_stroke_strategy.h"

#include <QElapsedTimer>
#include <KoUpdater.h>
#include "KisUpdatePacer.h"
#include "KisCoarseFilterPreview.h"
#include "KisFilterStop.h"

#include <filter/kis_filter.h>
#include <filter/kis_filter_configuration.h>
#include <krita_utils.h>
#include <kis_layer_utils.h>
#include <kis_raster_keyframe_channel.h>
#include <kis_transaction.h>
#include <kis_paint_device_frames_interface.h>
#include <KisRunnableStrokeJobUtils.h>
#include <KisRunnableStrokeJobsInterface.h>
#include <KoCompositeOpRegistry.h>
#include "kis_image_config.h"
#include "kis_image_animation_interface.h"
#include "kis_painter.h"
#include "KisAnimAutoKey.h"
#include <commands_new/KisDisableDirtyRequestsCommand.h>
#include <QThread>
#include <cmath>

namespace {
/**
 * Patches for a filter that reads \p margin pixels around what it writes: each patch reads its own area and the
 * margin all around, so wide filters (a large blur, a lens glow) take patches about twice their reach across
 * instead of rereading many times their area, while there are still enough patches for every thread.
 */
QSize patchSizeFor(int margin, const QRect &rect, QSize base)
{
    const int threads = qMax(1, QThread::idealThreadCount());
    const int enough = int(std::sqrt(qreal(rect.width()) * rect.height() / threads));
    const int side = qMin(2 * margin, enough);
    if (side <= base.width() && side <= base.height()) return base;
    const int rounded = (side + 63) / 64 * 64;
    return QSize(qMax(base.width(), rounded), qMax(base.height(), rounded));
}

/// \p rect at a level of detail; at full size it stays as it is, odd edges and all
QRect scaledRect(const QRect &rect, int lod)
{
    return lod > 0 ? KisLodTransformBase::scaledRect(rect, lod) : rect;
}

/// How far \p filter reads around what it writes, at full size
int marginOf(const KisFilter *filter, const KisFilterConfigurationSP config)
{
    const QRect probe(0, 0, 64, 64);
    const QRect needed = filter->neededRect(probe, config, 0);
    return qMax(qMax(probe.left() - needed.left(), needed.right() - probe.right()),
                qMax(probe.top() - needed.top(), needed.bottom() - probe.bottom()));
}
} // namespace


struct KisFilterStrokeStrategy::Private {
    Private()
        : updatesFacade(0)
        , levelOfDetail(0)
    {
    }

    Private(const Private &rhs)
        : filter(rhs.filter)
        , filterConfig(rhs.filterConfig)
        , node(rhs.node)
        , targetDevice(rhs.targetDevice)
        , activeSelection(rhs.activeSelection)
        , image(rhs.image)
        , updatesFacade(rhs.updatesFacade)
        , levelOfDetail(0)
        , cancelledUpdates(rhs.cancelledUpdates)

    {
        KIS_ASSERT_RECOVER_RETURN(!rhs.levelOfDetail);
    }

    KisFilterSP filter;
    KisFilterConfigurationSP filterConfig;
    KisNodeSP node;
    KisPaintDeviceSP targetDevice;
    KisSelectionSP activeSelection;
    KisImageSP image;
    KisUpdatesFacade *updatesFacade;
    int levelOfDetail;

    ExternalCancelUpdatesStorageSP cancelledUpdates;
    OutcomeSP outcome {new Outcome};
    KisPaintDeviceSP source;
    /// What putting the source back changed
    QRect restored;
    QRect nextExternalUpdateRect;
    bool hasBeenLodCloned = false;

    /// Set for a progressive preview (see setProgressivePreview)
    KisFilterStrokeStrategy::PreviewHandleSP preview;
    int coarsestLevel {6};
    int displayLevel {0};
    QRect visible;
    QMutex progressMutex;
    QWeakPointer<KisProcessingVisitor::ProgressHelper> progress;
    /// The coarse pass while it is being written to the target
    QScopedPointer<KisTransaction> coarseWriting;
    /// The coarse pass written to the target, not in the history: undone before the full pass is written or on cancel
    QSharedPointer<KUndo2Command> coarse;
    /// Makes a coarse pass at a level of detail, kept for the stroke (its passes ask for the next one through it)
    QSharedPointer<std::function<void(int)>> coarsePass;
};

KisFilterStrokeStrategy::PreviewHandleSP KisFilterStrokeStrategy::setProgressivePreview(bool progressive, int coarsestLevel, int displayLevel, const QRect &visible)
{
    m_d->visible = visible;
    m_d->coarsestLevel = coarsestLevel;
    m_d->displayLevel = displayLevel;
    m_d->preview = progressive ? PreviewHandleSP(new PreviewHandle) : PreviewHandleSP();
    return m_d->preview;
}

KisFilterStrokeStrategy::OutcomeSP KisFilterStrokeStrategy::outcome() const
{
    return m_d->outcome;
}

void KisFilterStrokeStrategy::setSource(KisPaintDeviceSP source)
{
    m_d->source = source;
}

void KisFilterStrokeStrategy::tryCancelCurrentStrokeJobAsync()
{
    if (m_d->preview) {
        QMutexLocker l(&m_d->preview->mutex);
        m_d->preview->cancelled = true;
        m_d->preview->stop = true;
        m_d->preview->wake.wakeAll();
    }
    QMutexLocker l(&m_d->progressMutex);
    if (QSharedPointer<KisProcessingVisitor::ProgressHelper> progress = m_d->progress.toStrongRef()) {
        progress->cancel();
    }
}

namespace
{
/// Runs \p filter on \p rect of \p device; once \p preview is cancelled it ends midway, and nobody looks at the device
void runFilter(const KisFilterSP &filter, KisPaintDeviceSP device, const QRect &rect, const KisFilterConfigurationSP &config, KoUpdater *updater,
               const KisFilterStrokeStrategy::PreviewHandleSP &preview)
{
    KisFilterStop::Scope scope(preview ? &preview->stop : nullptr);
    try {
        KisFilterStop::check();
        filter->processImpl(device, rect, config, updater);
    } catch (const KisFilterStop::Stopped &) {
    }
}
}

struct SubTaskSharedData {

    SubTaskSharedData(KisImageSP image, KisNodeSP node, int levelOfDetail,
                      KisSelectionSP selection, KisFilterSP filter, KisFilterConfigurationSP config,
                      KisFilterStrokeStrategy::FilterJobData* filterFrameData )
        : m_image(image)
        , m_node(node)
        , m_levelOfDetail(levelOfDetail)
        , m_targetDevice(node->paintDevice())
        , m_selection(selection)
        , m_filter(filter)
        , m_filterConfig(config)
        , m_storage(new KisLayerUtils::SwitchFrameCommand::SharedStorage()){

        m_frameTime = filterFrameData->frameTime;
        m_shouldSwitchTime = filterFrameData->frameTime != -1;

        m_shouldRedraw = !m_shouldSwitchTime || filterFrameData->frameTime == KisLayerUtils::fetchLayerActiveRasterFrameTime(m_node);
    }

    ~SubTaskSharedData(){}


    KisImageSP image() { return m_image; }

    KisNodeSP node() { return m_node; }

    int levelOfDetail() { return m_levelOfDetail; }

    KisPaintDeviceSP targetDevice() { return m_targetDevice; }

    KisSelectionSP selection() { return m_selection; }

    KisFilterSP filter() { return m_filter; }

    KisFilterConfigurationSP filterConfig() { return m_filterConfig; }

    int frameTime() {
        return m_frameTime;
    }

    bool shouldSwitchTime() { return m_shouldSwitchTime; }

    bool shouldRedraw() { return m_shouldRedraw; }

    KisLayerUtils::SwitchFrameCommand::SharedStorageSP storage() { return m_storage; }

public:
    KisPaintDeviceSP filterDevice;
    QRect filterDeviceBounds;
    QSharedPointer<KisTransaction> filterDeviceTransaction;
    QRect processRect;

private:
    KisImageSP m_image;
    KisNodeSP m_node;
    int m_levelOfDetail;
    KisPaintDeviceSP m_targetDevice;
    KisSelectionSP m_selection;
    KisFilterSP m_filter;
    KisFilterConfigurationSP m_filterConfig;
    bool m_shouldSwitchTime;
    bool m_shouldRedraw;
    int m_frameTime;
    KisLayerUtils::SwitchFrameCommand::SharedStorageSP m_storage;

};

using namespace KritaUtils;

KisFilterStrokeStrategy::KisFilterStrokeStrategy(KisFilterSP filter, KisFilterConfigurationSP filterConfig, KisResourcesSnapshotSP resources)
    : KisFilterStrokeStrategy(filter, filterConfig, resources, toQShared(new ExternalCancelUpdatesStorage()))
{
    // by default, cancellation updates are disabled, so we should enable them
    m_d->cancelledUpdates->shouldIssueCancellationUpdates.ref();
}

KisFilterStrokeStrategy::KisFilterStrokeStrategy(KisFilterSP filter,
                                                 KisFilterConfigurationSP filterConfig,
                                                 KisResourcesSnapshotSP resources,
                                                 ExternalCancelUpdatesStorageSP externalCancelUpdatesStorage)
    : KisStrokeStrategyUndoCommandBased(kundo2_i18nc("Filter as an effect", "Filter \"%1\"", filter->name()),
                                        false,
                                        resources->image().data())
    , m_d(new Private())
{
    m_d->filter = filter;
    m_d->filterConfig = filterConfig;
    m_d->node = resources->currentNode();
    m_d->targetDevice = resources->currentNode()->paintDevice();
    m_d->activeSelection = resources->activeSelection();
    m_d->image = resources->image();
    m_d->updatesFacade = resources->image().data();
    m_d->levelOfDetail = 0;
    m_d->cancelledUpdates = externalCancelUpdatesStorage;

    setNeedsExplicitCancel(true);
    setSupportsWrapAroundMode(true);
    enableJob(KisSimpleStrokeStrategy::JOB_INIT);
    enableJob(KisSimpleStrokeStrategy::JOB_DOSTROKE);
    enableJob(KisSimpleStrokeStrategy::JOB_CANCEL);
    enableJob(KisSimpleStrokeStrategy::JOB_FINISH);
}

KisFilterStrokeStrategy::KisFilterStrokeStrategy(const KisFilterStrokeStrategy &rhs, int levelOfDetail)
    : KisStrokeStrategyUndoCommandBased(rhs)
    , m_d(new Private(*rhs.m_d))
{
    m_d->levelOfDetail = levelOfDetail;
}

KisFilterStrokeStrategy::~KisFilterStrokeStrategy()
{
    delete m_d;
}

void KisFilterStrokeStrategy::initStrokeCallback()
{
    KisStrokeStrategyUndoCommandBased::initStrokeCallback();

    qSwap(m_d->nextExternalUpdateRect, m_d->cancelledUpdates->updateRect);
    KisLodTransform t(m_d->levelOfDetail);
    m_d->nextExternalUpdateRect = t.map(m_d->nextExternalUpdateRect);

    KUndo2Command *autoKeyframeCommand =
        KisAutoKey::tryAutoCreateDuplicatedFrame(m_d->node->paintDevice(),
                                                 KisAutoKey::SupportsLod);
    if (autoKeyframeCommand) {
        runAndSaveCommand(toQShared(autoKeyframeCommand), KisStrokeJobData::BARRIER, KisStrokeJobData::NORMAL);
    }
}


void KisFilterStrokeStrategy::doStrokeCallback(KisStrokeJobData *data)
{
    FilterJobData *filterFrameData = dynamic_cast<FilterJobData*>(data);
    KisRunnableStrokeJobData *jobData = dynamic_cast<KisRunnableStrokeJobData*>(data);

    // Populate list of jobs for filter application...
    if (filterFrameData) {

        QVector<KisRunnableStrokeJobData*> jobs;

        QSharedPointer<SubTaskSharedData> shared( new SubTaskSharedData(m_d->image, m_d->node, m_d->levelOfDetail,
                                                                        m_d->activeSelection, m_d->filter, m_d->filterConfig, filterFrameData) );
        QSharedPointer<KisProcessingVisitor::ProgressHelper> progress( new KisProcessingVisitor::ProgressHelper(m_d->node) );
        if (m_d->preview) {
            QMutexLocker l(&m_d->progressMutex);
            m_d->progress = progress;
        }
        QSharedPointer<QElapsedTimer> started(new QElapsedTimer);
        started->start();
        KisUpdatePacer::log(QStringLiteral("filter stroke starts (lod %1)").arg(m_d->levelOfDetail));
        addJobSequential(jobs, [this, shared, progress](){
            // Switch time if necessary..
            if (shared->shouldSwitchTime()) {
                runAndSaveCommand( toQShared( new KisLayerUtils::SwitchFrameCommand(shared->image(), shared->frameTime(), false, shared->storage()) )
                                   , KisStrokeJobData::BARRIER, KisStrokeJobData::NORMAL);
            }

            if (m_d->source) {
                KisPaintDeviceSP target = shared->targetDevice();
                m_d->restored = target->extent() | m_d->source->extent();
                KisTransaction restoring(target);
                KisPainter::copyAreaOptimized(m_d->restored.topLeft(), m_d->source, target, m_d->restored);
                runAndSaveCommand(toQShared(restoring.endAndTake()), KisStrokeJobData::BARRIER, KisStrokeJobData::EXCLUSIVE);
                m_d->nextExternalUpdateRect |= m_d->restored;
            }

            // Copy snapshot of targetDevice for filter processing..
            shared->filterDevice = new KisPaintDevice(*shared->targetDevice());

            // Update all necessary rect data based on contents of frame..
            shared->filterDeviceBounds = shared->filterDevice->exactBounds();

            if (shared->filter()->needsTransparentPixels(shared->filterConfig().data(), shared->targetDevice()->colorSpace())) {
                shared->filterDeviceBounds |= shared->targetDevice()->defaultBounds()->bounds();
            }

            shared->processRect = shared->filter()->changedRect(shared->filterDeviceBounds, shared->filterConfig(), shared->levelOfDetail());
            shared->processRect &= shared->targetDevice()->defaultBounds()->bounds();

            //If we're dealing with some kind of transparency mask, we will create a compositionSourceDevice instead.
            //  Carry over from commit ca810f85 ...
            if (shared->selection() ||
                    (shared->targetDevice()->colorSpace() != shared->targetDevice()->compositionSourceColorSpace() &&
                    *shared->targetDevice()->colorSpace() != *shared->targetDevice()->compositionSourceColorSpace())) {

                shared->filterDevice = shared->targetDevice()->createCompositionSourceDevice(shared->targetDevice());

                if (shared->selection()) {
                    shared->filterDeviceBounds &= shared->selection()->selectedRect();
                }
            }
            // only what the selection lets through is written: the rest needn't be made
            if (shared->selection()) {
                shared->processRect &= shared->selection()->selectedRect();
            }

            auto startFull = [this, shared, progress]() {
                // Filter device needs a transaction to prevent grid-patch artifacts from multithreaded read/write.
                shared->filterDeviceTransaction.reset(new KisTransaction(shared->filterDevice));


                // Actually process the device

                QVector<KisRunnableStrokeJobData*> processJobs;

                if (shared->filter()->supportsThreading()) {
                    // Split stroke into patches...
                    const QSize size = patchSizeFor(marginOf(shared->filter().data(), shared->filterConfig()) >> shared->levelOfDetail(),
                                                    shared->processRect, KritaUtils::optimalPatchSize());
                    QVector<QRect> patches = KritaUtils::splitRectIntoPatches(shared->processRect, size);

                    Q_FOREACH (const QRect &patch, patches) {
                        if (!patch.isEmpty()) {
                            addJobConcurrent(processJobs, [patch, shared, progress, preview = m_d->preview](){
                                runFilter(shared->filter(), shared->filterDevice, patch, shared->filterConfig(), progress->updater(), preview);
                            });
                        }
                    }
                } else {
                    if (!shared->processRect.isEmpty()) {
                        addJobSequential(processJobs, [shared, progress, preview = m_d->preview](){
                            runFilter(shared->filter(), shared->filterDevice, shared->processRect, shared->filterConfig(), progress->updater(), preview);
                        });
                    }
                }
                runnableJobsInterface()->addRunnableJobs(processJobs);
            };

            // waits while the settings may still change, \p ms at most; false: they did, nothing more is to be made
            auto settled = [this](qint64 ms) {
                if (!m_d->preview) return true;
                QMutexLocker l(&m_d->preview->mutex);
                QElapsedTimer waited;
                waited.start();
                while (!m_d->preview->released && !m_d->preview->cancelled) {
                    // once: read twice, it could come out negative, which waits forever
                    const qint64 remaining = ms - waited.elapsed();
                    if (remaining <= 0) break;
                    m_d->preview->wake.wait(&m_d->preview->mutex, static_cast<unsigned long>(remaining));
                }
                return !m_d->preview->cancelled;
            };
            // longer the slower the full pass will be: one started while the settings still change finishes its patches
            // in progress before the next settings show
            auto settleTime = [](qint64 estimate) { return qBound<qint64>(40, estimate / 8, 400); };

            // shown at the canvas's level of detail already, by the stroke's copy at that level
            if (m_d->preview && m_d->hasBeenLodCloned) {
                if (settled(settleTime(m_d->preview->fullEstimate.loadAcquire()))) startFull();
                return;
            }

            // what is on screen first, when that is well under all of it
            const int level = m_d->levelOfDetail;
            QRect shown = shared->processRect;
            if (m_d->preview && !m_d->visible.isEmpty() && !shared->filterDevice->defaultBounds()->wrapAroundMode()) {
                const QRect seen = shown & scaledRect(KisLodTransformBase::alignedRect(m_d->visible, level), level);
                const qreal all = qreal(shown.width()) * shown.height();
                if (!seen.isEmpty() && all > 2.0e6 && qreal(seen.width()) * seen.height() < 0.7 * all) shown = seen;
            }
            const bool part = shown != shared->processRect;

            // a progressive preview of a large region: the filter on a downscaled copy, upscaled and
            // shown first; the full pass replaces it once the settings settle
            // not for a layer that was moved (downscaling needs the copies at the same offset), nor when a
            // zoomed-out preview was shown already and this is the result being made
            const bool passes = m_d->preview && !shared->shouldSwitchTime() && !shared->filterDevice->x() && !shared->filterDevice->y();
            const int lod = passes
                ? qBound(0, qMin(KisCoarseFilterPreview::level(shared->filter(), shared->filterConfig(), shown, level), m_d->coarsestLevel - level), 6) : 0;
            if (!passes || (lod == 0 && !part) || shared->processRect.isEmpty()) {
                startFull();
                return;
            }

            // A pass at a level of detail: the filter on a downscaled copy, upscaled and written into the target in place of
            // the pass before. Zoomed out, the first is followed by one at the canvas's own resolution, on screen as
            // sharp as the result in a fraction of its time; then the full pass, once the settings settle.
            const int display = qBound(0, m_d->displayLevel - level, lod);
            auto coarsePass = QSharedPointer<std::function<void(int)>>::create();
            QWeakPointer<std::function<void(int)>> again = coarsePass;
            *coarsePass = [this, shared, startFull, display, settled, settleTime, again, shown, part, level](int lod) {
                struct Coarse {
                    KisPaintDeviceSP small;
                    KisPaintDeviceSP up;
                    QScopedPointer<KisTransaction> smallTransaction;
                    QElapsedTimer time;
                    qint64 filterStart = 0;
                    qint64 filterTime = 0;
                };
                QSharedPointer<Coarse> coarse(new Coarse);
                coarse->time.start();
                const KoColorSpace *space = shared->filterDevice->colorSpace();
                if (lod > 0) {
                    coarse->small = new KisPaintDevice(space);
                    coarse->small->setDefaultBounds(KisCoarseFilterPreview::lodBounds(shared->filterDevice->defaultBounds(), lod));
                    coarse->small->setDefaultPixel(shared->filterDevice->defaultPixel());
                } else {
                    coarse->small = new KisPaintDevice(*shared->filterDevice);
                }
                const QRect aligned = KisLodTransformBase::alignedRect(shown, lod);
                const QRect needed = KisLodTransformBase::alignedRect(shared->filter()->neededRect(aligned, shared->filterConfig().data(), level), lod);
                const QRect smallRect = scaledRect(aligned, lod);
                // upscaled into a device of its own, written into the target in one go
                coarse->up = new KisPaintDevice(space);
                coarse->up->setDefaultPixel(shared->filterDevice->defaultPixel());

                QVector<KisRunnableStrokeJobData*> coarseJobs;
                // downscaled in strips of whole tile rows, in parallel; below a quarter, from a quarter-size copy
                if (lod > 0) {
                    const int first = qMin(lod, 2);
                    KisPaintDeviceSP quarter = lod > first ? new KisPaintDevice(space) : coarse->small;
                    const int strip = 64 << first;
                    const QRect source = needed & KisLodTransformBase::alignedRect(shared->filterDevice->extent(), lod);
                    // downscaling reads a device's full size data: at a level of detail, a copy whose full size that is
                    KisPaintDeviceSP from = shared->filterDevice;
                    if (level > 0) {
                        from = new KisPaintDevice(space);
                        from->setDefaultPixel(shared->filterDevice->defaultPixel());
                        KisPainter::copyAreaOptimized(source.topLeft(), shared->filterDevice, from, source);
                    }
                    for (int y = source.top() - (source.top() % strip + strip) % strip; y <= source.bottom(); y += strip) {
                        const QRect part = QRect(source.left(), y, source.width(), strip) & source;
                        addJobConcurrent(coarseJobs, [from, quarter, part, first]() mutable {
                            from->generateLodCloneDevice(quarter, part, first);
                        });
                    }
                    if (quarter != coarse->small) {
                        addJobSequential(coarseJobs, [coarse, quarter, source, first, lod]() mutable {
                            quarter->generateLodCloneDevice(coarse->small, scaledRect(source, first), lod - first);
                        });
                    }
                }
                addJobSequential(coarseJobs, [coarse]() {
                    coarse->filterStart = coarse->time.elapsed();
                    // patches read the unfiltered pixels, not what a neighbor already wrote
                    coarse->smallTransaction.reset(new KisTransaction(coarse->small));
                });
                const QSize patchSize = KritaUtils::optimalPatchSize();
                const QSize smallPatch = patchSizeFor(marginOf(shared->filter().data(), shared->filterConfig()) >> (lod + level), smallRect,
                                                      QSize(qMax(64, patchSize.width() >> lod), qMax(64, patchSize.height() >> lod)));
                if (shared->filter()->supportsThreading()) {
                    Q_FOREACH (const QRect &patch, KritaUtils::splitRectIntoPatches(smallRect, smallPatch)) {
                        if (patch.isEmpty()) continue;
                        addJobConcurrent(coarseJobs, [shared, coarse, patch, preview = m_d->preview]() {
                            // filters expect an updater; the coarse pass reports no progress
                            KoDummyUpdaterHolder updater;
                            runFilter(shared->filter(), coarse->small, patch, shared->filterConfig(), updater.updater(), preview);
                        });
                    }
                } else {
                    addJobSequential(coarseJobs, [shared, coarse, smallRect, preview = m_d->preview]() {
                        KoDummyUpdaterHolder updater;
                        runFilter(shared->filter(), coarse->small, smallRect, shared->filterConfig(), updater.updater(), preview);
                    });
                }
                addJobSequential(coarseJobs, [coarse]() {
                    coarse->filterTime = coarse->time.elapsed() - coarse->filterStart;
                    delete coarse->smallTransaction->endAndTake();
                    coarse->smallTransaction.reset();
                });
                if (lod == 0) {
                    coarse->up = coarse->small;
                } else {
                    Q_FOREACH (const QRect &patch, KritaUtils::splitRectIntoPatches(shown, patchSize)) {
                        if (patch.isEmpty()) continue;
                        addJobConcurrent(coarseJobs, [coarse, patch, lod]() {
                            KisCoarseFilterPreview::upscale(coarse->small, coarse->up, patch, lod);
                        });
                    }
                }
                // the target written in one step, the pass before taken back in it, after the image's updates still
                // queued: an update between would show the target half written or without the effect (a flicker)
                addJobBarrier(coarseJobs, [this, shared, coarse, lod, startFull, display, settled, settleTime, again, shown, part, level]() {
                    const bool replacing = m_d->coarse;
                    if (replacing) {
                        m_d->updatesFacade->disableDirtyRequests();
                        m_d->coarse->undo();
                        m_d->coarse.clear();
                    }
                    m_d->coarseWriting.reset(new KisTransaction(shared->targetDevice()));
                    KisPainter::copyAreaOptimized(shown.topLeft(), coarse->up, shared->targetDevice(), shown, shared->selection());
                    m_d->coarse = toQShared(m_d->coarseWriting->endAndTake());
                    m_d->coarseWriting.reset();
                    if (replacing) m_d->updatesFacade->enableDirtyRequests();
                    KisUpdatePacer::log(QStringLiteral("filter coarse pass (lod %1) shown %2 ms").arg(lod + level).arg(coarse->time.elapsed()));
                    if (shared->shouldRedraw()) {
                        shared->node()->setDirty(shown);
                        m_d->nextExternalUpdateRect |= shown;
                    }
                    if (m_d->preview) m_d->preview->coarseShown.storeRelease(1);

                    QVector<KisRunnableStrokeJobData*> next;
                    const QSharedPointer<std::function<void(int)>> pass = again.toStrongRef();
                    if (lod > display && (display > 0 || part) && pass) {
                        // the canvas's own resolution next, unless the settings change at once (a drag goes on)
                        addJobSequential(next, [settled, pass, display]() {
                            if (settled(30)) (*pass)(display);
                        });
                    } else {
                        const QRect &all = shared->processRect;
                        const qreal share = qreal(all.width()) * all.height() / (qreal(shown.width()) * shown.height());
                        const qint64 wait = settleTime(qRound64((coarse->filterTime << (2 * lod)) * share));
                        addJobSequential(next, [settled, startFull, wait]() {
                            if (settled(wait)) startFull();
                        });
                    }
                    runnableJobsInterface()->addRunnableJobs(next);
                });
                runnableJobsInterface()->addRunnableJobs(coarseJobs);
            };
            m_d->coarsePass = coarsePass;
            (*coarsePass)(lod);

        });

        addJobSequential(jobs, [this, shared, started](){
            // We will first apply the transaction to the temporary filterDevice
            runAndSaveCommand(toQShared(shared->filterDeviceTransaction->endAndTake()), KisStrokeJobData::BARRIER, KisStrokeJobData::NORMAL);
            shared->filterDeviceTransaction.reset();

            const bool changed = shared->filterDeviceBounds.intersects(
                shared->filter()->neededRect(shared->processRect, shared->filterConfig().data(), shared->levelOfDetail()));

            // the coarse pass taken back first, so that undoing this restores the source, not it; without an update of
            // its own, which could run before the full pass is written and show the image without the effect
            const bool tookBack = m_d->coarse;
            if (tookBack) {
                m_d->updatesFacade->disableDirtyRequests();
                m_d->coarse->undo();
                m_d->coarse.clear();
            }
            if (m_d->levelOfDetail > 0 && m_d->preview) {
                m_d->preview->fullEstimate.storeRelease(int(qMin<qint64>(started->elapsed() << (2 * m_d->levelOfDetail), 1 << 20)));
            }
            if (!changed) {
                if (tookBack) {
                    m_d->updatesFacade->enableDirtyRequests();
                    if (shared->shouldRedraw()) shared->node()->setDirty(shared->processRect);
                }
                if (!m_d->restored.isEmpty()) shared->node()->setDirty(m_d->restored);
                return;
            }
            KisUpdatePacer::log(m_d->levelOfDetail > 0 ? QStringLiteral("filter coarse pass (lod %1) shown %2 ms").arg(m_d->levelOfDetail).arg(started->elapsed())
                                                       : QStringLiteral("filter full pass written"));

            // Make a transaction, change the target device, and "end" transaction.
            // Should be useful for undoing later.
            QScopedPointer<KisTransaction> workingTransaction( new KisTransaction(shared->targetDevice()) );
            KisPainter::copyAreaOptimized(shared->processRect.topLeft(), shared->filterDevice, shared->targetDevice(), shared->processRect, shared->selection());
            runAndSaveCommand( toQShared(workingTransaction->endAndTake()), KisStrokeJobData::BARRIER, KisStrokeJobData::EXCLUSIVE );
            if (tookBack) m_d->updatesFacade->enableDirtyRequests();

            if (shared->shouldRedraw()) {
                QRect extraUpdateRect;
                qSwap(extraUpdateRect, m_d->nextExternalUpdateRect);

                shared->node()->setDirty(shared->processRect | extraUpdateRect);

               /**
                * Save the last update to be able to restore the
                * original state on the cancellation (even when
                * the cancellation step is explicitly prohibited)
                */
                m_d->nextExternalUpdateRect = shared->processRect | m_d->restored;
            }
        });

        addJobSequential(jobs, [this, shared](){
            shared->image()->animationInterface()->invalidateFrame(shared->frameTime(), shared->node());
            if (shared->shouldSwitchTime()) {
                runAndSaveCommand( toQShared( new KisLayerUtils::SwitchFrameCommand(shared->image(), shared->frameTime(), true, shared->storage()) )
                                   , KisStrokeJobData::BARRIER, KisStrokeJobData::EXCLUSIVE);
            }
        });

        runnableJobsInterface()->addRunnableJobs(jobs);

    } else if (dynamic_cast<IdleBarrierData*>(data)) {
        /* noop, just delete that */
    } else if (jobData) {
        jobData->run();
    } else {
        KisStrokeStrategyUndoCommandBased::doStrokeCallback(data);
    }
}

void KisFilterStrokeStrategy::cancelStrokeCallback()
{
    using namespace KritaUtils;

    const bool shouldIssueCancellationUpdates = m_d->cancelledUpdates->shouldIssueCancellationUpdates;

    QVector<KisStrokeJobData *> jobs;

    jobs << new Data(toQShared(new KisDisableDirtyRequestsCommand(m_d->updatesFacade, KisDisableDirtyRequestsCommand::INITIALIZING)));
    // a coarse pass shown but its full pass not written yet is taken back too, once the image's updates still queued
    // have run: run after, they would read the layer taken back and show it without the effect for a moment (a
    // flicker at every step of a dragged slider)
    addJobBarrier(jobs, [this] () {
        if (m_d->coarseWriting) {
            m_d->coarseWriting->revert();
            m_d->coarseWriting.reset();
        }
        if (m_d->coarse) {
            m_d->coarse->undo();
            m_d->coarse.clear();
        }
    });
    KisStrokeStrategyUndoCommandBased::cancelStrokeCallbackImpl(jobs);
    if (m_d->levelOfDetail <= 0) {
        addJobBarrier(jobs, [this]() {
            m_d->outcome->sequence.storeRelease(m_d->targetDevice->sequenceNumber());
            m_d->outcome->over.storeRelease(1);
        });
    }
    jobs << new Data(toQShared(new KisDisableDirtyRequestsCommand(m_d->updatesFacade, KisDisableDirtyRequestsCommand::FINALIZING)));

    if (shouldIssueCancellationUpdates) {
        addJobSequential(jobs, [this] () {
            QRect updateRect =
                m_d->cancelledUpdates->updateRect |
                m_d->nextExternalUpdateRect;

            if (m_d->levelOfDetail <= 0) {
                updateRect |= m_d->cancelledUpdates->cancelledLod0UpdateRect;
            }

            if (!updateRect.isEmpty()) {
                m_d->node->setDirty(updateRect);
            }
        });
    } else if (!m_d->nextExternalUpdateRect.isEmpty()) {

        KisLodTransform t(m_d->levelOfDetail);
        m_d->cancelledUpdates->updateRect = t.mapInverted(m_d->nextExternalUpdateRect);

        if (!m_d->hasBeenLodCloned && m_d->levelOfDetail <= 0) {
            m_d->cancelledUpdates->cancelledLod0UpdateRect = m_d->nextExternalUpdateRect;
        }
    }

    addMutatedJobs(jobs);
}

void KisFilterStrokeStrategy::finishStrokeCallback()
{
    KisStrokeStrategyUndoCommandBased::finishStrokeCallback();
    if (m_d->levelOfDetail <= 0) {
        m_d->outcome->sequence.storeRelease(m_d->targetDevice->sequenceNumber());
        m_d->outcome->over.storeRelease(1);
    }
}

KisStrokeStrategy* KisFilterStrokeStrategy::createLodClone(int levelOfDetail)
{
    // asked for at full size alone
    if (m_d->preview && m_d->coarsestLevel == 0) return 0;
    // the source is there at full size alone
    if (m_d->source) return 0;
    if (!m_d->filter->supportsLevelOfDetail(m_d->filterConfig.data(), levelOfDetail)) return 0;
    if (!m_d->node->supportsLodPainting()) return 0;

    KisFilterStrokeStrategy *clone = new KisFilterStrokeStrategy(*this, levelOfDetail);
    // the same preview: the copy shows it, and one cancelled ends the other
    clone->m_d->preview = m_d->preview;
    clone->m_d->coarsestLevel = m_d->coarsestLevel;
    clone->m_d->displayLevel = m_d->displayLevel;
    clone->m_d->visible = m_d->visible;
    m_d->hasBeenLodCloned = true;
    return clone;
}
