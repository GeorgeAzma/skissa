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
 * The rings of items that open around the pointer (KisStudioRing): the main one, which ships filled, and those the
 * artist makes. Each has an action, so it takes a key, is found in Find and can be pinned; the right button opens one
 * of them on the canvas. Every change is a step Ctrl+Z takes back.
 */
class KRITAUI_EXPORT KisStudioRings : public QObject
{
    Q_OBJECT
public:
    explicit KisStudioRings(KisMainWindow *mainWindow);
    ~KisStudioRings() override;

    /// Creates an empty ring and returns its action, ready to be given a key
    QAction *createRing();

    /// The ring that ships with the app, opened by the right button unless another took it: its last items show over it
    /// with a selection
    static QString mainRing();

    /// The items' keys on ring \p id by place, clockwise from the top; empty: a free place
    QStringList items(const QString &id) const;
    void setItems(const QString &id, const QStringList &items);
    /// Puts \p key at place \p index; an item already on the ring changes places with what is there
    void put(const QString &id, int index, const QString &key);
    /// How many places ring \p id has around it
    int places(const QString &id) const;
    QString name(const QString &id) const;
    void rename(const QString &id, const QString &name);
    void remove(const QString &id);
    /// The action opening ring \p id, which holds its key
    QAction *action(const QString &id) const;

    /// The ring the right button (mouse or pen) opens on the canvas
    QString rightClickRing() const;
    void setRightClickRing(const QString &id);
    static QString rightClickKey();
    /// Whether the right button opens a ring on the canvas
    void setOnCanvas(bool on);

    /// Opens ring \p id at the pointer, or closes it if it is already open
    void open(const QString &id);
    /// Opens the right click's ring at \p global, for a tap of a button that does something else while held
    void rightTap(const QPoint &global);
    /// Opens ring \p id again where it was, with what was under the pointer then
    void reopen(const QString &id, const QPoint &global, const KisStudioRing::Here &here);

    /// Items only a ring has: the color under the pointer, and the brushes used lately
    static QString colorHere();
    /// Which recent brush \p key is, from 0; -1: none
    static int recentBrush(const QString &key);
    /// What was in place \p index of ring \p id at first; empty: nothing
    static QString defaultItem(const QString &id, int index);
    QString titleOf(const QString &key) const;

    /// Every ring but the main one (its id, name and items) as one JSON text, the setting Ctrl+Z takes back ("StudioRingsState")
    static QString state();
    static void setState(const QString &state);
    /// Whether the setting \p id is part of the rings
    static bool isSetting(const QString &id);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QAction *makeAction(const QString &id);
    /// The rings' actions made or dropped to match what is saved (after an undo)
    void syncActions();
    void openRing(const QString &id, int heldKey);
    void show(const QString &id, const QPoint &global, const KisStudioRing::Here &here);
    KisStudioRing::Here here(const QPoint &global) const;
    bool rightClick(QObject *watched, QEvent *event);

    struct Private;
    const std::unique_ptr<Private> d;
};

#endif // KISSTUDIORINGS_H
