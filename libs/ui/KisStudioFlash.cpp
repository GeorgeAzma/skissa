/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioFlash.h"

#include <algorithm>

#include <QApplication>
#include <QElapsedTimer>
#include <QHash>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QTabletEvent>
#include <QTimer>
#include <QVariantAnimation>
#include <QAbstractItemView>
#include <QWidget>

#include <KisModernStyle.h>
#include <brushengine/kis_paintop_preset.h>
#include <brushengine/kis_paintop_settings.h>
#include <kis_node.h>

#include "KisViewManager.h"
#include "kis_canvas2.h"
#include "kis_canvas_resource_provider.h"
#include "kis_coordinates_converter.h"

namespace
{

/// How long the light takes to fade
constexpr int fadeDuration = 700;
const char *const lightName = "studioFlashLight";

/// A light over a control, fading
class Light : public QWidget
{
public:
    explicit Light(QWidget *target, const QRect &rect)
        : QWidget(target)
    {
        setObjectName(QLatin1String(lightName));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        setGeometry(rect);
        auto *fade = new QVariantAnimation(this);
        fade->setStartValue(1.0);
        fade->setEndValue(0.0);
        fade->setDuration(fadeDuration);
        fade->setEasingCurve(KisModernStyle::motionCurve());
        connect(fade, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
            m_strength = value.toReal();
            update();
        });
        connect(fade, &QVariantAnimation::finished, this, &QObject::deleteLater);
        show();
        raise();
        fade->start();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QColor ink = palette().color(QPalette::WindowText);
        ink.setAlphaF(0.22 * m_strength);
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        painter.drawPath(KisModernStyle::squircle(QRectF(rect()), KisModernStyle::cornerRadius));
    }

private:
    qreal m_strength {1};
};

/// How long a value stays beside the pen
constexpr int valueTime = 900;

/// A value beside the brush's outline
class PenValue : public QWidget
{
public:
    explicit PenValue(QWidget *canvas)
        : QWidget(canvas)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        QFont bold = font();
        bold.setPointSizeF(bold.pointSizeF() * 1.2);
        bold.setWeight(QFont::DemiBold);
        setFont(bold);
        m_left.setSingleShot(true);
        connect(&m_left, &QTimer::timeout, this, &QWidget::hide);
        hide();
    }

    void showValue(const QString &text, qreal radius)
    {
        m_text = text;
        m_radius = radius;
        const QFontMetrics metrics(font());
        resize(metrics.horizontalAdvance(text) + 2 * halo, metrics.height() + 2 * halo);
        follow(QCursor::pos());
        show();
        raise();
        update();
        m_left.start(valueTime);
    }

protected:
    void showEvent(QShowEvent *) override { qApp->installEventFilter(this); }
    void hideEvent(QHideEvent *) override { qApp->removeEventFilter(this); }

    bool eventFilter(QObject *, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::MouseButtonPress:
        case QEvent::TabletPress:
        case QEvent::TouchBegin:
            hide();
            break;
        case QEvent::MouseMove:
            follow(static_cast<QMouseEvent *>(event)->globalPos());
            break;
        case QEvent::TabletMove:
            follow(static_cast<QTabletEvent *>(event)->globalPos());
            break;
        default:
            break;
        }
        return false;
    }

    void paintEvent(QPaintEvent *) override
    {
        // light with a dark edge, as the outline itself: read over any picture without a box over it
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath path;
        path.addText(halo, halo + QFontMetrics(font()).ascent(), font(), m_text);
        painter.strokePath(path, QPen(QColor(0, 0, 0, 150), 3, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.fillPath(path, Qt::white);
    }

private:
    /// Off the outline's edge, up and to the right of the pen, or to the side that has room
    void follow(const QPoint &global)
    {
        const QPoint pen = parentWidget()->mapFromGlobal(global);
        const QRect area = parentWidget()->rect();
        // a brush wider than the view has its edge out of sight
        const int off = qRound(qMin(m_radius, qMin(area.width(), area.height()) / 4.0) * M_SQRT1_2) + 6;
        const int right = pen.x() + off, left = pen.x() - off - width();
        const int above = pen.y() - off - height(), below = pen.y() + off;
        move(right + width() <= area.right() ? right : left, above >= area.top() ? above : below);
    }

    static constexpr int halo = 3;
    QString m_text;
    qreal m_radius {0};
    QTimer m_left;
};

} // namespace

