/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioCanvasRing.h"

#include <QKeyEvent>
#include <functional>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>
#include <QWheelEvent>
#include <QtMath>

#include <klocalizedstring.h>

#include <KisModernStyle.h>
#include <KoColor.h>
#include <kis_icon_utils.h>

#include "KisStudioGlass.h"
#include "KisViewManager.h"
#include "canvas/kis_canvas2.h"
#include "canvas/kis_coordinates_converter.h"
#include "kis_action.h"
#include "kis_action_manager.h"
#include "kis_canvas_resource_provider.h"
#include "kis_favorite_resource_manager.h"
#include "kis_node_manager.h"
#include <kis_image.h>
#include <kis_layer.h>
#include <kis_paint_device.h>
#include <brushengine/kis_paintop_preset.h>

namespace {

constexpr int ringRadius = 116;
constexpr int pad = 6;
constexpr int slotRadius = 24;
constexpr int slotReach = ringRadius - 30;
constexpr int dropRadius = 9;
constexpr int dropReach = 44;
constexpr int middleRadius = 22;
constexpr int rowHeight = 36;
constexpr int buttonWidth = 40;
constexpr int maxBrushes = 10;
constexpr int maxColors = 10;

enum class Kind { None, Brush, Color, Middle, Button };

struct Part {
    Kind kind {Kind::None};
    int index {-1};
    bool operator==(const Part &other) const { return kind == other.kind && index == other.index; }
    bool operator!=(const Part &other) const { return !(*this == other); }
};

struct Button {
    QString icon;
    bool mirrored; ///< drawn flipped, as redo is undo's arrow turned around
    QString name;
    std::function<void(KisViewManager *)> act;
};

/// The row under the ring: glass of its own (a widget has one glass shape), drawn by the ring
class RowGlass : public QWidget
{
public:
    std::function<void(QPainter &)> paintContent;

    explicit RowGlass(QWidget *parent)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor rim = palette().color(QPalette::WindowText);
        rim.setAlphaF(0.12);
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        KisStudioGlass::paintBorder(painter, this, KisStudioGlass::paint(painter, this, box, KisModernStyle::tileRadius), rim);
        if (paintContent) paintContent(painter);
    }
};

/// The visible paint layers with paint at \p point, topmost first
void layersWithPaintAt(KisNodeSP node, const QPoint &point, KisNodeList &found)
{
    for (KisNodeSP child = node ? node->lastChild() : KisNodeSP(); child; child = child->prevSibling()) {
        if (!child->visible() || !qobject_cast<KisLayer *>(child.data())) continue;
        if (child->childCount() > 0) {
            layersWithPaintAt(child, point, found);
            continue;
        }
        KisPaintDeviceSP device = child->paintDevice();
        if (!device || !device->exactBounds().contains(point)) continue;
        KoColor color;
        device->pixel(point.x(), point.y(), &color);
        if (color.opacityU8() > 0) found << child;
    }
}

void trigger(KisViewManager *view, const QString &name)
{
    if (!view || !view->actionManager()) return;
    if (KisAction *action = view->actionManager()->actionByName(name)) action->trigger();
}

} // namespace

struct KisStudioCanvasRing::Private {
    KisViewManager *view {nullptr};
    KisFavoriteResourceManager *favorites {nullptr};
    QList<QImage> brushImages;
    QVector<QString> brushNames;
    QVector<QColor> colors;
    QVector<KoColor> recent;
    QVector<Button> buttons;
    RowGlass *row {nullptr};
    QPoint openedAt; ///< where it opened, on the canvas widget
    Part hover;
    Part pressed;
    bool sizing {false};
    qreal sizeAtPress {0};
    qreal reachAtPress {0};

    QPointF middle() const { return QPointF(pad + ringRadius, pad + ringRadius); }

    QPointF brushAt(int i) const
    {
        const int count = qMax(1, int(brushImages.size()));
        const qreal angle = -M_PI / 2 + 2 * M_PI * i / count;
        return middle() + QPointF(std::cos(angle), std::sin(angle)) * slotReach;
    }

    QPointF colorAt(int i) const
    {
        const int count = qMax(1, int(colors.size()));
        const qreal angle = -M_PI / 2 + 2 * M_PI * i / count;
        return middle() + QPointF(std::cos(angle), std::sin(angle)) * dropReach;
    }

    QRectF rowRect() const
    {
        const qreal width = buttons.size() * buttonWidth + 2 * KisModernStyle::space1;
        return QRectF(middle().x() - width / 2, pad + 2 * ringRadius + KisModernStyle::space2, width, rowHeight);
    }

    QRectF buttonRect(int i) const
    {
        const QRectF row = rowRect();
        return QRectF(row.left() + KisModernStyle::space1 + i * buttonWidth, row.top() + 2, buttonWidth, rowHeight - 4);
    }

