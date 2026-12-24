/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOEFFECTOVERLAY_H
#define KISSTUDIOEFFECTOVERLAY_H

#include <QWidget>

#include <memory>

#include <kis_types.h>

class KisMainWindow;

/**
 * Adjusts an effect on the canvas instead of in a dialog: a small panel floats over the canvas,
 * the effect is previewed on the whole layer, and dragging on the canvas sets its first two numbers.
 */
class KisStudioEffectOverlay : public QWidget
{
    Q_OBJECT
public:
    explicit KisStudioEffectOverlay(KisMainWindow *mainWindow);
    ~KisStudioEffectOverlay() override;

    /// Starts editing \p filter; returns false if that isn't possible, so that the dialog can be used instead.
    bool open(KisFilterSP filter, KisFilterConfigurationSP overrideDefaultConfig);
    /// Edits a filter mask's or filter layer's settings, previewed by the node itself
    bool edit(KisNodeSP node);
    /// Opens the effect last applied to \p node again, from the pixels it was applied to (KisStudioReopen)
    bool reopen(KisNodeSP node);
    void accept();
    void reject();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    /// The panel is moved by dragging its title bar
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    /// Autosave waits while the panel is open: the preview on the canvas can't be saved
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    /// Opens the panel for \p node, whose pixels the settings' pictures read from \p source
    bool begin(KisFilterSP filter, KisFilterConfigurationSP config, KisNodeSP node, KisPaintDeviceSP source, bool editing);
    void startApplying();
    /// The reset to defaults shows while the settings differ from them
    void showReset();
    /// The effect painted where it shows (KisStudioEffectBrush)
    void paintIn();
    void createMask(KisFilterConfigurationSP config);
    void finishEditing();
    /// A change of the settings, made a step back once the gesture making it is over (commitStep)
    void noteChange();
    void commitStep();
    /// Shows the settings \p by steps back (-1) or forward (1); back past the first, the effect goes
    void stepBy(int by);
    /// The effect kept, and in the image's history, before its image or window closes
    void keepBeforeClosing();
    void reposition();
    /// How tall the settings may grow before they scroll: the panel takes at most part of the canvas's height
    int settingsRoom() const;
    /// Returns true if a press, move or release on the canvas was consumed as a drag
    bool handleCanvasDrag(QEvent *event);
    /// The canvas event for an effect whose settings are edited on the image (KisEffectCanvasEditor)
    bool handleEditorEvent(QEvent *event, const QPointF &pos, Qt::MouseButton button);

    struct Private;
    const std::unique_ptr<Private> d;
};

#endif // KISSTUDIOEFFECTOVERLAY_H