namespace KisStudioFlash
{

QWidget *shown(QWidget *from, const char *name)
{
    if (!from) return nullptr;
    QWidget *window = from->window();
    if (!window || !window->isVisible() || window->isMinimized()) return nullptr;
    // asked at every step of a rotation and every repeat of a key: the window's widgets of that name are searched
    // again only now and then, or when one found went (the top bar is made again for each tool) or none was there
    struct Found {
        QVector<QPointer<QWidget>> widgets;
        QElapsedTimer age;
    };
    static QHash<QPair<QWidget *, QByteArray>, Found> found;
    Found &entry = found[qMakePair(window, QByteArray(name))];
    const bool gone = entry.widgets.isEmpty() || std::any_of(entry.widgets.cbegin(), entry.widgets.cend(), [](const QPointer<QWidget> &w) { return w.isNull(); });
    if (gone || !entry.age.isValid() || entry.age.elapsed() > 1000) {
        entry.widgets.clear();
        Q_FOREACH (QWidget *candidate, window->findChildren<QWidget *>(QLatin1String(name))) entry.widgets << candidate;
        entry.age.start();
    }
    for (const QPointer<QWidget> &candidate : entry.widgets) {
        if (candidate && candidate->isVisible() && !candidate->rect().isEmpty()) return candidate;
    }
    return nullptr;
}

static bool flash(QWidget *target, const QRect &rect)
{
    if (!target || !target->isVisible() || rect.isEmpty()) return false;
    // one light at a time: a key held down lights it again from full
    Q_FOREACH (QWidget *old, target->findChildren<QWidget *>(QLatin1String(lightName), Qt::FindDirectChildrenOnly)) old->deleteLater();
    new Light(target, rect);
    return true;
}

bool flash(QWidget *target)
{
    return target && flash(target, target->rect());
}

bool flash(QWidget *from, const char *name)
{
    return flash(shown(from, name));
}

bool atPen(KisCanvas2 *canvas, const QString &text, qreal size)
{
    QWidget *widget = canvas ? canvas->canvasWidget() : nullptr;
    if (!widget || !widget->isVisible() || !canvas->viewManager()) return false;
    if (!widget->rect().contains(widget->mapFromGlobal(QCursor::pos()))) return false;
    if (size <= 0) {
        const KisPaintOpPresetSP preset = canvas->viewManager()->canvasResourceProvider()->currentPreset();
        if (preset && preset->settings()) size = preset->settings()->paintOpSize();
    }
    static QPointer<PenValue> value;
    if (!value || value->parentWidget() != widget) {
        delete value;
        value = new PenValue(widget);
    }
    value->showValue(text, size * canvas->coordinatesConverter()->effectiveZoom() / 2);
    return true;
}

KisNodeSP blockedBy(KisNodeSP node)
{
    KisNodeSP blocking = node;
    // the root is no row
    for (KisNodeSP group = node ? node->parent() : nullptr; group && group->parent(); group = group->parent()) {
        if (!group->visible() || group->userLocked()) blocking = group;
    }
    return blocking;
}

void flashBlocked(QWidget *from, KisNodeSP node)
{
    auto *list = qobject_cast<QAbstractItemView *>(shown(from, "listLayers"));
    if (!list || !node) return;
    // the list's rows are nested as the layers are
    const KisNodeSP blocking = blockedBy(node);
    QModelIndex row = list->currentIndex();
    for (KisNodeSP at = node; row.isValid() && at && at != blocking; at = at->parent()) row = row.parent();
    if (!row.isValid()) return;
    list->scrollTo(row);
    const QRect place = list->visualRect(row);
    flash(list->viewport(), QRect(0, place.y(), list->viewport()->width(), place.height()));
}

} // namespace KisStudioFlash
