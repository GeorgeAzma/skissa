/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioPaint.h"

#include <QFileDialog>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScrollArea>
#include <QToolTip>
#include <QVBoxLayout>
#include <QtMath>

#include <KisModernStyle.h>
#include <KisResourceModel.h>
#include <KisResourceTypes.h>
#include <KisResourceUserOperations.h>
#include <KoAbstractGradient.h>
#include <KoCanvasResourceProvider.h>
#include <KoCanvasResourcesIds.h>
#include <KoPattern.h>
#include <brushengine/kis_paintop_preset.h>
#include <brushengine/kis_paintop_settings.h>
#include <klocalizedstring.h>

#include "KisPatternTint.h"
#include "KisStudioGradientDrag.h"
#include "KisStudioPatternDrag.h"
#include "kis_canvas_resource_provider.h"
#include "widgets/KisStudioChips.h"
#include "widgets/KisStudioPopup.h"

namespace
{
const QString sourceKey = QStringLiteral("ColorSource/Type");
constexpr int popupWidth = 260;
constexpr int popupHeight = 260;
}

KisStudioPaint::Kind KisStudioPaint::kind(const KoCanvasResourceProvider *resources)
{
    return resources ? Kind(qBound(0, resources->resource(resourceKey).toInt(), int(Gradient))) : Color;
}

void KisStudioPaint::setKind(KoCanvasResourceProvider *resources, Kind kind)
{
    if (resources) resources->setResource(resourceKey, int(kind));
}

void KisStudioPaint::use(KisCanvasResourceProvider *provider, KoResourceSP resource)
{
    if (!provider || !resource) return;
    if (KoPatternSP pattern = resource.dynamicCast<KoPattern>()) {
        provider->slotPatternActivated(pattern);
        setKind(provider->resourceManager(), Pattern);
    } else if (KoAbstractGradientSP gradient = resource.dynamicCast<KoAbstractGradient>()) {
        provider->slotGradientActivated(gradient);
        setKind(provider->resourceManager(), Gradient);
    }
}

KoResourceSP KisStudioPaint::current(const KoCanvasResourceProvider *resources)
{
    switch (kind(resources)) {
    case Pattern: return resources->resource(KoCanvasResource::CurrentPattern).value<KoPatternSP>();
    case Gradient: return resources->resource(KoCanvasResource::CurrentGradient).value<KoAbstractGradientSP>();
    case Color: break;
    }
    return KoResourceSP();
}

bool KisStudioPaint::takenBy(KisPaintOpPresetSP preset)
{
    return preset && preset->settings() && preset->paintOp().id() == QLatin1String("paintbrush")
        && preset->settings()->getString(sourceKey, QStringLiteral("plain")) == QLatin1String("plain");
}

bool KisStudioPaint::applyTo(KisPaintOpPresetSP preset, Kind kind)
{
    if (kind == Color || !takenBy(preset)) return false;
    preset->settings()->setProperty(sourceKey, kind == Pattern ? QStringLiteral("pattern") : QStringLiteral("gradient"));
    // through the gradient by pressure, unless the brush says by what
    if (kind == Gradient && !preset->settings()->getBool(QStringLiteral("PressureMix"), false)) {
        preset->settings()->setProperty(QStringLiteral("PressureMix"), true);
        preset->settings()->setProperty(QStringLiteral("MixSensor"), QStringLiteral("<!DOCTYPE params><params id=\"pressure\"/>"));
        preset->settings()->setProperty(QStringLiteral("MixUseCurve"), true);
        preset->settings()->setProperty(QStringLiteral("MixValue"), 1.0);
    }
    return true;
}

