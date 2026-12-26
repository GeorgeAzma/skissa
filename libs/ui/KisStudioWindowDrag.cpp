/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioWindowDrag.h"

#include <QCursor>
#include <QGuiApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QVariant>
#include <QWidget>
#include <QWindow>
#include <QtGui/private/qhighdpiscaling_p.h>

#include <KisModernStyle.h>

#include "KisMainWindow.h"
#include "KisUpdatePacer.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

/// On a window that fills half the screen: that half, and the place it had before
constexpr const char *halfProperty = "studioWindowHalf";
constexpr const char *floatingProperty = "studioWindowFloating";

/// How near an edge of the screen the pointer counts as at it
constexpr int edgeReach = 2;

/// Where the window goes when let go
class Outline : public QWidget
{
public:
    explicit Outline(QWidget *window)
        : QWidget(window, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus | Qt::NoDropShadowWindowHint)
    {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor fill = palette().color(QPalette::Window);
        fill.setAlphaF(0.4);
        QColor line = palette().color(QPalette::WindowText);
        line.setAlphaF(0.6);
        painter.setPen(QPen(line, 1.5));
        painter.setBrush(fill);
        painter.drawPath(KisModernStyle::squircle(QRectF(rect()).adjusted(8, 8, -8, -8), KisModernStyle::panelRadius));
    }
};

QScreen *screenAt(const QPoint &pos, const QWidget *window)
{
    if (QScreen *screen = QGuiApplication::screenAt(pos)) return screen;
    return window->windowHandle() ? window->windowHandle()->screen() : QGuiApplication::primaryScreen();
}

/// Where a maximized \p window goes back to. Qt takes off a frame that this window doesn't have, so it would shrink each time
QRect normalPlaceOf(const QWidget *window)
{
#ifdef Q_OS_WIN
    WINDOWPLACEMENT placement {};
    placement.length = sizeof(placement);
    if (window->isMaximized() && GetWindowPlacement(reinterpret_cast<HWND>(window->winId()), &placement)) {
        const RECT &rect = placement.rcNormalPosition;
        return QHighDpi::fromNativePixels(QRect(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top), window->windowHandle());
    }
#endif
    return window->normalGeometry();
}

} // namespace

KisStudioWindowDrag::KisStudioWindowDrag(QWidget *held, bool corner)
    : m_held(held)
    , m_corner(corner)
{
}

KisStudioWindowDrag::~KisStudioWindowDrag()
{
    delete m_outline.data();
}

void KisStudioWindowDrag::press(QMouseEvent *event)
{
    release();
    m_button = event->button();
    m_pressed = event->globalPos();
}

bool KisStudioWindowDrag::move(QMouseEvent *event)
{
    if (m_button == Qt::NoButton) return false;
    if (!(event->buttons() & m_button)) {
        // let go where this didn't hear of it
        release();
        return false;
    }
    if (!m_dragging) {
        if ((event->globalPos() - m_pressed).manhattanLength() <= KisModernStyle::dragDistance(event)) return false;
        begin();
        KisUpdatePacer::setDragged(m_button == Qt::LeftButton ? KisUpdatePacer::Dragged::Moved : KisUpdatePacer::Dragged::Resized);
    }
    if (m_button == Qt::LeftButton) moveTo(event->globalPos());
    else sizeTo(event);
    return true;
}

void KisStudioWindowDrag::begin()
{
    QWidget *window = m_held->window();
    m_dragging = true;
    const QRect now = window->geometry();
    const bool half = window->property(halfProperty).toRect() == now;
    const bool filling = window->isMaximized() || window->isFullScreen();
    m_floating = filling ? normalPlaceOf(window) : half ? window->property(floatingProperty).toRect() : now;
    // never had a size of its own
    const QRect room = screenAt(m_pressed, window)->availableGeometry();
    if (filling && (m_floating.width() >= room.width() || m_floating.height() >= room.height())) {
        m_floating = QRect(room.topLeft(), room.size() * 3 / 4);
    }
    if (m_button == Qt::RightButton) {
        m_from = now;
        m_pulled = QPoint();
        m_last = m_pressed;
        if (filling) restoreTo(m_from);
        QGuiApplication::setOverrideCursor(Qt::SizeFDiagCursor);
        return;
    }
    m_offset = m_pressed - now.topLeft();
    if (m_floating.size() != now.size()) {
        // smaller now: held at the same share of it, unless its corner is what is held
        if (!m_corner) m_offset = QPoint(m_offset.x() * m_floating.width() / qMax(1, now.width()), m_offset.y() * m_floating.height() / qMax(1, now.height()));
        const QRect place(m_pressed - m_offset, m_floating.size());
        if (filling) restoreTo(place);
        else window->setGeometry(place);
    }
}

void KisStudioWindowDrag::moveTo(const QPoint &pos)
{
    QWidget *window = m_held->window();
    window->setGeometry(QRect(pos - m_offset, m_floating.size()));
    const QRect place = target(pos);
    if (place != m_target) {
        m_target = place;
        showTarget(place);
    }
}