    Part partAt(const QPointF &pos) const
    {
        const auto near = [&](const QPointF &center, qreal radius) {
            const QPointF off = pos - center;
            return off.x() * off.x() + off.y() * off.y() <= radius * radius;
        };
        for (int i = 0; i < buttons.size(); i++) {
            if (buttonRect(i).contains(pos)) return {Kind::Button, i};
        }
        if (near(middle(), middleRadius + 4)) return {Kind::Middle, 0};
        for (int i = 0; i < colors.size(); i++) {
            if (near(colorAt(i), dropRadius + 3)) return {Kind::Color, i};
        }
        for (int i = 0; i < brushImages.size(); i++) {
            if (near(brushAt(i), slotRadius + 3)) return {Kind::Brush, i};
        }
        return {};
    }

    KisCanvasResourceProvider *resources() const { return view ? view->canvasResourceProvider() : nullptr; }

    qreal zoom() const
    {
        KisCanvas2 *canvas = view ? view->canvasBase() : nullptr;
        return canvas && canvas->coordinatesConverter() ? canvas->coordinatesConverter()->effectiveZoom() : 1.0;
    }

    void setSize(qreal size)
    {
        if (KisCanvasResourceProvider *provider = resources()) provider->setSize(qBound(1.0, size, 1000.0));
    }
};

KisStudioCanvasRing::KisStudioCanvasRing(KisViewManager *view, KisFavoriteResourceManager *favorites, QWidget *parent)
    : QWidget(parent)
    , d(new Private)
{
    d->view = view;
    d->favorites = favorites;
    d->buttons = {
        {QStringLiteral("studio_undo"), false, i18nc("@info:tooltip", "Undo"), [](KisViewManager *v) { trigger(v, QStringLiteral("edit_undo")); }},
        {QStringLiteral("studio_undo"), true, i18nc("@info:tooltip", "Redo"), [](KisViewManager *v) { trigger(v, QStringLiteral("edit_redo")); }},
        {QStringLiteral("studio_mirror_view"), false, i18nc("@info:tooltip the canvas turned and flipped back", "Straighten view"),
         [](KisViewManager *v) {
             trigger(v, QStringLiteral("reset_canvas_rotation"));
             KisAction *mirror = v && v->actionManager() ? v->actionManager()->actionByName(QStringLiteral("mirror_canvas")) : nullptr;
             if (mirror && mirror->isChecked()) mirror->trigger();
         }},
        {QStringLiteral("studio_layers"), false, i18nc("@info:tooltip pick the layer painted where the ring opened; again for the one below", "Layer here"),
         [this](KisViewManager *) { pickLayerHere(); }},
    };
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_NoSystemBackground);
    resize(2 * (pad + ringRadius), int(d->rowRect().bottom()) + pad);
    d->row = new RowGlass(this);
    d->row->setGeometry(d->rowRect().toAlignedRect());
    d->row->paintContent = [this](QPainter &painter) {
        const QColor ink = palette().color(QPalette::WindowText);
        painter.translate(-d->row->pos());
        for (int i = 0; i < d->buttons.size(); i++) {
            const QRectF box = d->buttonRect(i);
            if (d->hover == Part{Kind::Button, i}) {
                QColor lit = ink;
                lit.setAlphaF(d->pressed == d->hover ? 0.16 : 0.08);
                painter.fillPath(KisModernStyle::squircle(box, KisModernStyle::cornerRadius), lit);
            }
            const QIcon icon = KisIconUtils::loadIcon(d->buttons[i].icon);
            const int side = 20;
            const QRect spot(QPoint(int(box.center().x()) - side / 2, int(box.center().y()) - side / 2), QSize(side, side));
            if (d->buttons[i].mirrored) {
                painter.save();
                painter.translate(spot.center().x() * 2 + 1, 0);
                painter.scale(-1, 1);
                icon.paint(&painter, spot);
                painter.restore();
            } else {
                icon.paint(&painter, spot);
            }
        }
    };
    hide();
}

KisStudioCanvasRing::~KisStudioCanvasRing() = default;

void KisStudioCanvasRing::popup(const QPoint &position)
{
    d->brushImages.clear();
    d->brushNames.clear();
    if (d->favorites) {
        d->brushImages = d->favorites->favoritePresetImages().mid(0, maxBrushes);
        d->brushNames = d->favorites->favoritePresetNamesList().mid(0, d->brushImages.size());
    }
    d->colors.clear();
    d->recent.clear();
    if (d->favorites) {
        for (int i = 0; i < qMin(maxColors, d->favorites->recentColorsTotal()); i++) {
            const KoColor color = d->favorites->recentColorAt(i);
            d->recent << color;
            d->colors << color.toQColor();
        }
    }
    d->hover = {};
    d->pressed = {};
    d->sizing = false;
    d->openedAt = position;

    // its middle at the pen, kept whole on the canvas
    QPoint at = position - d->middle().toPoint();
    if (QWidget *area = parentWidget()) {
        at.setX(qBound(0, at.x(), qMax(0, area->width() - width())));
        at.setY(qBound(0, at.y(), qMax(0, area->height() - height())));
    }
    move(at);
    show();
    raise();
    setFocus(Qt::PopupFocusReason);
}