void KisStudioPaint::paint(QPainter &painter, const QPainterPath &shape, KoResourceSP resource)
{
    const QRectF rect = shape.boundingRect();
    painter.save();
    painter.setClipPath(shape, Qt::IntersectClip);
    if (KoPatternSP pattern = resource.dynamicCast<KoPattern>()) {
        // a piece at the size it fills: a whole texture shrunk to a swatch is a flat gray
        QImage piece = pattern->pattern();
        const qreal ratio = painter.device()->devicePixelRatioF();
        piece.setDevicePixelRatio(ratio);
        painter.translate(rect.topLeft());
        painter.fillRect(QRectF(QPointF(), rect.size()), QBrush(piece));
    } else if (KoAbstractGradientSP gradient = resource.dynamicCast<KoAbstractGradient>()) {
        painter.drawImage(rect, gradient->generatePreview(qMax(2, qCeil(rect.width())), 1));
    }
    painter.restore();
}

void KisStudioPaint::startDrag(QWidget *source, KoResourceSP resource)
{
    if (KoPatternSP pattern = resource.dynamicCast<KoPattern>()) KisStudioPatternDrag::start(source, pattern);
    else if (KoAbstractGradientSP gradient = resource.dynamicCast<KoAbstractGradient>()) KisStudioGradientDrag::start(source, gradient);
}

class KisStudioPaintGrid::Swatches : public QWidget
{
public:
    explicit Swatches(KisStudioPaintGrid *grid)
        : QWidget(grid)
        , m_grid(grid)
    {
        setMouseTracking(true);
    }

    void load(KisStudioPaint::Kind kind)
    {
        m_wide = kind == KisStudioPaint::Gradient;
        m_model.reset(new KisResourceModel(m_wide ? ResourceType::Gradients : ResourceType::Patterns));
        m_pictures.clear();
        connect(m_model.data(), &QAbstractItemModel::modelReset, this, [this]() { changed(); });
        connect(m_model.data(), &QAbstractItemModel::rowsInserted, this, [this]() { changed(); });
        connect(m_model.data(), &QAbstractItemModel::rowsRemoved, this, [this]() { changed(); });
        changed();
    }

    void setCurrent(const QString &name)
    {
        m_current = name;
        update();
    }

    int heightFor(int width) const
    {
        const int across = this->across(width);
        const int count = m_model ? m_model->rowCount() : 0;
        return (count + across - 1) / across * tall(width);
    }

protected:
    void resizeEvent(QResizeEvent *) override { setFixedHeight(qMax(1, heightFor(width()))); }

    void paintEvent(QPaintEvent *event) override
    {
        if (!m_model) return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QColor ink = palette().color(QPalette::WindowText);
        for (int i = 0; i < m_model->rowCount(); i++) {
            const QRectF place = placeOf(i);
            if (!place.intersects(event->rect())) continue;
            const QPainterPath shape = KisModernStyle::squircle(place, KisModernStyle::cornerRadius);
            painter.save();
            painter.setClipPath(shape);
            const QImage &picture = pictureOf(i);
            if (m_wide) {
                painter.drawImage(place, picture);
            } else if (!picture.isNull()) {
                // the middle of it, filling the square
                const int side = qMin(picture.width(), picture.height());
                painter.drawImage(place, picture, QRect((picture.width() - side) / 2, (picture.height() - side) / 2, side, side));
            }
            painter.restore();
            const bool current = nameOf(i) == m_current;
            QColor edge = ink;
            edge.setAlphaF(current ? 0.9 : i == m_hover ? 0.5 : 0.15);
            painter.setPen(QPen(edge, current ? 2 : 1));
            painter.setBrush(Qt::NoBrush);
            painter.drawPath(shape);
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        m_press = event->button() == Qt::LeftButton ? at(event->pos()) : -1;
        m_pressAt = event->pos();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int hover = at(event->pos());
        if (hover != m_hover) {
            m_hover = hover;
            update();
        }
        if (m_press < 0 || (event->pos() - m_pressAt).manhattanLength() < KisModernStyle::dragDistance(event)) return;
        const KoResourceSP resource = resourceOf(m_press);
        m_press = -1;
        KisStudioPaint::startDrag(this, resource);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const int pressed = m_press;
        m_press = -1;
        if (pressed < 0 || at(event->pos()) != pressed) return;
        if (KoResourceSP resource = resourceOf(pressed)) Q_EMIT m_grid->picked(resource);
    }

    void leaveEvent(QEvent *) override
    {
        m_hover = -1;
        update();
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            const int index = at(static_cast<QHelpEvent *>(event)->pos());
            if (index < 0) QToolTip::hideText();
            else QToolTip::showText(static_cast<QHelpEvent *>(event)->globalPos(), nameOf(index), this);
            return true;
        }
        return QWidget::event(event);
    }

private:
    static constexpr int gap = KisModernStyle::space1;

