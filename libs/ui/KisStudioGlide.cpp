/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioGlide.h"

#include <QEvent>
#include <QRect>
#include <QWidget>

#include <KisModernStyle.h>

KisStudioGlide::KisStudioGlide(QWidget *widget)
    : QObject(widget)
    , m_widget(widget)
{
    setObjectName(QStringLiteral("studioGlide"));
    m_glide.setStartValue(1.0);
    m_glide.setEndValue(0.0);
    m_glide.setDuration(KisModernStyle::changeDuration);
    m_glide.setEasingCurve(KisModernStyle::motionCurve());
    connect(&m_glide, &QVariantAnimation::valueChanged, this, [this]() { if (isRunning()) place(); });
    connect(&m_glide, &QVariantAnimation::finished, this, [this]() { place(); });
    widget->installEventFilter(this);
}

KisStudioGlide *KisStudioGlide::find(const QWidget *widget)
{
    // no meta object of its own
    return widget ? static_cast<KisStudioGlide *>(widget->findChild<QObject *>(QStringLiteral("studioGlide"), Qt::FindDirectChildrenOnly)) : nullptr;
}

KisStudioGlide *KisStudioGlide::of(QWidget *widget)
{
    KisStudioGlide *glide = find(widget);
    return glide || !widget ? glide : new KisStudioGlide(widget);
}

KisStudioGlide::Away KisStudioGlide::awayNow() const
{
    if (!isRunning()) return Away();
    const qreal left = m_glide.currentValue().toReal();
    return {QPoint(qRound(m_from.at.x() * left), qRound(m_from.at.y() * left)),
            QSize(qRound(m_from.size.width() * left), qRound(m_from.size.height() * left))};
}

QRect KisStudioGlide::targetRect() const
{
    if (!m_placed) return m_widget->geometry();
    return m_sizes ? m_target : QRect(m_target.topLeft(), m_widget->size());
}

void KisStudioGlide::markTarget()
{
    if (m_overlay) m_widget->setProperty("studioTarget", targetRect());
}

void KisStudioGlide::place()
{
    const Away away = awayNow();
    const QRect at(m_target.topLeft() + away.at, m_sizes ? m_target.size() + away.size : m_widget->size());
    if (m_widget->geometry() != at) m_widget->setGeometry(at);
    if (stepped) stepped();
}

void KisStudioGlide::start(const QRect &target, const Away &from)
{
    const Away now = awayNow();
    m_target = target;
    m_placed = true;
    markTarget();
    if (from.at.manhattanLength() + qAbs(from.size.width()) + qAbs(from.size.height()) < 2) {
        m_glide.stop();
    } else if (!isRunning() || !(from == now)) {
        // a new jump starts the glide again; else it keeps going
        m_glide.stop();
        m_from = from;
        m_glide.start();
    }
    place();
}

void KisStudioGlide::finish()
{
    if (!isRunning()) return;
    m_glide.stop();
    place();
}

void KisStudioGlide::goTo(const QRect &target, bool atOnce)
{
    m_sizes = true;
    Away from;
    if (!atOnce) from = {m_widget->pos() - target.topLeft(), m_widget->size() - target.size()};
    start(target, from);
}

void KisStudioGlide::moveTo(const QPoint &target, const std::optional<QPoint> &byPointer)
{
    m_sizes = false;
    overlayTo(QRect(target, m_widget->size()), byPointer, false);
}

void KisStudioGlide::moveTo(const QRect &target, const std::optional<QPoint> &byPointer, bool atOnce)
{
    m_sizes = true;
    overlayTo(target, byPointer, atOnce);
}

void KisStudioGlide::overlayTo(const QRect &target, const std::optional<QPoint> &byPointer, bool atOnce)
{
    m_overlay = true;
    const QWidget *area = m_widget->parentWidget();
    const QSize areaSize = area ? area->size() : QSize();
    // nothing to glide from: hidden, just shown (and settling in), or the window changed size
    const bool fresh = atOnce || !m_placed || !m_widget->isVisible() || areaSize != m_areaSize || !m_shown.isValid() || m_shown.elapsed() < 500;
    const QPoint extra = byPointer ? target.topLeft() - *byPointer : QPoint();
    Away from;
    if (!fresh) from = {m_widget->pos() - target.topLeft(), m_widget->size() - target.size()};
    if (byPointer && !fresh) {
        // dragged, it follows the pointer or stays put (held off something) at once, each way apart; only a jump
        // away from it (a catch) glides
        const QPoint moved = target.topLeft() - m_target.topLeft();
        const QPoint pointerPart = moved - (extra - m_extra);
        auto jump = [](int moved, int pointer) { return qAbs(moved) > 3 && qAbs(moved - pointer) > 3 ? moved : 0; };
        from.at = awayNow().at - QPoint(jump(moved.x(), pointerPart.x()), jump(moved.y(), pointerPart.y()));
    }
    m_areaSize = areaSize;
    m_extra = extra;
    start(target, from);
}

bool KisStudioGlide::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_widget) {
        if (event->type() == QEvent::Show) {
            m_shown.restart();
        } else if (event->type() == QEvent::Resize && m_placed) {
            markTarget();
        }
    }
    return QObject::eventFilter(watched, event);
}
