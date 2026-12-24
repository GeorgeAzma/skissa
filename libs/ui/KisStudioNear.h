/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIONEAR_H
#define KISSTUDIONEAR_H

#include <QObject>
#include <QPointer>

class QMouseEvent;
class QWidget;

/**
 * The empty edge of a bar above and below its buttons and values belongs to them: hands aim roughly, so a press just
 * off a small control is meant for it. The control lights and answers as if the pointer were on it.
 */
class KisStudioNear : public QObject
{
public:
    /// Has the controls in \p bar answer for the space around them
    static void watch(QWidget *bar);
    /// The control the empty place \p pos of \p bar belongs to; none on a control itself, on a grip, or between two
    /// items of a group, where a gap can be put
    static QWidget *controlAt(QWidget *bar, const QPoint &pos);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    explicit KisStudioNear(QWidget *bar);
    void light(QWidget *control);
    void pass(QWidget *control, QMouseEvent *event);

    QWidget *m_bar;
    QPointer<QWidget> m_lit;
    QPointer<QWidget> m_held;
};

#endif
