/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioPenPreview.h"
#include "KisSettingsRegistry.h"

#include <QElapsedTimer>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QTabletEvent>
#include <QTimer>
#include <QtMath>

#include <KisModernStyle.h>
#include <kis_cubic_curve.h>

#include <algorithm>
#include <cmath>

namespace {

const QString curveId = QStringLiteral("tabletPressureCurve");
const QString offsetId = QStringLiteral("tiltDirectionOffset");

/// The pressure curve as a table, kept current with the setting
class CurveFollower
{
public:
    explicit CurveFollower(QWidget *owner)
    {
        read();
        QObject::connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, owner, [this, owner](const QString &id) {
            if (!id.isEmpty() && id != curveId && id != offsetId) return;
            read();
            owner->update();
        });
    }

    qreal pressure(qreal p) const
    {
        if (m_table.isEmpty()) return p;
        const qreal at = qBound(0.0, p, 1.0) * (m_table.size() - 1);
        const int i = qMin(int(at), m_table.size() - 2);
        return m_table[i] + (m_table[i + 1] - m_table[i]) * (at - i);
    }

    qreal offset() const { return m_offset; }

private:
    void read()
    {
        const QString text = KisSettingsRegistry::instance()->value(curveId).toString();
        m_table = text.isEmpty() ? QVector<qreal>() : KisCubicCurve(text).floatTransfer(257);
        m_offset = KisSettingsRegistry::instance()->value(offsetId).toDouble();
    }

    QVector<qreal> m_table;
    qreal m_offset {0};
};