void KisStudioWindowDrag::sizeTo(QMouseEvent *event)
{
    QWidget *window = m_held->window();
    QPoint pos = event->globalPos();
    const QRect screen = screenAt(m_last, window)->geometry();
    QPoint step = pos - m_last;
    // moves from before the pointer came in across the screen may still arrive, and would count as a pull all the way back
    if (qAbs(step.x()) > screen.width() / 2) step.rx() -= step.x() > 0 ? screen.width() : -screen.width();
    if (qAbs(step.y()) > screen.height() / 2) step.ry() -= step.y() > 0 ? screen.height() : -screen.height();
    m_last = pos;

    // a pen is where it is: only a mouse's pointer can be put elsewhere
    if (event->source() == Qt::MouseEventNotSynthesized) {
        if (pos.x() <= screen.left()) pos.setX(screen.right() - 1);
        else if (pos.x() >= screen.right()) pos.setX(screen.left() + 1);
        if (pos.y() <= screen.top()) pos.setY(screen.bottom() - 1);
        else if (pos.y() >= screen.bottom()) pos.setY(screen.top() + 1);
        if (pos != m_last) {
            QCursor::setPos(pos);
            m_last = pos;
        }
    }

    // stopped at the smallest size and at the room's edge, and pulling back answers from there at once
    const QSize least = window->minimumSize().expandedTo(window->minimumSizeHint());
    const QRect room = screenAt(m_from.topLeft(), window)->availableGeometry();
    auto pull = [](int pulled, int size, int least, int most) { return qBound(qMin(least, size), size + pulled, qMax(most, size)) - size; };
    m_pulled = QPoint(pull(m_pulled.x() + step.x(), m_from.width(), least.width(), room.right() + 1 - m_from.left()),
                      pull(m_pulled.y() + step.y(), m_from.height(), least.height(), room.bottom() + 1 - m_from.top()));
    window->setGeometry(QRect(m_from.topLeft(), m_from.size() + QSize(m_pulled.x(), m_pulled.y())));
}

bool KisStudioWindowDrag::release()
{
    const bool dragged = m_dragging;
    if (dragged) KisUpdatePacer::setDragged(KisUpdatePacer::Dragged::No);
    if (m_dragging && m_button == Qt::RightButton) QGuiApplication::restoreOverrideCursor();
    m_dragging = false;
    m_button = Qt::NoButton;
    const QRect place = m_target;
    m_target = QRect();
    if (m_outline) m_outline->hide();
    if (!dragged || place.isEmpty()) return dragged;

    QWidget *window = m_held->window();
    // where it goes back to when it is taken off the edge, all of it on the screen
    const QRect room = screenAt(place.center(), window)->availableGeometry();
    QRect floating = m_floating;
    floating.moveLeft(qBound(room.left(), floating.left(), qMax(room.left(), room.right() + 1 - floating.width())));
    floating.moveTop(qBound(room.top(), floating.top(), qMax(room.top(), room.bottom() + 1 - floating.height())));
    if (place == room) {
        window->setGeometry(floating);
        window->showMaximized();
    } else {
        window->setGeometry(place);
        window->setProperty(floatingProperty, floating);
        // as it came out, should it not get that small
        window->setProperty(halfProperty, window->geometry());
    }
    return dragged;
}

void KisStudioWindowDrag::restoreTo(const QRect &place)
{
    QWidget *window = m_held->window();
    // out of full screen Qt puts the window where it was before, which may be maximized
    if (auto *main = window->isFullScreen() ? qobject_cast<KisMainWindow *>(window) : nullptr) main->viewFullscreen(false);
#ifdef Q_OS_WIN
    HWND hwnd = reinterpret_cast<HWND>(window->winId());
    WINDOWPLACEMENT placement {};
    placement.length = sizeof(placement);
    if (hwnd && GetWindowPlacement(hwnd, &placement)) {
        const QRect native = QHighDpi::toNativePixels(place, window->windowHandle());
        placement.showCmd = SW_SHOWNORMAL;
        placement.rcNormalPosition = {native.left(), native.top(), native.right() + 1, native.bottom() + 1};
        SetWindowPlacement(hwnd, &placement);
    }
#endif
    if (window->isMaximized()) window->showNormal();
    window->setGeometry(place);
}

QRect KisStudioWindowDrag::target(const QPoint &pos) const
{
    const QScreen *screen = screenAt(pos, m_held->window());
    const QRect whole = screen->geometry();
    const QRect room = screen->availableGeometry();
    if (pos.y() <= whole.top() + edgeReach) return room;
    const int half = room.width() / 2;
    if (pos.x() <= whole.left() + edgeReach) return QRect(room.left(), room.top(), half, room.height());
    if (pos.x() >= whole.right() - edgeReach) return QRect(room.right() + 1 - half, room.top(), half, room.height());
    return QRect();
}

void KisStudioWindowDrag::showTarget(const QRect &place)
{
    if (place.isEmpty()) {
        if (m_outline) m_outline->hide();
        return;
    }
    if (!m_outline) m_outline = new Outline(m_held->window());
    m_outline->setGeometry(place);
    m_outline->show();
}
