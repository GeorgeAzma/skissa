/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioZoomButton.h"

#include <QAction>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QTimer>
#include <QWheelEvent>

#include <cmath>

#include <KisModernStyle.h>
#include <KoCanvasController.h>
#include <kactioncollection.h>
#include <kis_icon_utils.h>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisStudioFind.h"
#include "KisStudioGuides.h"
#include "KisStudioItems.h"
#include "KisStudioItemCard.h"
#include "KisStudioViewGlide.h"
#include "KisView.h"
#include "KisViewManager.h"
#include "canvas/kis_canvas2.h"
#include "canvas/kis_canvas_controller.h"
#include "canvas/kis_coordinates_converter.h"

namespace
{
void trigger(KisMainWindow *mainWindow, const char *name)
{
    if (QAction *action = mainWindow->actionCollection()->action(QLatin1String(name))) action->trigger();
}

/// A number and its unit, smaller and fainter, on one baseline in the middle of \p rect
void paintNumber(QPainter &painter, const QRectF &rect, const QString &number, const QString &unit, const QFont &base, qreal scale, const QColor &ink)
{
    const QFont large = KisModernStyle::textFont(base, scale, QFont::DemiBold);
    const QFont small = KisModernStyle::textFont(base, scale * 0.8);
    const QFontMetricsF largeMetrics(large);
    const qreal wide = largeMetrics.horizontalAdvance(number);
    // centered on the digits' height rather than the font's
    const QPointF at(rect.center().x() - (wide + QFontMetricsF(small).horizontalAdvance(unit)) / 2, rect.center().y() + largeMetrics.capHeight() / 2);
    painter.setFont(large);
    painter.setPen(ink);
    painter.drawText(at, number);
    painter.setFont(small);
    painter.setPen(KisModernStyle::secondaryInk(ink));
    painter.drawText(at + QPointF(wide + 0.5, 0), unit);
}
}

KisStudioZoomButton::KisStudioZoomButton(KisMainWindow *mainWindow, QWidget *parent)
    : KisStudioItemButton(parent)
    , m_mainWindow(mainWindow)
{
    setObjectName(QLatin1String(name));
    showsKey = false;
    connect(this, &QToolButton::clicked, this, [this]() {
        if (m_pressedAngle) KisStudioViewGlide::glide(m_view, [this]() { trigger(m_mainWindow, "reset_canvas_rotation"); });
        else showView();
    });
    connect(mainWindow, &KisMainWindow::activeViewChanged, this, &KisStudioZoomButton::follow);
    // when the last document closes no view becomes active; only the view manager reports it
    if (KisViewManager *manager = mainWindow->viewManager()) connect(manager, &KisViewManager::viewChanged, this, &KisStudioZoomButton::follow);
    follow();
}

void KisStudioZoomButton::addAction(KisMainWindow *mainWindow)
{
    const QString name = KisStudioItems::zoomKey().mid(int(qstrlen("action:")));
    if (mainWindow->actionCollection()->action(name)) return;
    auto *action = new QAction(KisIconUtils::loadIcon(QStringLiteral("studio_zoom")), i18nc("@action the view's zoom: 100%, and from there to fit", "Zoom"), mainWindow);
    action->setObjectName(name);
    action->setShortcutContext(Qt::WindowShortcut);
    KisStudioShortcuts::restore(action);
    mainWindow->actionCollection()->addAction(name, action);
    connect(action, &QAction::triggered, mainWindow, [mainWindow]() {
        KisView *view = mainWindow->activeView();
        if (!view || !view->canvasBase()) return;
        // what shows as 100% counts as 100%
        const bool there = qRound(view->canvasBase()->coordinatesConverter()->effectiveZoom() * 100.0) == 100;
        KisStudioViewGlide::glide(view, [mainWindow, there]() { trigger(mainWindow, there ? "zoom_to_fit" : "zoom_to_100pct"); });
    });
}

void KisStudioZoomButton::showView()
{
    if (!m_view || !m_view->canvasBase()) return;
    auto *card = new KisStudioItemCard(m_mainWindow, KisIconUtils::loadIcon(QStringLiteral("studio_zoom")), i18nc("@title how the canvas is looked at", "View"), nullptr);
    // ways to look at it, each also an item to drag out where it is wanted
    QVector<KisStudioItemCard::Choice> looks;
    for (const char *name : {"mirror_canvas", "studio_value_view", "studio_squint"}) {
        QAction *action = m_mainWindow->actionCollection()->action(QLatin1String(name));
        if (!action) continue;
        KisStudioItemCard::Choice look;
        look.key = QStringLiteral("action:") + QLatin1String(name);
        look.icon = action->icon();
        look.title = look.key == QLatin1String("action:mirror_canvas") ? i18nc("@option the view flipped, short", "Mirror")
            : look.key == QLatin1String("action:studio_value_view")    ? i18nc("@option the picture in grays, short", "Gray")
                                                                      : i18nc("@option the picture blurred, short", "Squint");
        look.named = true;
        look.action = action;
        look.current = action->isChecked();
        look.pick = [action = QPointer<QAction>(action)]() {
            if (action) action->trigger();
        };
        looks << look;
    }
    KisStudioFind::Item guides;
    if (KisStudioItems::find(m_mainWindow, KisStudioItems::symmetryKey(), &guides)) {
        KisStudioItemCard::Choice choice;
        choice.key = KisStudioItems::symmetryKey();
        choice.icon = guides.icon;
        choice.title = guides.title;
        choice.named = true;
        choice.pick = [this, self = QPointer<KisStudioZoomButton>(this)]() {
            // once the card is gone
            if (self) QTimer::singleShot(0, this, [this]() { KisStudioGuides::open(m_mainWindow, this); });
        };
        looks << choice;
    }
    card->setChoices(looks);
    auto zoomTo = [this](const char *name) {
        return [this, name]() { KisStudioViewGlide::glide(m_view, [this, name]() { trigger(m_mainWindow, name); }); };
    };
    card->addCommand({KisIconUtils::loadIcon(QStringLiteral("zoom-fit")), i18nc("@action the whole image in the view", "Fit"), zoomTo("zoom_to_fit")});
    card->addCommand({KisIconUtils::loadIcon(QStringLiteral("zoom-original")), i18nc("@action a zoom", "100%"), zoomTo("zoom_to_100pct")});
    card->popupBeside(this);
}