void paintGround(QPainter &painter, const QWidget *widget)
{
    QColor ground = widget->palette().color(QPalette::WindowText);
    ground.setAlphaF(0.05);
    const QRectF box = QRectF(widget->rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    painter.fillPath(KisModernStyle::squircle(box, KisModernStyle::tileRadius), ground);
}

class Pad : public QWidget
{
public:
    explicit Pad(QWidget *parent)
        : QWidget(parent)
        , m_curve(this)
    {
        setFixedHeight(120);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMouseTracking(true);
        setAttribute(Qt::WA_TabletTracking, true);
        setCursor(Qt::CrossCursor);
        m_clock.start();
        m_fade.setInterval(30);
        QObject::connect(&m_fade, &QTimer::timeout, this, [this]() {
            const qint64 now = m_clock.elapsed();
            m_strokes.erase(std::remove_if(m_strokes.begin(), m_strokes.end(),
                                           [now](const Stroke &s) { return s.lifted >= 0 && now - s.lifted > holdMs + fadeMs; }),
                            m_strokes.end());
            if (m_strokes.isEmpty() && !m_down) m_fade.stop();
            update();
        });
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        paintGround(painter, this);
        painter.setClipPath(KisModernStyle::squircle(QRectF(rect()), KisModernStyle::tileRadius));
        const QColor ink = palette().color(QPalette::WindowText);
        const qint64 now = m_clock.elapsed();

        painter.setPen(Qt::NoPen);
        Q_FOREACH (const Stroke &stroke, m_strokes) {
            QColor color = ink;
            if (stroke.lifted >= 0) color.setAlphaF(1.0 - qBound(0.0, qreal(now - stroke.lifted - holdMs) / fadeMs, 1.0));
            painter.setBrush(color);
            QVector<qreal> widths;
            Q_FOREACH (qreal p, stroke.pressures) widths << 0.8 + 11.0 * m_curve.pressure(p);
            if (stroke.points.size() == 1) {
                painter.drawEllipse(stroke.points.first(), widths.first() / 2, widths.first() / 2);
            } else {
                painter.drawPath(KisStudioPenPreview::ribbon(stroke.points, widths));
            }
        }

        if (!m_inside) return;
        const QColor quiet = KisModernStyle::secondaryInk(ink);
        const qreal leanDegrees = std::hypot(m_tilt.x(), m_tilt.y());
        if (m_tilted && leanDegrees > 1) {
            // which way the pen leans, as brushes read it with the offset
            const qreal direction = std::atan2(-m_tilt.x(), m_tilt.y()) + qDegreesToRadians(m_curve.offset());
            const qreal lean = qMin(1.0, leanDegrees / 60.0);
            const QPointF way(-std::sin(direction), std::cos(direction));
            painter.setPen(QPen(quiet, 2, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(m_at, m_at + way * (8 + 32 * lean));
        }
        QString values = QStringLiteral("%1%").arg(qRound(100 * m_curve.pressure(m_pressure)));
        if (m_tilted) values += QStringLiteral("  %1°").arg(qRound(qMin(90.0, leanDegrees)));
        painter.setPen(quiet);
        painter.drawText(rect().adjusted(KisModernStyle::space2, KisModernStyle::space1, -KisModernStyle::space2, -KisModernStyle::space1),
                         Qt::AlignRight | Qt::AlignBottom, values);
    }

    void tabletEvent(QTabletEvent *event) override
    {
        event->accept();
        m_tilted = true;
        m_tilt = QPointF(event->xTilt(), event->yTilt());
        switch (event->type()) {
        case QEvent::TabletPress:
            if (event->button() == Qt::RightButton) clear();
            else press(event->posF(), event->pressure());
            break;
        case QEvent::TabletMove:
            move(event->posF(), event->pressure());
            break;
        case QEvent::TabletRelease:
            lift();
            break;
        default:
            break;
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::RightButton) clear();
        else if (event->button() == Qt::LeftButton) press(event->localPos(), 1.0);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (event->source() == Qt::MouseEventNotSynthesized) m_tilted = false;
        move(event->localPos(), m_down ? 1.0 : 0.0);
    }

    void mouseReleaseEvent(QMouseEvent *) override { lift(); }

    void leaveEvent(QEvent *) override
    {
        m_inside = false;
        update();
    }

private:
    struct Stroke {
        QVector<QPointF> points;
        QVector<qreal> pressures;
        qint64 lifted {-1};
    };
    static constexpr qint64 holdMs = 1600;
    static constexpr qint64 fadeMs = 700;

    void press(const QPointF &at, qreal pressure)
    {
        m_down = true;
        m_strokes << Stroke();
        m_strokes.last().points << at;
        m_strokes.last().pressures << pressure;
        m_fade.start();
        track(at, pressure);
    }

    void move(const QPointF &at, qreal pressure)
    {
        if (m_down && !m_strokes.isEmpty()) {
            Stroke &stroke = m_strokes.last();
            if (QLineF(stroke.points.last(), at).length() >= 0.5) {
                stroke.points << at;
                stroke.pressures << pressure;
            }
        }
        track(at, pressure);
    }

    void lift()
    {
        if (m_down && !m_strokes.isEmpty()) m_strokes.last().lifted = m_clock.elapsed();
        m_down = false;
        m_pressure = 0;
        update();
    }

    void clear()
    {
        m_strokes.clear();
        m_down = false;
        update();
    }

    void track(const QPointF &at, qreal pressure)
    {
        m_at = at;
        m_pressure = pressure;
        m_inside = true;
        update();
    }

    CurveFollower m_curve;
    QVector<Stroke> m_strokes;
    QElapsedTimer m_clock;
    QTimer m_fade;
    QPointF m_at;
    QPointF m_tilt;
    qreal m_pressure {0};
    bool m_down {false};
    bool m_inside {false};
    bool m_tilted {false};
};

class PressureStroke : public QWidget
{
public:
    explicit PressureStroke(QWidget *parent)
        : QWidget(parent)
        , m_curve(this)
    {
        setFixedHeight(34);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        paintGround(painter, this);
        const qreal most = height() - 2 * KisModernStyle::space1 - 2;
        const qreal left = KisModernStyle::space2 + most / 2;
        const qreal right = width() - KisModernStyle::space2 - most / 2;
        if (right <= left) return;
        QVector<QPointF> points;
        QVector<qreal> widths;
        const int steps = 64;
        for (int i = 0; i <= steps; i++) {
            const qreal p = qreal(i) / steps;
            points << QPointF(left + (right - left) * p, height() / 2.0);
            widths << qMax(0.6, most * m_curve.pressure(p));
        }
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().color(QPalette::WindowText));
        painter.drawPath(KisStudioPenPreview::ribbon(points, widths));
    }

private:
    CurveFollower m_curve;
};

qreal signedArea(const QPolygonF &polygon)
{
    qreal area = 0;
    for (int i = 0; i < polygon.size(); i++) {
        const QPointF &a = polygon[i];
        const QPointF &b = polygon[(i + 1) % polygon.size()];
        area += a.x() * b.y() - b.x() * a.y();
    }
    return area / 2;
}

} // namespace

QPainterPath KisStudioPenPreview::ribbon(const QVector<QPointF> &points, const QVector<qreal> &widths)
{
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    if (points.size() < 2) return path;
    QVector<QPointF> left;
    QVector<QPointF> right;
    QPointF normal(0, -1);
    for (int i = 0; i < points.size(); i++) {
        const QPointF along = points[qMin(i + 1, points.size() - 1)] - points[qMax(i - 1, 0)];
        const qreal length = std::hypot(along.x(), along.y());
        if (length > 1e-6) normal = QPointF(-along.y(), along.x()) / length;
        left << points[i] + normal * widths[i] / 2;
        right << points[i] - normal * widths[i] / 2;
    }
    QPolygonF outline = left;
    for (int i = right.size() - 1; i >= 0; i--) outline << right[i];
    // turning the way the round ends turn, or their overlap would cancel into a hole
    static const qreal capTurn = []() {
        QPainterPath cap;
        cap.addEllipse(QPointF(), 1, 1);
        return signedArea(cap.toFillPolygon());
    }();
    if ((signedArea(outline) > 0) != (capTurn > 0)) std::reverse(outline.begin(), outline.end());
    path.addPolygon(outline);
    path.closeSubpath();
    path.addEllipse(points.first(), widths.first() / 2, widths.first() / 2);
    path.addEllipse(points.last(), widths.last() / 2, widths.last() / 2);
    return path;
}

QWidget *KisStudioPenPreview::pad(QWidget *parent)
{
    return new Pad(parent);
}

QWidget *KisStudioPenPreview::pressureStroke(QWidget *parent)
{
    return new PressureStroke(parent);
}
