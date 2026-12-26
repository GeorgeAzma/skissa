/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOGLIDE_H
#define KISSTUDIOGLIDE_H

#include <QElapsedTimer>
#include <QObject>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QVariantAnimation>

#include <functional>
#include <optional>

#include "kritaui_export.h"

class QWidget;

/**
 * Moves a widget to its place, and to its size there, from where it is now: one interrupted goes on from where it had
 * come to. Glides begun in the same turn keep in step, so what stands in something that moves the other way stays still.
 *
 * An overlay (moveTo()) goes at once when nothing would be seen moving (hidden, just shown, its parent resized) and
 * where a drag's pointer takes it, gliding the rest, so a jump to a catch or out of another's way is seen. Its
 * "studioTarget" property is where it is going, for what keeps off it.
 */
class KRITAUI_EXPORT KisStudioGlide : public QObject
{
public:
    explicit KisStudioGlide(QWidget *widget);

    /// The glide of \p widget, made if it has none, or null if it has none
    static KisStudioGlide *of(QWidget *widget);
    static KisStudioGlide *find(const QWidget *widget);

    /// An overlay goes to \p target at the size it has; while dragged, \p byPointer is where the pointer alone would put it
    void moveTo(const QPoint &target, const std::optional<QPoint> &byPointer = std::nullopt);
    /// The same, its size going to that of \p target
    void moveTo(const QRect &target, const std::optional<QPoint> &byPointer = std::nullopt, bool atOnce = false);
    /// Anything else goes to \p target
    void goTo(const QRect &target, bool atOnce = false);
    /// Is where it was going, now
    void finish();
    bool isRunning() const { return m_glide.state() == QAbstractAnimation::Running; }

    /// Where it is going, or is when it isn't gliding
    QPoint target() const { return targetRect().topLeft(); }
    QRect targetRect() const;

    /// After each step, the last one too
    std::function<void()> stepped;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// How far it is from its target
    struct Away {
        QPoint at;
        QSize size {0, 0};
        bool operator==(const Away &other) const { return at == other.at && size == other.size; }
    };
    Away awayNow() const;
    void overlayTo(const QRect &target, const std::optional<QPoint> &byPointer, bool atOnce);
    void start(const QRect &target, const Away &from);
    void place();
    void markTarget();

    QWidget *m_widget;
    QVariantAnimation m_glide; ///< the part of m_from left
    Away m_from;
    QRect m_target;
    /// Its size is this one's to set, not only its place
    bool m_sizes {false};
    bool m_overlay {false};
    bool m_placed {false};
    /// The part of the place the pointer didn't make (a catch), at the last move
    QPoint m_extra;
    QSize m_areaSize;
    QElapsedTimer m_shown;
};

#endif
