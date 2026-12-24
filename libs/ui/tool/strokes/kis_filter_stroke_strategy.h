/*
 *  SPDX-FileCopyrightText: 2013 Dmitry Kazakov <dimula73@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef __KIS_FILTER_STROKE_STRATEGY_H
#define __KIS_FILTER_STROKE_STRATEGY_H

#include "kis_stroke_strategy_undo_command_based.h"
#include "kis_types.h"
#include "kis_lod_transform.h"
#include "kis_resources_snapshot.h"

#include <atomic>

#include <QAtomicInt>
#include <QMutex>
#include <QWaitCondition>

class KRITAUI_EXPORT KisFilterStrokeStrategy : public KisStrokeStrategyUndoCommandBased
{
public:
    class FilterJobData : public KisStrokeJobData {
    public:
        FilterJobData(int frameTime = -1)
            : KisStrokeJobData(CONCURRENT),
              frameTime(frameTime)
        {}

        KisStrokeJobData* createLodClone(int levelOfDetail) override {
            return new FilterJobData(*this, levelOfDetail);
        }

        int frameTime;

    private:
        FilterJobData(const FilterJobData &rhs, int levelOfDetail)
            : KisStrokeJobData(rhs)
            , frameTime(rhs.frameTime)
         {
             KisLodTransform t(levelOfDetail);
         }
    };

    class IdleBarrierData : public KisStrokeJobData {
    public:
        IdleBarrierData()
            : KisStrokeJobData(SEQUENTIAL),
              m_idleBarrierCookie(new std::tuple<>())
        {
        }

        KisStrokeJobData* createLodClone(int levelOfDetail) override {
            return new IdleBarrierData(*this, levelOfDetail);
        }

        using IdleBarrierCookie = QWeakPointer<std::tuple<>>;

        IdleBarrierCookie idleBarrierCookie() const {
            return m_idleBarrierCookie;
        }


    private:
        IdleBarrierData(IdleBarrierData &rhs, int /*levelOfDetail*/)
            : KisStrokeJobData(rhs)
         {
            // the cookie is used for preview only, therefore in
            // instant preview mode we pass it to the lodn stroke
            rhs.m_idleBarrierCookie.swap(m_idleBarrierCookie);
         }

        QSharedPointer<std::tuple<>> m_idleBarrierCookie;
    };

    struct ExternalCancelUpdatesStorage {
        QRect updateRect;
        QRect cancelledLod0UpdateRect;
        QAtomicInt shouldIssueCancellationUpdates;
    };

    using ExternalCancelUpdatesStorageSP = QSharedPointer<ExternalCancelUpdatesStorage>;

    /// A progressive preview's state, shared with whoever shows it
    struct PreviewHandle {
        /// set once the coarse pass is shown: the next settings can be sent then
        QAtomicInt coarseShown;

        /// starts the full pass now instead of waiting for the settings to settle
        void release()
        {
            QMutexLocker l(&mutex);
            released = true;
            wake.wakeAll();
        }

        /// how long the full pass will take, as the passes before it suggest (ms)
        QAtomicInt fullEstimate;

        /// set with cancelled, read by the effect as it runs (KisFilterStop)
        std::atomic<bool> stop {false};

        QMutex mutex;
        QWaitCondition wake;
        bool released = false;
        bool cancelled = false;
    };
    using PreviewHandleSP = QSharedPointer<PreviewHandle>;

    /// How the stroke left the layer, once it is over, applied or cancelled
    struct Outcome {
        QAtomicInt over;
        /// The layer's KisPaintDevice::sequenceNumber()
        QAtomicInt sequence;
    };
    using OutcomeSP = QSharedPointer<Outcome>;
    OutcomeSP outcome() const;
    /// Filters \p source, put in the layer's place first, both one step to undo: an effect applied before, made anew
    void setSource(KisPaintDeviceSP source);

public:
    /**
     * For large regions and filters that read neighbouring pixels: a coarse pass (the filter on a
     * downscaled copy) shown at once, replaced by the full pass once the settings settle.
     * \p coarsestLevel limits how coarse it may be, so it isn't much softer than the canvas shows the image;
     * a coarser one is followed by a pass at \p displayLevel, the resolution the canvas shows, before the full one.
     * The passes before the full one make only what lies in \p visible (image pixels; empty: everything).
     */
    PreviewHandleSP setProgressivePreview(bool progressive, int coarsestLevel = 6, int displayLevel = 0, const QRect &visible = QRect());

    KisFilterStrokeStrategy(KisFilterSP filter,
                            KisFilterConfigurationSP filterConfig,
                            KisResourcesSnapshotSP resources);

    KisFilterStrokeStrategy(KisFilterSP filter,
                            KisFilterConfigurationSP filterConfig,
                            KisResourcesSnapshotSP resources,
                            ExternalCancelUpdatesStorageSP externalCancelUpdatesStorage);
    KisFilterStrokeStrategy(const KisFilterStrokeStrategy &rhs, int levelOfDetail);

    ~KisFilterStrokeStrategy() override;


    void initStrokeCallback() override;
    void doStrokeCallback(KisStrokeJobData *data) override;
    void cancelStrokeCallback() override;
    void finishStrokeCallback() override;
    void tryCancelCurrentStrokeJobAsync() override;

    KisStrokeStrategy* createLodClone(int levelOfDetail) override;

private:
    struct Private;
    Private* const m_d;
};

#endif /* __KIS_FILTER_STROKE_STRATEGY_H */
