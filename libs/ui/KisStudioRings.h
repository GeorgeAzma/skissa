/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIORINGS_H
#define KISSTUDIORINGS_H

#include <QObject>
#include <QStringList>

#include <memory>

#include "KisStudioRing.h"
#include "kritaui_export.h"

class KisMainWindow;
class QAction;

/**
 * The ring of items that opens around the pointer (KisStudioRing): what is on it and what opens it, the right button on
 * the canvas or its key. Every change is a step Ctrl+Z takes back.
 */
class KRITAUI_EXPORT KisStudioRings : public QObject
{
    Q_OBJECT
public:
    explicit KisStudioRings(KisMainWindow *mainWindow);
    ~KisStudioRings() override;

    /// The items' keys by place, clockwise from the top, then those that show over the ring with a selection; empty: a
    /// free place
    QStringList items() const;
    void setItems(const QStringList &items);
    /// Puts \p key at place \p index; an item already on the ring changes places with what is there
    void put(int index, const QString &key);
    /// How many places the ring has around it
    int places() const;
    QString name() const;
    /// The action opening the ring, which holds its key
    QAction *action() const;

    /// Whether the right button opens the ring on the canvas
    void setOnCanvas(bool on);

    /// Opens the ring at \p global, for a tap of a button that does something else while held
    void rightTap(const QPoint &global);
    /// Opens the ring again where it was, with what was under the pointer then
    void reopen(const QPoint &global, const KisStudioRing::Here &here);

    /// Items only the ring has: the color under the pointer, and the brushes used lately
    static QString colorHere();
    /// Which recent brush \p key is, from 0; -1: none
    static int recentBrush(const QString &key);
    /// What was in place \p index at first; empty: nothing
    static QString defaultItem(int index);
    QString titleOf(const QString &key) const;

    /// Whether the setting \p id is the ring's
    static bool isSetting(const QString &id);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void openRing(int heldKey);
    void show(const QPoint &global, const KisStudioRing::Here &here);
    KisStudioRing::Here here(const QPoint &global) const;
    bool rightClick(QObject *watched, QEvent *event);

    struct Private;
    const std::unique_ptr<Private> d;
};

#endif // KISSTUDIORINGS_H
