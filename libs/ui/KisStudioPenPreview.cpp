/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioPenPreview.h"
#include "KisSettingsRegistry.h"

#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QTabletEvent>
#include <QTimer>
#include <QToolTip>
#include <QtMath>

#include <KConfigGroup>
#include <KSharedConfig>
#include <KisModernStyle.h>
#include <kis_cubic_curve.h>
#include <klocalizedstring.h>

#include <algorithm>
#include <cmath>

#include <KisFrameRate.h>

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
        m_fade.setInterval(KisFrameRate::frameMs());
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
        if (m_strokes.isEmpty() && !m_inside) {
            // a stroke barely there: a place to draw
            QVector<QPointF> points;
            QVector<qreal> widths;
            for (int i = 0; i <= 48; i++) {
                const qreal t = i / 48.0;
                points << QPointF(width() * (0.3 + 0.4 * t), height() / 2.0 - std::sin(t * M_PI * 2) * height() * 0.16);
                widths << 1 + 9 * std::sin(t * M_PI);
            }
            QColor faint = ink;
            faint.setAlphaF(0.12);
            painter.setBrush(faint);
            painter.drawPath(KisStudioPenPreview::ribbon(points, widths));
        }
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

/// Saved pressure curves: a click uses one, + keeps the current curve, × on hover forgets one
class PressurePresets : public QWidget
{
public:
    explicit PressurePresets(QWidget *parent)
        : QWidget(parent)
        , m_curve(this)
    {
        setFixedHeight(tileHeight);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMouseTracking(true);
        const KConfigGroup group = KSharedConfig::openConfig()->group(QStringLiteral("StudioPressureCurves"));
        QStringList start;
        for (const Named &curve : shipped()) start << curve.curve;
        m_curves = group.readEntry("curves", start);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QString current = currentCurve();
        const QColor ink = palette().color(QPalette::WindowText);
        for (int i = 0; i <= m_curves.size(); i++) {
            const QRectF box = rectOf(i);
            // + only while the curve in use isn't kept
            if (i == m_curves.size() && savedIndex(current) >= 0) break;
            const bool chosen = i < m_curves.size() && same(m_curves[i], current);
            const bool hovered = i == m_hover;
            QColor ground = ink;
            ground.setAlphaF(hovered ? 0.10 : 0.05);
            const QPainterPath shape = KisModernStyle::squircle(box.adjusted(0.5, 0.5, -0.5, -0.5), KisModernStyle::tileRadius);
            painter.fillPath(shape, ground);
            if (chosen) {
                // the ring every picked picture in Settings has
                painter.setBrush(Qt::NoBrush);
                painter.setPen(QPen(palette().color(QPalette::Link), 2));
                painter.drawPath(KisModernStyle::squircle(box.adjusted(1, 1, -1, -1), KisModernStyle::tileRadius));
            }
            const QColor mark = ink;
            if (i == m_curves.size()) {
                QPen pen(mark, 1.5, Qt::SolidLine, Qt::RoundCap);
                painter.setPen(pen);
                const QPointF c = box.center();
                painter.drawLine(c + QPointF(-5, 0), c + QPointF(5, 0));
                painter.drawLine(c + QPointF(0, -5), c + QPointF(0, 5));
                continue;
            }
            const QVector<qreal> table = KisCubicCurve(m_curves[i]).floatTransfer(33);
            const QRectF graph = box.adjusted(KisModernStyle::space2, KisModernStyle::space2, -KisModernStyle::space2, -KisModernStyle::space2);
            QPainterPath line;
            for (int k = 0; k < table.size(); k++) {
                const QPointF at(graph.left() + graph.width() * k / (table.size() - 1), graph.bottom() - graph.height() * qBound(0.0, table[k], 1.0));
                if (k) line.lineTo(at);
                else line.moveTo(at);
            }
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(mark, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(line);
            if (hovered) {
                const QRectF x = closeOf(i);
                QColor disc = palette().color(QPalette::Window);
                painter.setPen(Qt::NoPen);
                painter.setBrush(disc);
                painter.drawEllipse(x);
                painter.setPen(QPen(m_onClose ? ink : KisModernStyle::secondaryInk(ink), 1.2, Qt::SolidLine, Qt::RoundCap));
                const QRectF in = x.adjusted(3.5, 3.5, -3.5, -3.5);
                painter.drawLine(in.topLeft(), in.bottomRight());
                painter.drawLine(in.topRight(), in.bottomLeft());
            }
        }
    }

    bool event(QEvent *event) override
    {
        if (event->type() != QEvent::ToolTip) return QWidget::event(event);
        auto *help = static_cast<QHelpEvent *>(event);
        const int at = indexAt(help->pos());
        QString name;
        if (at == m_curves.size()) name = i18nc("@info:tooltip a pressure curve", "Keep this curve");
        for (const Named &curve : shipped()) {
            if (at >= 0 && at < m_curves.size() && same(m_curves[at], curve.curve)) name = curve.name;
        }
        if (name.isEmpty()) QToolTip::hideText();
        else QToolTip::showText(help->globalPos(), name, this, rectOf(at).toRect());
        return true;
    }

    void contextMenuEvent(QContextMenuEvent *) override
    {
        for (const Named &curve : shipped()) {
            if (savedIndex(curve.curve) < 0) m_curves << curve.curve;
        }
        keep();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int at = indexAt(event->pos());
        const bool onClose = at >= 0 && at < m_curves.size() && closeOf(at).adjusted(-2, -2, 2, 2).contains(event->pos());
        if (at == m_hover && onClose == m_onClose) return;
        m_hover = at;
        m_onClose = onClose;
        update();
    }

    void leaveEvent(QEvent *) override
    {
        m_hover = -1;
        m_onClose = false;
        update();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        const int at = indexAt(event->pos());
        if (at < 0) return;
        const QString current = currentCurve();
        if (at == m_curves.size()) {
            if (savedIndex(current) >= 0 || current.isEmpty()) return;
            m_curves << current;
        } else if (m_onClose) {
            m_curves.removeAt(at);
            m_hover = -1;
            m_onClose = false;
        } else {
            KisSettingsRegistry::instance()->setValue(curveId, m_curves[at]);
            update();
            return;
        }
        keep();
    }

private:
    void keep()
    {
        KConfigGroup group = KSharedConfig::openConfig()->group(QStringLiteral("StudioPressureCurves"));
        group.writeEntry("curves", m_curves);
        update();
    }

    static constexpr int tileHeight = 44;

    struct Named {
        QString curve;
        QString name;
    };

    /// What there is to start from, and what a right click brings back
    static QVector<Named> shipped()
    {
        return {{QStringLiteral("0,0;1,1;"), i18nc("a pressure curve's shape", "Linear")},
                {QStringLiteral("0,0;0.3,0.15;0.7,0.85;1,1;"), i18nc("a pressure curve's shape", "S shaped")},
                {QStringLiteral("0,0;0.35,0.65;1,1;"), i18nc("a pressure curve's shape", "Curved up")},
                {QStringLiteral("0,0;0.65,0.35;1,1;"), i18nc("a pressure curve's shape", "Curved down")}};
    }

    /// The curves share the row's width, however few there are; + is a narrow one after them
    QRectF rectOf(int i) const
    {
        const qreal gap = KisModernStyle::space2, plus = 28;
        const bool adds = savedIndex(currentCurve()) < 0;
        const int count = qMax(1, m_curves.size());
        const qreal room = width() - (adds ? plus + gap : 0);
        const qreal each = (room - gap * (count - 1)) / count;
        if (i == m_curves.size()) return adds ? QRectF(width() - plus, 0, plus, tileHeight) : QRectF();
        return QRectF(i * (each + gap), 0, each, tileHeight);
    }

    QRectF closeOf(int i) const
    {
        const QRectF box = rectOf(i);
        return QRectF(box.right() - 13, box.top() + 1, 12, 12);
    }

    int indexAt(const QPoint &pos) const
    {
        for (int i = 0; i <= m_curves.size(); i++) {
            if (rectOf(i).contains(pos)) return i;
        }
        return -1;
    }

    static QString currentCurve()
    {
        return KisSettingsRegistry::instance()->value(curveId).toString();
    }

    /// Two curves alike once read: their points, not how they were written
    static bool same(const QString &a, const QString &b)
    {
        if (a == b) return true;
        if (a.isEmpty() || b.isEmpty()) return false;
        return KisCubicCurve(a) == KisCubicCurve(b);
    }

    int savedIndex(const QString &curve) const
    {
        for (int i = 0; i < m_curves.size(); i++) {
            if (same(m_curves[i], curve)) return i;
        }
        return -1;
    }

    CurveFollower m_curve; ///< repaints when the curve changes
    QStringList m_curves;
    int m_hover {-1};
    bool m_onClose {false};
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

QWidget *KisStudioPenPreview::pressurePresets(QWidget *parent)
{
    return new PressurePresets(parent);
}