bool KisStudioCanvasRing::onScreen()
{
    return isVisible();
}

void KisStudioCanvasRing::dismiss()
{
    if (!isVisible()) return;
    QToolTip::hideText();
    hide();
    if (parentWidget()) parentWidget()->setFocus(Qt::OtherFocusReason);
}

void KisStudioCanvasRing::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QColor ink = palette().color(QPalette::WindowText);
    QColor rim = ink;
    rim.setAlphaF(0.12);

    const QRectF disc(d->middle() - QPointF(ringRadius, ringRadius), QSizeF(2 * ringRadius, 2 * ringRadius));
    KisStudioGlass::paintBorder(painter, this, KisStudioGlass::paint(painter, this, disc, ringRadius), rim);

    KisCanvasResourceProvider *provider = d->resources();
    const QString current = provider && provider->currentPreset() ? provider->currentPreset()->name() : QString();

    for (int i = 0; i < d->brushImages.size(); i++) {
        const QPointF center = d->brushAt(i);
        const bool lit = d->hover == Part{Kind::Brush, i};
        const qreal radius = slotRadius + (lit ? 2 : 0);
        QPainterPath circle;
        circle.addEllipse(center, radius, radius);
        QColor ground = ink;
        ground.setAlphaF(0.06);
        painter.fillPath(circle, ground);
        painter.save();
        painter.setClipPath(circle);
        const QImage &image = d->brushImages[i];
        if (!image.isNull()) {
            const QSizeF size = QSizeF(image.size()).scaled(QSizeF(2 * radius, 2 * radius), Qt::KeepAspectRatioByExpanding);
            painter.drawImage(QRectF(center - QPointF(size.width() / 2, size.height() / 2), size), image);
        }
        painter.restore();
        if (d->brushNames.value(i) == current) {
            painter.setPen(QPen(KisModernStyle::selectedRow(palette()), 2.5));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(center, radius + 1.5, radius + 1.5);
        } else if (lit) {
            QColor edge = ink;
            edge.setAlphaF(0.45);
            painter.setPen(QPen(edge, 1.5));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(center, radius + 1, radius + 1);
        }
    }

    for (int i = 0; i < d->colors.size(); i++) {
        const bool lit = d->hover == Part{Kind::Color, i};
        const qreal radius = dropRadius + (lit ? 2.5 : 0);
        QColor edge = ink;
        edge.setAlphaF(0.25);
        painter.setPen(QPen(edge, 1));
        painter.setBrush(d->colors[i]);
        painter.drawEllipse(d->colorAt(i), radius, radius);
    }

    // the paint color, and while sizing the brush's dab as large as the canvas shows it
    const QColor paint = provider ? provider->fgColor().toQColor() : ink;
    QColor edge = ink;
    edge.setAlphaF(d->hover.kind == Kind::Middle || d->sizing ? 0.6 : 0.25);
    painter.setPen(QPen(edge, 1.2));
    painter.setBrush(paint);
    painter.drawEllipse(d->middle(), middleRadius, middleRadius);
    if (d->sizing && provider) {
        const qreal dab = qBound(1.0, provider->size() * d->zoom() / 2, qreal(ringRadius - 2));
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(0, 0, 0, 160), 2.5));
        painter.drawEllipse(d->middle(), dab, dab);
        painter.setPen(QPen(QColor(255, 255, 255, 220), 1.2));
        painter.drawEllipse(d->middle(), dab, dab);
    }
}

void KisStudioCanvasRing::mousePressEvent(QMouseEvent *event)
{
    const Part part = d->partAt(event->localPos());
    if (event->button() != Qt::LeftButton) {
        // a right click elsewhere on it closes it, as a second right click on the canvas does
        if (event->button() == Qt::RightButton) {
            dismiss();
            Q_EMIT finished();
        }
        return;
    }
    d->pressed = part;
    if (part.kind == Kind::Middle && d->resources()) {
        d->sizing = true;
        d->sizeAtPress = d->resources()->size();
        const QPointF off = event->localPos() - d->middle();
        d->reachAtPress = std::hypot(off.x(), off.y());
    } else if (part.kind == Kind::None) {
        const QPointF off = event->localPos() - d->middle();
        const bool onDisc = std::hypot(off.x(), off.y()) <= ringRadius;
        if (!onDisc && !d->rowRect().contains(event->localPos())) {
            dismiss();
            Q_EMIT finished();
            return;
        }
    }
    update();
}

