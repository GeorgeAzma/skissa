/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioFlash.h"

#include <algorithm>

#include <QElapsedTimer>
#include <QHash>
#include <QPainter>
#include <QPointer>
#include <QVariantAnimation>
#include <QAbstractItemView>
#include <QWidget>

#include <KisModernStyle.h>
#include <kis_node.h>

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
