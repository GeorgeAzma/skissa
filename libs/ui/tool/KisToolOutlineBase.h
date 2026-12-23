/*
 *  SPDX-FileCopyrightText: 2000 John Califf <jcaliff@compuzone.net>
 *  SPDX-FileCopyrightText: 2002 Patrick Julien <freak@codepimps.org>
 *  SPDX-FileCopyrightText: 2004 Boudewijn Rempt <boud@valdyas.org>
 *  SPDX-FileCopyrightText: 2015 Michael Abrahams <miabraha@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef KISTOOLOUTLINEBASE_H
#define KISTOOLOUTLINEBASE_H

#include <kis_tool_shape.h>
#include <kis_cursor.h>
#include <QTimer>

class KisInputActionGroupsMaskGuard;
class KisStrokeSmoother;

class KRITAUI_EXPORT KisToolOutlineBase : public KisToolShape
{
    Q_OBJECT

public:
    enum ToolType {
        PAINT,
        SELECT
    };

    KisToolOutlineBase(KoCanvasBase *canvas,
                       ToolType type,
                       const QCursor & cursor=KisCursor::load("tool_outline_selection_cursor.png", 6, 6));
    ~KisToolOutlineBase() override;

    void beginPrimaryAction(KoPointerEvent *event) override;
    void beginPrimaryDoubleClickAction(KoPointerEvent *event) override;
    void continuePrimaryAction(KoPointerEvent *event) override;
    void endPrimaryAction(KoPointerEvent *event) override;
    void paint(QPainter& gc, const KoViewConverter &converter) override;

    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void mouseMoveEvent(KoPointerEvent *event) override;
    bool eventFilter(QObject *obj, QEvent *event) override;
    KisPopupWidgetInterface* popupWidget() override;

    bool hasUserInteractionRunning() const;

public Q_SLOTS:
    void activate(const QSet<KoShape*> &shapes) override;
    void deactivate() override;
    void requestStrokeEnd() override;
    void requestStrokeCancellation() override;

    void undoLastPoint();

protected:
    /// Whether a click does all it means by itself rather than starting corners
    virtual bool clickEnds() const { return false; }
    virtual void finishOutline(const QVector<QPointF>& points) = 0;

private:
    static constexpr int FEEDBACK_LINE_WIDTH{2};

    QPainterPath m_paintPath;
    QVector<QPointF> m_points;
    bool m_continuedMode;
    /// A selection begun with a click: each click a corner, drags freehand parts, closed on its first point,
    /// a double click or Enter
    bool m_clickMode {false};
    /// The corner being dragged in click mode; a press on a line between corners adds one there
    int m_movedCorner {-1};
    QPointF m_lastCursorPos;
    /// A selection's line, held still at its end: the clean shape it roughly drew (KisSelectionGestures)
    QVector<QPointF> m_snapped;
    QPointF m_stillAt;
    /// Steadies a selection's freehand line as the brush steadies its strokes
    QScopedPointer<KisStrokeSmoother> m_smoother;
    /// The stabilizer's clock while the pen is down
    QTimer m_poll;
    /// Where the pen went, unsteadied: the line finishes along it
    QVector<QPointF> m_penTrail;
    int m_strokeStart {0};
    /// Whether the pen left the stroke's start, though a trailing line may not have yet
    bool m_strayed {false};
    QTimer m_hold;
    ToolType m_type;
    int m_numberOfContinuedModePoints;
    bool m_hasUserInteractionRunning;
    QScopedPointer<KisInputActionGroupsMaskGuard> m_blockModifyingActionsGuard;

    void paintLassoLine(QPainter &gc, const QPainterPath &outline);
    /// Adds a selection's freehand points, each moved onto an edge while Follow edges is on
    void appendLine(const QVector<QPointF> &points);
    void updateFeedback();
    void updateContinuedMode();
    void updateCanvas();
    void endStroke();
    void cancelStroke();
    QRectF dragBoundingRect();
    void installBlockActionGuard();
    void uninstallBlockActionGuard();

};

#endif