void KisStudioCanvasRing::mouseMoveEvent(QMouseEvent *event)
{
    if (d->sizing) {
        // out from the middle grows the brush, in shrinks it, by ratios as the size scrubber does
        const QPointF off = event->localPos() - d->middle();
        const qreal reach = std::hypot(off.x(), off.y());
        const qreal fine = event->modifiers() & Qt::ShiftModifier ? 0.25 : 1.0;
        d->setSize(d->sizeAtPress * std::exp((reach - d->reachAtPress) * fine / 60.0));
        update();
        return;
    }
    const Part part = d->partAt(event->localPos());
    if (part == d->hover) return;
    d->hover = part;
    if (part.kind == Kind::Brush) {
        QToolTip::showText(event->globalPos(), d->brushNames.value(part.index), this);
    } else if (part.kind == Kind::Button) {
        QToolTip::showText(event->globalPos(), d->buttons[part.index].name, this);
    } else {
        QToolTip::hideText();
    }
    update();
}

void KisStudioCanvasRing::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) return;
    const Part part = d->partAt(event->localPos());
    const Part pressed = d->pressed;
    d->pressed = {};
    if (d->sizing) {
        d->sizing = false;
        update();
        return;
    }
    if (part != pressed) {
        update();
        return;
    }
    choose(int(part.kind), part.index);
}

void KisStudioCanvasRing::choose(int kind, int index)
{
    switch (Kind(kind)) {
    case Kind::Brush:
        if (d->favorites && index < d->brushImages.size()) d->favorites->slotChangeActivePaintop(index);
        break;
    case Kind::Color:
        if (d->resources() && index < d->recent.size()) d->resources()->setFGColor(d->recent[index]);
        break;
    case Kind::Button:
        // undo and redo keep it open, so a few steps back are a few clicks
        if (index < d->buttons.size()) d->buttons[index].act(d->view);
        update();
        return;
    default:
        update();
        return;
    }
    dismiss();
    Q_EMIT finished();
}

void KisStudioCanvasRing::pickLayerHere()
{
    KisCanvas2 *canvas = d->view ? d->view->canvasBase() : nullptr;
    KisImageSP image = d->view ? d->view->image().toStrongRef() : KisImageSP();
    if (!canvas || !image || !d->view->nodeManager()) return;
    const QPoint pixel = canvas->coordinatesConverter()->widgetToImage(QPointF(d->openedAt)).toPoint();
    KisNodeList found;
    layersWithPaintAt(image->root(), pixel, found);
    if (found.isEmpty()) return;
    // again picks the next one down
    const int now = found.indexOf(d->view->nodeManager()->activeNode());
    KisNodeSP pick = found[(now + 1) % found.size()];
    d->view->nodeManager()->slotNonUiActivatedNode(pick);
    QToolTip::showText(mapToGlobal(d->buttonRect(3).topLeft().toPoint()), pick->name(), this);
}

void KisStudioCanvasRing::hoverAt(const QPoint &global)
{
    const Part part = d->partAt(mapFromGlobal(global));
    if (part == d->hover) return;
    d->hover = part;
    update();
}

void KisStudioCanvasRing::releaseAt(const QPoint &global)
{
    const QPointF local = mapFromGlobal(global);
    Part part = d->partAt(local);
    const QPointF off = local - d->middle();
    if (part.kind == Kind::None && !d->brushImages.isEmpty() && std::hypot(off.x(), off.y()) > slotReach - slotRadius) {
        // flung past the brushes: the one in that direction
        const qreal angle = std::atan2(off.y(), off.x()) + M_PI / 2;
        const int count = d->brushImages.size();
        part = {Kind::Brush, int(std::lround(angle / (2 * M_PI) * count) % count + count) % count};
    }
    if (part.kind == Kind::None || part.kind == Kind::Middle) {
        dismiss();
        Q_EMIT finished();
        return;
    }
    choose(int(part.kind), part.index);
    if (part.kind == Kind::Button) {
        dismiss();
        Q_EMIT finished();
    }
}

void KisStudioCanvasRing::leaveEvent(QEvent *)
{
    if (d->hover.kind == Kind::None) return;
    d->hover = {};
    QToolTip::hideText();
    update();
}

void KisStudioCanvasRing::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        dismiss();
        Q_EMIT finished();
        return;
    }
    QWidget::keyPressEvent(event);
}

void KisStudioCanvasRing::wheelEvent(QWheelEvent *event)
{
    // the wheel over it sizes the brush, a notch a tenth
    if (!d->resources()) return;
    const qreal notches = event->angleDelta().y() / 120.0;
    d->setSize(d->resources()->size() * std::pow(1.1, notches));
    event->accept();
    update();
}
