/*
 * SPDX-FileCopyrightText: 2008 Sven Langkamp <sven.langkamp@gmail.com>
 *
 *  SPDX-License-Identifier: LGPL-2.0-or-later
 */

#ifndef _KIS_SELECTION_DECORATION_H_
#define _KIS_SELECTION_DECORATION_H_

#include <QPainterPath>
#include <QElapsedTimer>
#include <QTimer>
#include <QPolygon>
#include <QPen>

#include <kis_signal_compressor.h>
#include "canvas/kis_canvas_decoration.h"
#include "kis_selection_actions_panel.h"

class KisSelectionEdgePicture;
class KisView;
class QWindow;
class QScreen;

class KRITAUI_EXPORT KisSelectionDecoration : public KisCanvasDecoration
{
    Q_OBJECT
public:
    KisSelectionDecoration(QPointer<KisView> view);
    ~KisSelectionDecoration() override;

    enum Mode {
        Ants,
        Mask
    };

    Mode mode() const;
    void setMode(Mode mode);
    void setVisible(bool v) override;

    void notifyWindowMinimized(bool minimized) override;
    void setCanvasWidget(KisCanvasWidgetBase* canvas) override;

    void toggleSelectionVisibility();

    /// Lights the selection's edge for a moment (shown even while hidden), where a stroke did nothing outside it
    void flash();
    bool selectionVisible();

protected:
    void drawDecoration(QPainter& gc, const QRectF& updateRect, const KisCoordinatesConverter *converter,KisCanvas2* canvas) override;

private Q_SLOTS:
    void slotStartUpdateSelection();
    void slotConfigChanged();
    void slotCanvasResourcesChanged(int key, const QVariant &v);
    void initializePens();

public Q_SLOTS:
    void selectionChanged();
    void antsAttackEvent();
private:
    bool selectionIsActive();

private:

    KisSignalCompressor m_signalCompressor;
    QPainterPath m_outlinePath;
    /// The edge of an outline too detailed to stroke each frame
    KisSelectionEdgePicture *m_edgePicture;
    QImage m_thumbnailImage;
    QTransform m_thumbnailImageTransform;
    /// Where the selection is soft, under the ants
    QImage m_softBand;
    QTransform m_softBandTransform;
    QTimer* m_antsTimer;
    int m_offset;

    QPen m_antsPen;
    QPen m_outlinePen;
    Mode m_mode;

    qreal m_opacity;

    QColor m_maskColor;
    bool m_antialiasSelectionOutline;
    KisSelectionActionsPanel *m_selectionActionsPanel;

    bool m_selectionVisibility;

    QElapsedTimer m_flashing;
    QTimer m_flashFrames;
};

#endif
