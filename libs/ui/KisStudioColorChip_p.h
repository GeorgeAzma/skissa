/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOCOLORCHIP_P_H
#define KISSTUDIOCOLORCHIP_P_H

#include <QContextMenuEvent>
#include <QLineF>
#include <QPainter>
#include <QWidget>

#include <functional>

#include <KisModernStyle.h>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisStudioColorPanel.h"
#include "KisStudioClear.h"
#include "KisStudioFind.h"
#include "KisViewManager.h"
#include "kis_canvas_resource_provider.h"
#include "widgets/KisStudioColorField.h"
#include "widgets/KisStudioPopup.h"

/// The current colors as an item (KisStudioItems::colorsKey()), the current one over the last (Krita's background color): a click opens
/// the color panel, a click on the last or where the two meet swaps them, a drag carries the color under it, a right click picks it
class KisStudioColorChip : public QWidget
{
public:
    std::function<void(const QColor &color)> onDrag;

    /// \p side: its tile's
    KisStudioColorChip(KisMainWindow *mainWindow, int side, QWidget *parent)
        : QWidget(parent)
        , m_window(mainWindow)
        , m_scale(side / 40.0)
    {
        setFixedSize(side, side);
        setCursor(Qt::PointingHandCursor);
        setProperty("ownContextMenu", true);
        setToolTip(i18nc("@info:tooltip the current colors among the tools", "Colors\nDrag onto the image: fill\nClick where they meet: swap\nRight-click: change it"));
        KisCanvasResourceProvider *resources = this->resources();
        if (!resources) return;
        connect(resources, &KisCanvasResourceProvider::sigFGColorChanged, this, [this]() { update(); });
        connect(resources, &KisCanvasResourceProvider::sigBGColorChanged, this, [this]() { update(); });
        if (QAction *clear = KisStudioClear::action(mainWindow)) connect(clear, &QAction::toggled, this, [this]() { update(); });
        // the colors are only known once there is a canvas
        connect(mainWindow, &KisMainWindow::activeViewChanged, this, [this]() { update(); });
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor border = palette().color(QPalette::WindowText);
        border.setAlphaF(0.35);
        painter.setPen(QPen(border, 1));
        painter.setBrush(color(true));
        painter.drawEllipse(circle(true));
        // a ring in the window color separates the two even when they are similar
        painter.setPen(QPen(palette().color(QPalette::Window), 3));
        painter.setBrush(clear() ? KisStudioClear::brush(this) : QBrush(color(false)));
        painter.drawEllipse(circle(false));
        painter.setPen(QPen(border, 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(circle(false).adjusted(-1.5, -1.5, 1.5, 1.5));
    }

    // a click acts on release, so the press can also start dragging a color onto the canvas
    void mousePressEvent(QMouseEvent *event) override
    {
        m_pressed = event->button() == Qt::LeftButton;
        m_pressAt = event->pos();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_pressed || (event->pos() - m_pressAt).manhattanLength() < KisModernStyle::dragDistance(event)) return;
        m_pressed = false;
        // the transparent color is painted with, not dropped
        if (clear() && !onBackground(m_pressAt)) return;
        if (onDrag) onDrag(color(onBackground(m_pressAt)));
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!m_pressed || event->button() != Qt::LeftButton) return;
        m_pressed = false;
        KisCanvasResourceProvider *resources = this->resources();
        if (swapsAt(event->pos())) {
            if (!resources) return;
            const KoColor foreground = resources->fgColor();
            resources->setFGColor(resources->bgColor());
            resources->setBGColor(foreground);
        } else if (KisStudioFind *find = m_window->studioFind()) {
            find->run(QStringLiteral("panel:") + KisStudioColorPanel::id());
        }
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->accept();
        KisCanvasResourceProvider *resources = this->resources();
        if (!resources) return;
        const bool background = onBackground(event->pos());
        // the picker of that one color, beside the chip; the field is the strip's, as the chip may be made again under
        // the open picker, and goes when it closes
        auto *field = new KisStudioColorField(parentWidget());
        field->setGeometry(geometry());
        field->hide();
        field->setColor(color(background));
        QObject::connect(field, &KisStudioColorField::colorChanged, resources, [resources, background](const QColor &color) {
            const KoColor picked(color, resources->fgColor().colorSpace());
            if (background) resources->setBGColor(picked);
            else resources->setFGColor(picked);
        });
        field->openPicker();
        if (auto *popup = field->findChild<KisStudioPopup *>()) QObject::connect(popup, &QObject::destroyed, field, &QObject::deleteLater);
    }

private:
    KisCanvasResourceProvider *resources() const
    {
        return m_window->viewManager() ? m_window->viewManager()->canvasResourceProvider() : nullptr;
    }

    bool clear() const { return KisStudioClear::isOn(m_window); }

    QColor color(bool background) const
    {
        const KisCanvasResourceProvider *resources = this->resources();
        if (!resources) return background ? Qt::white : Qt::black;
        return (background ? resources->bgColor() : resources->fgColor()).toQColor();
    }

    QRectF circle(bool background) const
    {
        const QRectF at = background ? QRectF(17, 17, 20, 20) : QRectF(3, 3, 26, 26);
        return QRectF(at.topLeft() * m_scale, at.size() * m_scale);
    }

    /// The circle a point is nearer, measured in each one's radii: the back one's crescent is all its own
    bool onBackground(const QPoint &pos) const
    {
        auto reach = [pos](const QRectF &circle) { return QLineF(circle.center(), pos).length() / (circle.width() / 2); };
        return reach(circle(true)) < reach(circle(false));
    }

    /// The last color, and all of where the two meet
    bool swapsAt(const QPoint &pos) const
    {
        const QRectF last = circle(true);
        return onBackground(pos) || QLineF(last.center(), pos).length() <= last.width() / 2;
    }

    KisMainWindow *m_window;
    qreal m_scale;
    bool m_pressed {false};
    QPoint m_pressAt;
};

#endif // KISSTUDIOCOLORCHIP_P_H