    void changed()
    {
        m_pictures.clear();
        setFixedHeight(qMax(1, heightFor(width())));
        update();
    }

    int across(int width) const { return qMax(1, width / (m_wide ? 110 : 44)); }

    int tall(int width) const { return m_wide ? 24 + gap : (width + gap) / across(width); }

    QRectF placeOf(int index) const
    {
        const int columns = across(width());
        const qreal step = qreal(width() + gap) / columns;
        return QRectF(index % columns * step, index / columns * tall(width()), step - gap, tall(width()) - gap).adjusted(1, 1, -1, -1);
    }

    int at(const QPoint &pos) const
    {
        for (int i = 0; m_model && i < m_model->rowCount(); i++) {
            if (placeOf(i).contains(pos)) return i;
        }
        return -1;
    }

    QString nameOf(int index) const { return m_model->data(m_model->index(index, 0), Qt::UserRole + KisAbstractResourceModel::Name).toString(); }

    KoResourceSP resourceOf(int index) const { return m_model ? m_model->resourceForIndex(m_model->index(index, 0)) : KoResourceSP(); }

    const QImage &pictureOf(int index)
    {
        auto found = m_pictures.find(index);
        if (found == m_pictures.end()) {
            QImage picture = m_model->data(m_model->index(index, 0), Qt::UserRole + KisAbstractResourceModel::Thumbnail).value<QImage>();
            // a gradient's thumbnail is a square of it: one row of it is all there is to see
            if (m_wide && !picture.isNull()) picture = picture.copy(0, picture.height() / 2, picture.width(), 1);
            found = m_pictures.insert(index, picture);
        }
        return *found;
    }

    KisStudioPaintGrid *m_grid;
    QScopedPointer<KisResourceModel> m_model;
    QHash<int, QImage> m_pictures;
    QString m_current;
    bool m_wide {false};
    int m_hover {-1};
    int m_press {-1};
    QPoint m_pressAt;
};

KisStudioPaintGrid::KisStudioPaintGrid(QWidget *parent)
    : QWidget(parent)
    , m_scroll(new QScrollArea(this))
    , m_swatches(new Swatches(this))
    , m_actions(new KisStudioChips(this))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(KisModernStyle::space1);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setWidgetResizable(true);
    m_scroll->viewport()->setAutoFillBackground(false);
    m_scroll->setWidget(m_swatches);
    m_swatches->setAutoFillBackground(false);
    m_scroll->setMinimumHeight(60);
    layout->addWidget(m_scroll, 1);
    layout->addWidget(m_actions);
    connect(m_actions, &KisStudioChips::clicked, this, [this](int index) {
        if (m_kind == KisStudioPaint::Pattern && index == 0) {
            KisPatternTint::setOn(!KisPatternTint::isOn());
            refreshActions();
            return;
        }
        const bool patterns = m_kind == KisStudioPaint::Pattern;
        const QStringList files = QFileDialog::getOpenFileNames(window(), QString(), QString(),
                                                                patterns ? i18nc("a file kind", "Patterns") + QStringLiteral(" (*.pat *.png *.jpg *.jpeg *.tif *.tiff *.bmp)")
                                                                         : i18nc("a file kind", "Gradients") + QStringLiteral(" (*.ggr *.svg *.kgr)"));
        for (const QString &file : files) {
            KisResourceUserOperations::importResourceFileWithUserInput(this, QString(), patterns ? ResourceType::Patterns : ResourceType::Gradients, file);
        }
    });
}

