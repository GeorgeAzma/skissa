/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISPOPUPCLOSER_H
#define KISPOPUPCLOSER_H

#include <functional>

#include <QObject>
#include <QPoint>
#include <QPointer>

#include "kritaui_export.h"

class QWidget;

/**
 * Gives a frameless tool window popup behaviour: it closes on a press outside
 * it or when it loses focus. Used because Qt::Popup windows can't be
 * translucent on Windows.
 *
 * A press on \p anchor is swallowed after closing, so the button that opened
 * the popup toggles it rather than reopening it.
 */
class KRITAUI_EXPORT KisPopupCloser : public QObject
{
public:
    KisPopupCloser(QWidget *popup, QWidget *anchor = nullptr);

    /// For every popup and menu: a press on what opened it closes it, and doesn't open it again
    static void installToggle();

    /// Things are dragged out of \p source (colors, items): a press on it closes popups only when let go
    /// without a drag, so what is dragged can be dropped on an open popup
    static void markDragSource(QWidget *source);

    /// Off: the popup stays when the pointer goes elsewhere (pinned)
    void setEnabled(bool enabled) { m_enabled = enabled; }
    /// What opened the popup, if it wasn't known when the closer was made
    void setAnchor(QWidget *anchor) { m_anchor = anchor; }
    /// Presses outside that belong to the popup all the same (on the canvas handles it shows): they leave it open
    void setKeeps(const std::function<bool(QWidget *widget, const QPoint &global)> &keeps) { m_keeps = keeps; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    bool isInside(QWidget *widget) const;
    /// Told to close, it fades away first; false if it goes at once
    bool leave();
    /// Closes it now, faded or not
    void go();

    QWidget *m_popup;
    std::function<bool(QWidget *, const QPoint &)> m_keeps;
    QPointer<QWidget> m_anchor;
    /// Where the pointer was when the popup showed, and how far from it a press is still on what opened it (-1: anywhere)
    QPoint m_shownAt;
    int m_reach = -1;
    bool m_wasActive = false;
    bool m_enabled = true;
    /// Pressed on a drag source: the popup closes when that press is let go, unless a drag took it
    bool m_closeOnRelease = false;
    /// Faded away: closed now
    bool m_gone = false;
};

#endif // KISPOPUPCLOSER_H
