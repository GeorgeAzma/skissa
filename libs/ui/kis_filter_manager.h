/*
 *  SPDX-FileCopyrightText: 2005 Boudewijn Rempt <boud@valdyas.org>
 *  SPDX-FileCopyrightText: 2007 Cyrille Berger <cberger@cberger.net>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef _KIS_FILTER_MANAGER_
#define _KIS_FILTER_MANAGER_

#include <QObject>

#include <functional>

#include <kritaui_export.h>
#include <kis_types.h>

#include "tool/strokes/kis_filter_stroke_strategy.h"

class KisViewManager;
class KisKActionCollection;
class KisActionManager;
class KisView;

/**
 * Create all the filter actions for the specified view and implement re-apply filter
 */
class KRITAUI_EXPORT KisFilterManager : public QObject
{

    Q_OBJECT

public:
    /**
     * The settings \p filter was last applied with (Krita's "Last Used"), or its defaults.
     * Settings made per channel (levels, curves) only for \p device of the color model they were made on.
     */
    static KisFilterConfigurationSP lastUsedConfiguration(KisFilterSP filter, KisPaintDeviceSP device);
    /// Keeps \p config as its filter's last used settings, applied to \p device
    static void rememberLastUsed(KisFilterConfigurationSP config, KisPaintDeviceSP device);
    /// Takes out of \p config what an effect's panel found in the layer it was made on (its colors, its brightest
    /// parts), which another layer's would get wrong
    static void forgetLayerSettings(KisFilterConfigurationSP config);

    KisFilterManager(KisViewManager * parent);
    ~KisFilterManager() override;
    void setView(QPointer<KisView>imageView);

    void setup(KisKActionCollection * ac, KisActionManager *actionManager);
    void updateGUI();

    /**
     * Something other than the filter dialog that edits a filter's settings,
     * with apply() for the preview, finish() and cancelRunningStroke().
     * open() returns false to fall back to the dialog.
     */
    struct InlineEditor {
        std::function<bool(KisFilterSP filter, KisFilterConfigurationSP overrideDefaultConfig)> open;
        std::function<void()> accept;
        std::function<void()> reject;
        /// Edits a filter mask's or filter layer's own settings in place
        std::function<bool(KisNodeSP node)> edit;
    };
    void setInlineEditor(const InlineEditor &editor);
    /// Returns false when there is no inline editor or it can't edit \p node
    bool editInline(KisNodeSP node);

    void apply(KisFilterConfigurationSP filterConfig);
    /// What apply() filters in place of the layer's own pixels (KisFilterStrokeStrategy::setSource); null: those
    void setSource(KisPaintDeviceSP source);
    /// How the last stroke started left its layer
    KisFilterStrokeStrategy::OutcomeSP outcome() const;
    void finish();
    //! Cancel current running stroke
    void cancelRunningStroke();
    //! Call `cancelRunningStroke()` and then delete dialog `d`
    void cancelDialog();
    bool isStrokeRunning() const;
    /// The running preview is made at the canvas's level of detail: the image itself has no effect yet
    bool previewsSmaller() const;

    bool isIdle() const;

    void setFilterAllSelectedFrames(bool filterAllSelectedFrames);
    bool filterAllSelectedFrames();

private Q_SLOTS:

    void insertFilter(const QString &name);
    void showFilterDialog(const QString &filterId, KisFilterConfigurationSP overrideDefaultConfig = nullptr);
    void reapplyLastFilter();
    void reapplyLastFilterReprompt();

    void slotStrokeEndRequested();
    void slotStrokeCancelRequested();

    //! Clean up after filter dialog has been accepted / rejected / closed
    void filterDialogHasFinished(int);

private:
    /// apply(), \p whole at once at full size rather than what the canvas shows first
    void start(KisFilterConfigurationSP filterConfig, bool whole);
    struct Private;
    QScopedPointer<Private> d;
};

#endif