KisStudioPaintGrid::~KisStudioPaintGrid()
{
}

void KisStudioPaintGrid::show(KisStudioPaint::Kind kind)
{
    if (kind != m_kind && kind != KisStudioPaint::Color) {
        m_kind = kind;
        m_swatches->load(kind);
        m_scroll->ensureVisible(0, 0);
    }
    refreshActions();
    setVisible(kind != KisStudioPaint::Color);
}

void KisStudioPaintGrid::refreshActions()
{
    QVector<KisStudioChips::Chip> chips;
    if (m_kind == KisStudioPaint::Pattern) {
        KisStudioChips::Chip tint;
        tint.text = i18nc("a pattern painted in the current color", "Tint");
        tint.toolTip = i18nc("@info:tooltip", "Paint the pattern in the current color");
        tint.on = KisPatternTint::isOn();
        chips << tint;
    }
    KisStudioChips::Chip import;
    import.text = i18nc("@action:button patterns or gradients from files", "Import");
    chips << import;
    m_actions->setChips(chips);
}

void KisStudioPaintGrid::setCurrent(KoResourceSP resource)
{
    m_swatches->setCurrent(resource ? resource->name() : QString());
}

int KisStudioPaintGrid::fullHeight() const
{
    return m_swatches->heightFor(width()) + layout()->spacing() + m_actions->sizeHint().height();
}

void KisStudioPaint::openPicker(QWidget *anchor, KisCanvasResourceProvider *provider, const std::function<void(Kind)> &chosen)
{
    if (!anchor || !provider) return;
    QPointer<KisCanvasResourceProvider> resources = provider;
    auto *popup = new KisStudioPopup(anchor->window());
    popup->setObjectName(QStringLiteral("studioPaintPicker"));
    auto *layout = new QVBoxLayout(popup);
    layout->setSpacing(KisModernStyle::space2);
    popup->fitLayout(layout, KisModernStyle::space3);
    auto *kinds = new KisStudioChips(popup);
    kinds->setTabs(true);
    kinds->setFixedWidth(popupWidth);
    layout->addWidget(kinds);
    auto *grid = new KisStudioPaintGrid(popup);
    grid->setFixedSize(popupWidth, popupHeight);
    layout->addWidget(grid);

    const auto show = [kinds, grid, resources](Kind shown) {
        if (!resources) return;
        KisStudioChips::Chip color, pattern, gradient;
        color.text = i18nc("what is painted with", "Color");
        pattern.text = i18nc("what is painted with", "Pattern");
        gradient.text = i18nc("what is painted with", "Gradient");
        color.on = shown == Color;
        pattern.on = shown == Pattern;
        gradient.on = shown == Gradient;
        kinds->setChips({color, pattern, gradient});
        grid->show(shown);
        grid->setCurrent(shown == KisStudioPaint::kind(resources->resourceManager()) ? KisStudioPaint::current(resources->resourceManager()) : KoResourceSP());
    };
    const Kind now = KisStudioPaint::kind(provider->resourceManager());
    show(now);
    QObject::connect(kinds, &KisStudioChips::clicked, popup, [popup, resources, show, chosen, at = QPointer<QWidget>(anchor)](int index) {
        if (!resources) return;
        if (index != Color) {
            show(Kind(index));
            // it grows from the kinds alone to their pictures
            popup->adjustSize();
            if (at) popup->popupBeside(at, Qt::BottomEdge);
            return;
        }
        KisStudioPaint::setKind(resources->resourceManager(), Color);
        popup->close();
        if (chosen) chosen(Color);
    });
    QObject::connect(grid, &KisStudioPaintGrid::picked, popup, [popup, resources, chosen](KoResourceSP resource) {
        KisStudioPaint::use(resources, resource);
        popup->close();
        if (chosen && resources) chosen(KisStudioPaint::kind(resources->resourceManager()));
    });
    popup->popupBeside(anchor, Qt::BottomEdge);
}
