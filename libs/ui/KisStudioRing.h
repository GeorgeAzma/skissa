/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIORING_H
#define KISSTUDIORING_H

#include <QElapsedTimer>
#include <QPointer>

#include <functional>

#include <KoColor.h>

#include "KisStudioFind.h"
#include "widgets/KisStudioPopup.h"

class KisMainWindow;
class KisStudioItemCard;
class KisStudioRings;

/**
 * A ring of items open around the pointer: the same items as on the rail and bars. While what opened it (a button or
 * a key) is held, moving aims and letting go picks; let go without having moved, it stays open: a click uses an item,
 * a drag moves it to another place or out of the ring, a right click opens its card, the middle's right click the
 * ring's own. Items dropped on it go in.
 */
class KisStudioRing : public KisStudioPopup
{
    Q_OBJECT
public:
    KisStudioRing(KisStudioRings *rings, KisMainWindow *mainWindow, const QString &id);
    ~KisStudioRing() override;

    /// What was under the pointer when it opened
    struct Here {
        KoColor color;
        bool hasColor {false};
        bool selection {false};
    };
    /// Opens it with its middle at \p global, over \p anchor
    void openAt(const QPoint &global, const Here &here, QWidget *anchor);

    /// What opened it is still down: a key, or a button if \p key is 0
    void hold(int key, bool pen);
    /// Told when the held button was let go, and whether it was the pen's
    std::function<void(bool pen)> buttonReleased;

    QString id() const { return m_id; }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    class Face;

    struct Slot {
        QString kept; ///< what is saved there: an item's key, or one of the ring's own (the color here, a recent brush)
        KisStudioFind::Item item; ///< what it is now; no key: nothing
    };

    void load();
    /// How many places show: those over the ring only with a selection
    int count() const;
    QPointF centerOf(int index) const;
    int nearest(const QPointF &pos) const;
    /// The place at \p pos, or -1
    int slotAt(const QPointF &pos) const;
    bool isMiddle(const QPointF &pos) const;
    bool isOutside(const QPointF &pos) const;

    void aim(const QPoint &global);
    void letGo();
    void use(int index);
    void fill(int index);
    /// Puts \p key at \p index; where it already is on the ring, the two change places
    void put(int index, const QString &key);
    void move(int from, int to);
    void showCard(int index);
    void showBrushSettings(int index);
    void showRingCard();
    void showBeside(KisStudioItemCard *card, const QPointF &center);
    void rename();

    KisStudioRings *m_rings {nullptr};
    KisMainWindow *m_mainWindow {nullptr};
    const QString m_id;
    Face *m_face {nullptr};
    QVector<Slot> m_slots;
    Here m_here;
    QPoint m_global;
    QPointer<QWidget> m_anchor;
    QPointF m_middle;
    int m_hover {-1};
    bool m_held {false};
    int m_heldKey {0};
    bool m_aimed {false};
    /// Since the held button was let go: its context menu event comes after it
    QElapsedTimer m_letGo;
    /// Since a pen opened it: Windows sends a mouse press of its own after the pen's
    QElapsedTimer m_penOpened;
};

#endif // KISSTUDIORING_H
