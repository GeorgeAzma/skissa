/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOVALUEROW_H
#define KISSTUDIOVALUEROW_H

#include <QVariantAnimation>
#include <QWidget>
#include <functional>
#include <QtNumeric>

#include "kritaui_export.h"


/**
 * A setting as one row: its name, its value as a bar and a number. Dragging the row or turning the wheel
 * over it changes it (Shift: finer), a double click types it, a right click resets it, a click without a drag says so.
 * A small curve after the value shows that the pen drives it.
 */
class KRITAUI_EXPORT KisStudioValueRow : public QWidget
{
    Q_OBJECT
public:
    struct Range {
        qreal minimum {0.0};
        qreal maximum {1.0};
        int decimals {0};
        QString suffix;
        /// Dragged and drawn by ratios, as sizes are; a range starting at 0 (off) by ratios from the least step
        bool size {false};
        /// Degrees, shown as a dial that is also turned by dragging around it; the dial points this many degrees
        /// further than the value (for a value that names what lies across the direction it is about)
        bool angle {false};
        qreal dialTurn {0};
        /// The nearest value it may take, where only some are worth telling apart (instead of every step of decimals)
        std::function<qreal(qreal)> snapped;
    };

    explicit KisStudioValueRow(const QString &name, QWidget *parent = nullptr);

    QString name() const { return m_name; }
    void setName(const QString &name);
    void setRange(const Range &range);
    Range range() const { return m_range; }
    /// Shows \p value without emitting valueChanged()
    void setValue(qreal value);
    qreal value() const { return m_value; }
    /// Text shown instead of the number (e.g. "Auto"); empty: the number
    void setValueText(const QString &text);
    /// Restored by a right click; NaN: no reset
    void setDefaultValue(qreal value) { m_default = value; }
    /// The curve the pen drives the value through, as a KisCubicCurve string; empty: no pen
    void setPenCurve(const QString &curve);
    /// Marked as the one being edited elsewhere (its curve open)
    void setSelected(bool selected);
    /// Shorter, for dense sheets
    void setCompact(bool compact);
    /// A square for a standing strip: the name over the value, filled from below and dragged up or down
    void setUpright(bool upright);
    /// Quiet: a setting that is off (dragging it still changes it)
    void setInactive(bool inactive);
    /// Without a value bar: a row that is clicked, not dragged
    void setDraggable(bool draggable);
    /// A click on the bar puts the value where it is pressed, as on a slider (not on the number, which is typed)
    void setClickSetsValue(bool on) { m_clickSets = on; }
    /// Shows a pin under the pointer (filled while \p pinned), and lets the row be pulled out upwards or downwards
    void setPinnable(bool pinnable, bool pinned);
    /// A cross under the pointer that takes the row away (removeClicked())
    void setRemovable(bool removable);
    /// An Auto switch before the value (Spacing: chosen from the brush size), lit while \p on (automaticToggled())
    void setAutomatic(bool shown, bool on);
    /// The pin only under the pointer, even when pinned (where being pinned is plain, as on the bar)
    void setPinOnHoverOnly(bool onHoverOnly) { m_pinOnHoverOnly = onHoverOnly; }

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

Q_SIGNALS:
    /// While dragging, after typing and on a reset
    void valueChanged(qreal value);
    /// Pressed and released without dragging
    void clicked();
    void pinClicked();
    void removeClicked();
    /// Its Auto switch clicked: \p on is what it is now
    void automaticToggled(bool on);
    /// Its value is about to be typed (a double click): what its first click opened can go
    void typingStarted();
    /// Pulled up or down out of its place, to be dropped elsewhere (the top bar)
    void pulledOut();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    bool event(QEvent *event) override;

private:
    qreal fraction() const;
    qreal fractionOf(qreal value) const;
    /// Whether its default has a place on the bar to show and to rest at
    bool hasDefaultMark() const;
    /// Where \p value lies along the bar (0 to 1 within the range, beyond it outside), and the value at a place
    qreal placeOf(qreal value) const;
    qreal valueOfPlace(qreal place) const;
    /// The smallest change the number shows
    qreal leastStep() const;
    /// A size whose 0 is off: by ratios from the least step, with 0 at the bar's left end
    bool offAtZero() const;
    /// The decimals \p value is shown and kept with
    int decimalsOf(qreal value) const;
    /// The value at \p x across the row, as the bar shows it
    qreal valueAt(qreal x) const;
    QString text() const;
    /// The value written out, without its unit
    QString numberText() const;
    void change(qreal value);

    QString m_name;
    Range m_range;
    qreal m_value {0.0};
    qreal m_default {qQNaN()};
    /// How far its fill still is from the value, after a reset
    QVariantAnimation m_return;
    QString m_valueText;
    QString m_penCurve;
    bool m_selected {false};
    bool m_compact {false};
    bool m_upright {false};
    bool m_inactive {false};
    bool m_draggable {true};
    bool m_clickSets {false};
    bool m_pinnable {false};
    bool m_pinned {false};
    bool m_pinOnHoverOnly {false};

    QRectF pinRect() const;
    QRectF removeRect() const;
    QRectF automaticRect() const;
    /// The angle's dial, before the number
    QRectF dialRect() const;
    /// The angle the pointer at \p pos points to around the dial, as a value within the range
    qreal angleAt(const QPointF &pos) const;
    bool m_dialing {false};
    /// What shows only under the pointer is shown: hovered, or always in touch mode
    bool revealed() const;
    bool showsPin() const;
    /// Where the name and the value are written, between the row's edges and what is drawn at its end
    QRectF textArea() const;
    bool m_removable {false};
    bool m_automatic {false};
    bool m_automaticOn {false};
    bool m_editing {false};

    bool m_pressed {false};
    /// The current press became a drag (a long press then isn't a reset)
    bool m_draggedThisPress {false};
    bool m_dragging {false};
    bool m_fine {false};
    int m_pressX {0};
    int m_pressY {0};
    void paintUpright(QPainter &painter, const QPainterPath &shape, const QColor &ink);
    /// Where the value is written on a square
    QRectF uprightValueArea() const;
    qreal m_pressValue {0.0};
    /// While dragged, the value the pointer is at before rounding: the bar follows it, not the value's steps
    qreal m_dragged {qQNaN()};
};

#endif // KISSTUDIOVALUEROW_H