void KisStudioZoomButton::follow()
{
    for (const QMetaObject::Connection &connection : qAsConst(m_connections)) disconnect(connection);
    m_connections.clear();
    m_view = m_mainWindow->activeView();
    KisCanvas2 *canvas = m_view ? m_view->canvasBase() : nullptr;
    if (!canvas || !m_view->canvasController()) return;

    auto showZoom = [this](qreal zoom) {
        const QString text = QString::number(zoom * 100.0, 'f', zoom < 0.1 ? 1 : 0);
        // a zoom gesture reports every step, most of them showing the same number
        if (text == m_zoom) return;
        const bool wider = text.size() != m_zoom.size();
        m_zoom = text;
        if (wider) updateGeometry();
        update();
    };
    auto showAngle = [this](qreal angle) {
        angle = std::remainder(angle, 360.0);
        if (qAbs(angle) < 0.5) angle = 0;
        if (qRound(angle) == qRound(m_angle)) return;
        m_angle = angle;
        setToolTip(isTurned() ? i18nc("@info:tooltip", "View\nClick: more, or straighten\nScroll: zoom, or turn")
                              : i18nc("@info:tooltip", "View\nScroll: zoom"));
        update();
    };
    setToolTip(i18nc("@info:tooltip", "View\nScroll: zoom"));
    KoCanvasControllerProxyObject *proxy = m_view->canvasController()->proxyObject;
    m_connections << connect(proxy, &KoCanvasControllerProxyObject::effectiveZoomChanged, this, showZoom)
                  << connect(proxy, &KoCanvasControllerProxyObject::documentRotationChanged, this, showAngle);
    showZoom(canvas->coordinatesConverter()->effectiveZoom());
    showAngle(canvas->rotationAngle());
}

bool KisStudioZoomButton::isTurned() const
{
    return qRound(m_angle) != 0;
}

bool KisStudioZoomButton::onAngle(const QPoint &pos) const
{
    return isTurned() && pos.y() > height() / 2;
}

QSize KisStudioZoomButton::sizeHint() const
{
    const QFontMetricsF metrics(KisModernStyle::textFont(font(), 1.0, QFont::DemiBold));
    return QSize(qMax(KisStudioItemButton::sizeHint().width(), qCeil(metrics.horizontalAdvance(m_zoom + QLatin1Char('%'))) + 2 * KisModernStyle::space1),
                 KisStudioItemButton::sizeHint().height());
}

void KisStudioZoomButton::mousePressEvent(QMouseEvent *event)
{
    m_pressedAngle = onAngle(event->pos());
    KisStudioItemButton::mousePressEvent(event);
}

void KisStudioZoomButton::wheelEvent(QWheelEvent *event)
{
    const int steps = KisModernStyle::wheelSteps(event, this);
    event->accept();
    if (!steps || !m_view || !m_view->canvasBase()) return;
    if (onAngle(event->position().toPoint())) {
        // to the next whole 15° each notch, 1° with Shift
        const qreal step = event->modifiers() & Qt::ShiftModifier ? 1.0 : 15.0;
        const qreal angle = m_view->canvasBase()->rotationAngle();
        const qreal from = steps > 0 ? std::floor(angle / step + 0.001) : std::ceil(angle / step - 0.001);
        m_view->canvasController()->rotateCanvas((from + steps) * step - angle);
        return;
    }
    for (int i = 0; i < qAbs(steps); i++) trigger(m_mainWindow, steps > 0 ? "view_zoom_in" : "view_zoom_out");
}

void KisStudioZoomButton::paintEvent(QPaintEvent *event)
{
    KisStudioItemButton::paintEvent(event);
    if (m_zoom.isEmpty()) return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QColor ink = palette().color(QPalette::ButtonText);
    const QString percent = i18nc("the unit after a zoom level", "%");
    const QRectF all(rect());
    // a number of four digits is still inside its tile
    const qreal scale = m_zoom.size() > 3 ? 0.85 : 1.0;
    if (!isTurned()) {
        paintNumber(painter, all, m_zoom, percent, font(), scale, ink);
        return;
    }
    const qreal half = all.height() / 2 - KisModernStyle::space1;
    paintNumber(painter, QRectF(all.left(), all.top() + KisModernStyle::space1, all.width(), half), m_zoom, percent, font(), scale * 0.9, ink);
    paintNumber(painter, QRectF(all.left(), all.top() + KisModernStyle::space1 + half, all.width(), half), QString::number(qRound(m_angle)),
                QStringLiteral("°"), font(), 0.9, ink);
}
