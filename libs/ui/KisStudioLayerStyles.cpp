/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioLayerStyles.h"

#include <QAction>
#include <QCursor>
#include <QPainter>
#include <QLinearGradient>
#include <QPainterPath>
#include <QRadialGradient>
#include <QPointer>
#include <QTimer>
#include <QToolButton>
#include <QUuid>
#include <QVBoxLayout>

#include <KisGlobalResourcesInterface.h>
#include <KisModernStyle.h>
#include <KisViewManager.h>
#include <KoCanvasResourceProvider.h>
#include <KoColorSpaceRegistry.h>
#include <canvas/kis_canvas2.h>
#include <commands_new/kis_set_layer_style_command.h>
#include <kis_action.h>
#include <kis_action_manager.h>
#include <kis_icon_utils.h>
#include <kis_post_execution_undo_adapter.h>
#include <kis_canvas_resource_provider.h>
#include <kis_image.h>
#include <kis_layer.h>
#include <kis_paint_device.h>
#include <kis_paint_layer.h>
#include <kis_psd_layer_style.h>
#include <klocalizedstring.h>
#include <psd.h>

#include "KisEffectPanels.h"
#include "KisStudioLayout.h"
#include "widgets/KisStudioChips.h"
#include "widgets/KisStudioColorField.h"
#include "widgets/KisStudioPopup.h"
#include "widgets/KisStudioValueRow.h"

namespace
{
/// Set while More… hands the layer to Krita's own dialog
bool classic = false;

struct Kind {
    QString name;
    std::function<psd_layer_effects_shadow_base *(KisPSDLayerStyle *)> of;
    /// Shadows are cast some way off; the rest sit on the layer's edge
    bool distance;
    /// Lit from one side: shadows and the bevel share one light
    bool angle;
};

QVector<Kind> kinds()
{
    return {
        {i18nc("layer style", "Shadow"), [](KisPSDLayerStyle *s) -> psd_layer_effects_shadow_base * { return s->dropShadow(); }, true, true},
        {i18nc("layer style", "Glow"), [](KisPSDLayerStyle *s) -> psd_layer_effects_shadow_base * { return s->outerGlow(); }, false, false},
        {i18nc("layer style", "Outline"), [](KisPSDLayerStyle *s) -> psd_layer_effects_shadow_base * { return s->stroke(); }, false, false},
        {i18nc("layer style", "Inner shadow"), [](KisPSDLayerStyle *s) -> psd_layer_effects_shadow_base * { return s->innerShadow(); }, true, true},
        {i18nc("layer style", "Inner glow"), [](KisPSDLayerStyle *s) -> psd_layer_effects_shadow_base * { return s->innerGlow(); }, false, false},
        {i18nc("layer style", "Bevel"), [](KisPSDLayerStyle *s) -> psd_layer_effects_shadow_base * { return s->bevelAndEmboss(); }, false, true},
    };
}

constexpr QSize tileSize(72, 56);
const QString effectPrefix = QStringLiteral("style_");

/// The style a layer without any starts from
KisPSDLayerStyleSP firstStyle(KoCanvasResourcesInterfaceSP resources)
{
    return toQShared(new KisPSDLayerStyle(QString(), KisGlobalResourcesInterface::instance()))
        ->cloneWithResourcesSnapshot(KisGlobalResourcesInterface::instance(), resources);
}

/// The layer, small, with only \p kind of \p style on it, sized to show at that size, on light paper
QImage picture(const QImage &content, KisPSDLayerStyleSP style, int kind, bool on)
{
    const QSize tileSize = content.size();
    const KoColorSpace *space = KoColorSpaceRegistry::instance()->rgb8();
    KisImageSP image = new KisImage(nullptr, tileSize.width(), tileSize.height(), space, QStringLiteral("style picture"));
    KisPaintDeviceSP device = new KisPaintDevice(space);
    device->convertFromQImage(content, nullptr);
    KisPaintLayerSP layer = new KisPaintLayer(image, QStringLiteral("layer"), OPACITY_OPAQUE_U8, device);
    image->addNode(layer, image->root());
    KisPSDLayerStyleSP shown = style->clone().dynamicCast<KisPSDLayerStyle>();
    const QVector<Kind> all = kinds();
    for (int i = 0; i < all.size(); i++) all[i].of(shown.data())->setEffectEnabled(i == kind);
    psd_layer_effects_shadow_base *effect = all[kind].of(shown.data());
    effect->setSize(4);
    if (all[kind].distance) effect->setDistance(3);
    shown->setEnabled(true);
    layer->setLayerStyle(shown);
    image->initialRefreshGraph();
    image->waitForDone();
    QImage made(tileSize, QImage::Format_ARGB32_Premultiplied);
    made.fill(QColor(232, 232, 232));
    QPainter painter(&made);
    painter.drawImage(0, 0, image->projection()->convertToQImage(nullptr, 0, 0, tileSize.width(), tileSize.height()));
    if (!on) {
        // a style that is off shows faded
        painter.fillRect(made.rect(), QColor(232, 232, 232, 150));
    }
    return made;
}

/// What the tiles show the styles on: the layer's own paint, or a rounded shape where it has none
QImage contentOf(KisLayerSP layer, const QSize &tileSize)
{
    QImage content(tileSize, QImage::Format_ARGB32);
    content.fill(Qt::transparent);
    QPainter painter(&content);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRect room = QRect(QPoint(0, 0), tileSize).adjusted(14, 12, -14, -12);
    KisPaintDeviceSP paint = layer->paintDevice();
    QImage small;
    if (paint && !paint->exactBounds().isEmpty()) {
        small = paint->createThumbnail(room.width(), room.height(), Qt::KeepAspectRatio, KisThumbnailBoundsMode::Coarse);
    }
    // thin lines this small show no style: then a shape stands in for the layer
    int covered = 0;
    for (int y = 0; y < small.height(); y++) {
        for (int x = 0; x < small.width(); x++) covered += qAlpha(small.pixel(x, y)) > 128;
    }
    if (covered > small.width() * small.height() / 6) {
        painter.drawImage(room.center() - QPoint(small.width() / 2, small.height() / 2), small);
    } else {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(120, 160, 220));
        painter.drawPath(KisModernStyle::squircle(room, KisModernStyle::tileRadius));
    }
    return content;
}

/// A style's picture: pressed it turns on or is chosen; a ring marks the one being changed; a right click turns it off
class StylesPopup : public KisStudioPopup
{
public:
    StylesPopup(KisViewManager *viewManager, KisLayerSP layer, QWidget *parent)
        : KisStudioPopup(parent)
        , m_view(viewManager)
        , m_layer(layer)
        , m_resources(viewManager->canvasBase()->resourceManager()->canvasResourcesInterface())
    {
        setAttribute(Qt::WA_DeleteOnClose);
        if (layer->layerStyle()) {
            m_before = layer->layerStyle()->clone().dynamicCast<KisPSDLayerStyle>();
        } else {
            m_before = firstStyle(m_resources);
        }
        m_style = m_before->clone().dynamicCast<KisPSDLayerStyle>();
        if (!layer->layerStyle()) {
            // a first style starts small: Photoshop's sizes (21 px) swamp most drawings
            for (const Kind &kind : kinds()) {
                kind.of(m_style.data())->setSize(5);
                kind.of(m_style.data())->setDistance(3);
            }
        }
        // a new style of its own: the same one would be taken for the old one when saved
        m_style->setUuid(QUuid::createUuid());
        m_content = contentOf(layer, tileSize);

        auto *layout = new QVBoxLayout(this);
        fitLayout(layout, KisModernStyle::space2);
        layout->setSpacing(KisModernStyle::space2);
        // one row of tiles, as an effect's parts: a click turns a style on and chooses it, a click on the chosen one turns it off
        m_tiles = new KisStudioChips(this);
        m_tiles->setTileColumns(kinds().size(), tileSize.height() + fontMetrics().height() + 12);
        // as wide as an effect's part tiles, so the names fit
        m_tiles->setMinimumWidth(kinds().size() * (tileSize.width() + KisModernStyle::space1));
        m_pictures.resize(kinds().size());
        connect(m_tiles, &KisStudioChips::clicked, this, [this](int i) {
            if (i >= 0 && i < kinds().size()) pressTile(i);
        });
        connect(m_tiles, &KisStudioChips::rightClicked, this, [this](int i) {
            if (i >= 0 && i < kinds().size()) turnOff(i);
        });
        layout->addWidget(m_tiles);

        const KisStudioValueRow::Range pixels {0, 250, 1, i18nc("pixels", " px"), true};
        m_size = new KisStudioValueRow(i18nc("layer style", "Size"), this);
        m_size->setRange(pixels);
        m_distance = new KisStudioValueRow(i18nc("layer style, how far a shadow falls", "Distance"), this);
        m_distance->setRange(pixels);
        m_angle = new KisStudioValueRow(i18nc("layer style, where the light comes from", "Angle"), this);
        m_angle->setRange({-180, 180, 0, QStringLiteral("°"), false, true});
        m_opacity = new KisStudioValueRow(i18nc("layer style", "Opacity"), this);
        m_opacity->setRange({0, 100, 0, QStringLiteral("%")});
        for (KisStudioValueRow *row : {m_size, m_distance, m_angle, m_opacity}) {
            connect(row, &KisStudioValueRow::valueChanged, this, [this](qreal) { fromRows(); });
            layout->addWidget(row);
        }
        auto *bottom = new QHBoxLayout();
        m_color = new KisStudioColorField(this);
        m_color->setToolTip(i18nc("@info:tooltip a layer style's color", "Middle-click: the paint color"));
        connect(m_color, &KisStudioColorField::colorChanged, this, [this](const QColor &color) {
            psd_layer_effects_shadow_base *effect = current();
            if (!effect || m_updating) return;
            KoColor chosen(color, effect->color().colorSpace());
            effect->setColor(chosen);
            if (!effect->effectEnabled()) effect->setEffectEnabled(true);
            showValues();
            changed();
        });
        bottom->addWidget(m_color);
        bottom->addStretch(1);
        auto *more = new QToolButton(this);
        more->setAutoRaise(true);
        more->setIcon(KisIconUtils::loadIcon(QStringLiteral("studio_more")));
        more->setToolTip(i18nc("@info:tooltip every layer style setting, in Krita's dialog", "Every setting"));
        connect(more, &QToolButton::clicked, this, [this]() {
            QPointer<KisViewManager> view = m_view;
            close();
            QTimer::singleShot(0, [view]() {
                if (!view || !view->actionManager()->actionByName(QStringLiteral("layer_style"))) return;
                classic = true;
                view->actionManager()->actionByName(QStringLiteral("layer_style"))->trigger();
                classic = false;
            });
        });
        bottom->addWidget(more);
        layout->addLayout(bottom);

        m_render.setSingleShot(true);
        m_render.setInterval(60);
        connect(&m_render, &QTimer::timeout, this, [this]() { paintTiles(); });
        const QVector<Kind> all = kinds();
        for (int i = 0; i < all.size(); i++) {
            if (all[i].of(m_style.data())->effectEnabled()) {
                m_kind = i;
                break;
            }
        }
        paintTiles();
        showValues();
    }

    ~StylesPopup() override
    {
        // the changes made here, one step to undo
        if (!m_layer || !m_changed) return;
        KisImageSP image = m_layer->image();
        if (!image) return;
        KisPSDLayerStyleSP after = m_style->cloneWithResourcesSnapshot(KisGlobalResourcesInterface::instance(), m_resources);
        image->postExecutionUndoAdapter()->addCommand(toQShared(new KisSetLayerStyleCommand(m_layer, m_before, after)));
    }

    /// Chooses \p kind, turning it on
    void choose(int kind)
    {
        if (kind < 0 || kind >= kinds().size()) return;
        if (kinds()[kind].of(m_style.data())->effectEnabled() && m_style->isEnabled()) {
            m_kind = kind;
            showValues();
        } else {
            pressTile(kind);
        }
    }

private:
    psd_layer_effects_shadow_base *current() const
    {
        return m_kind >= 0 ? kinds()[m_kind].of(m_style.data()) : nullptr;
    }

    void turnOff(int kind)
    {
        psd_layer_effects_shadow_base *effect = kinds()[kind].of(m_style.data());
        if (!effect->effectEnabled()) return;
        effect->setEffectEnabled(false);
        m_kind = kind;
        showValues();
        changed();
    }

    void pressTile(int kind)
    {
        psd_layer_effects_shadow_base *effect = kinds()[kind].of(m_style.data());
        const bool off = effect->effectEnabled() && kind == m_kind;
        const bool turnedOn = !off && !effect->effectEnabled();
        effect->setEffectEnabled(!off);
        if (!off && kind == 2 && !m_outlineColored && m_view) {
            // an outline is drawn in the color at hand
            effect->setColor(m_view->canvasResourceProvider()->fgColor());
            m_outlineColored = true;
        }
        if (turnedOn && kind == 5) {
            // a soft bevel lit from the shadows' side: a gentle rounding, not chiselled plastic
            auto *bevel = m_style->bevelAndEmboss();
            bevel->setTechnique(psd_technique_softer);
            bevel->setSoften(qMax<qreal>(1, bevel->size() / 2.0));
            bevel->setDepth(70);
            bevel->setAltitude(40);
            bevel->setHighlightOpacity(45);
            bevel->setShadowOpacity(35);
        }
        m_kind = kind;
        m_style->setEnabled(true);
        showValues();
        changed();
    }

    void showValues()
    {
        const QVector<Kind> all = kinds();
        showTiles();
        psd_layer_effects_shadow_base *effect = current();
        for (KisStudioValueRow *row : {m_size, m_distance, m_angle, m_opacity}) row->setVisible(effect);
        m_color->setVisible(effect);
        if (!effect) return;
        m_updating = true;
        m_size->setValue(effect->size());
        m_distance->setVisible(all[m_kind].distance);
        m_distance->setValue(effect->distance());
        m_angle->setVisible(all[m_kind].angle);
        m_angle->setValue(effect->angle());
        m_opacity->setValue(effect->opacity());
        for (KisStudioValueRow *row : {m_size, m_distance, m_angle, m_opacity}) row->setInactive(!effect->effectEnabled());
        m_color->setColor(effect->color().toQColor());
        m_updating = false;
        m_render.start();
        adjustSize();
    }

    void fromRows()
    {
        psd_layer_effects_shadow_base *effect = current();
        if (m_updating || !effect) return;
        effect->setSize(m_size->value());
        effect->setDistance(m_distance->value());
        effect->setOpacity(qRound(m_opacity->value()));
        if (kinds()[m_kind].angle && qRound(m_angle->value()) != effect->angle()) {
            // one light: the shadows and the bevel that follow it turn together
            for (const Kind &kind : kinds()) {
                psd_layer_effects_shadow_base *lit = kind.of(m_style.data());
                if (kind.angle && (lit == effect || lit->useGlobalLight())) lit->setAngle(qRound(m_angle->value()));
            }
        }
        if (m_kind == 5) m_style->bevelAndEmboss()->setSoften(qMax<qreal>(1, effect->size() / 2.0));
        if (!effect->effectEnabled()) {
            effect->setEffectEnabled(true);
            showValues();
        }
        changed();
    }

    void changed()
    {
        m_changed = true;
        if (m_layer) {
            KisSetLayerStyleCommand::updateLayerStyle(m_layer, m_style->cloneWithResourcesSnapshot(KisGlobalResourcesInterface::instance(), m_resources));
        }
        m_render.start();
    }

    void paintTiles()
    {
        const QVector<Kind> all = kinds();
        for (int i = 0; i < all.size(); i++) {
            m_pictures[i] = picture(m_content, m_style, i, all[i].of(m_style.data())->effectEnabled());
        }
        showTiles();
    }

    void showTiles()
    {
        const QVector<Kind> all = kinds();
        QVector<KisStudioChips::Chip> chips;
        for (int i = 0; i < all.size(); i++) {
            KisStudioChips::Chip chip;
            chip.text = all[i].name;
            chip.on = all[i].of(m_style.data())->effectEnabled();
            chip.picture = KisEffectPanels::tilePicture(m_pictures.value(i));
            chip.pictureKey = m_pictures.value(i).cacheKey();
            chips << chip;
        }
        m_tiles->setChips(chips);
        m_tiles->setCurrent(m_kind);
    }

    QPointer<KisViewManager> m_view;
    KisLayerSP m_layer;
    KoCanvasResourcesInterfaceSP m_resources;
    KisPSDLayerStyleSP m_before;
    KisPSDLayerStyleSP m_style;
    QImage m_content;
    KisStudioChips *m_tiles {nullptr};
    QVector<QImage> m_pictures;
    KisStudioValueRow *m_size {nullptr};
    KisStudioValueRow *m_distance {nullptr};
    KisStudioValueRow *m_angle {nullptr};
    KisStudioValueRow *m_opacity {nullptr};
    KisStudioColorField *m_color {nullptr};
    QTimer m_render;
    int m_kind {-1};
    bool m_updating {false};
    bool m_changed {false};
    bool m_outlineColored {false};
};
} // namespace

bool KisStudioLayerStyles::open(KisViewManager *viewManager, KisLayerSP layer, int kind, const QPoint &at)
{
    if (classic || !viewManager || !layer || !KisStudioLayout::isEnabledInConfig() || !viewManager->canvasBase()) return false;
    auto *popup = new StylesPopup(viewManager, layer, viewManager->mainWindowAsQWidget());
    popup->choose(kind);
    popup->adjustSize();
    popup->popupAt(at.isNull() ? QCursor::pos() : at);
    return true;
}

QVector<int> KisStudioLayerStyles::shownOn(KisLayerSP layer)
{
    QVector<int> shown;
    KisPSDLayerStyleSP style = layer ? layer->layerStyle() : KisPSDLayerStyleSP();
    if (!style || !style->isEnabled()) return shown;
    const QVector<Kind> all = kinds();
    for (int i = 0; i < all.size(); i++) {
        if (all[i].of(style.data())->effectEnabled()) shown << i;
    }
    return shown;
}

int KisStudioLayerStyles::kindOf(const QString &effectId)
{
    return effectId.startsWith(effectPrefix) ? effectId.mid(effectPrefix.size()).toInt() : -1;
}

QStringList KisStudioLayerStyles::effectIds()
{
    // the inner ones stand beside these where they open
    QStringList ids;
    for (int kind : {2, 0, 1, 5}) ids << effectPrefix + QString::number(kind);
    return ids;
}

QImage KisStudioLayerStyles::preview(KisLayerSP layer, int kind, const QSize &size)
{
    if (!layer || size.isEmpty() || kind < 0 || kind >= kinds().size()) return QImage();
    KisPSDLayerStyleSP style = layer->layerStyle() ? layer->layerStyle() : firstStyle(KoCanvasResourcesInterfaceSP());
    return picture(contentOf(layer, size), style, kind, true);
}

int KisStudioLayerStyles::kindCount()
{
    return kinds().size();
}

QString KisStudioLayerStyles::nameOf(int kind)
{
    const QVector<Kind> all = kinds();
    return kind >= 0 && kind < all.size() ? all[kind].name : QString();
}

void KisStudioLayerStyles::paintMark(QPainter *painter, const QRectF &rect, int kind, const QColor &ink)
{
    // a small square of paint with the style on it
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    const qreal side = qMin(rect.width(), rect.height());
    const QRectF box = QRectF(rect.center() - QPointF(side, side) * 0.32, QSizeF(side, side) * 0.64);
    const qreal radius = side * 0.16;
    QColor faint = ink;
    faint.setAlphaF(ink.alphaF() * 0.35);
    QColor solid = ink;
    solid.setAlphaF(ink.alphaF() * 0.85);
    const QPainterPath shape = KisModernStyle::squircle(box, radius);
    switch (kind) {
    case 0: // shadow: cast down and right
        painter->fillPath(KisModernStyle::squircle(box.translated(side * 0.14, side * 0.14), radius), faint);
        painter->fillPath(shape, solid);
        break;
    case 1: { // glow: a halo around
        QRadialGradient halo(box.center(), side * 0.5);
        halo.setColorAt(0.55, faint);
        QColor none = ink;
        none.setAlpha(0);
        halo.setColorAt(1.0, none);
        painter->fillRect(rect, halo);
        painter->fillPath(KisModernStyle::squircle(box.adjusted(side * 0.06, side * 0.06, -side * 0.06, -side * 0.06), radius), solid);
        break;
    }
    case 2: // outline: a ring
        painter->setPen(QPen(solid, qMax(1.2, side * 0.1)));
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(shape);
        break;
    case 3: { // inner shadow: darker inside the top left edges
        painter->fillPath(shape, faint);
        painter->setClipPath(shape);
        painter->fillPath(KisModernStyle::squircle(box.translated(side * 0.12, side * 0.12), radius), solid);
        break;
    }
    case 4: { // inner glow: light along the edges inside
        QRadialGradient inside(box.center(), side * 0.42);
        QColor none = ink;
        none.setAlpha(0);
        inside.setColorAt(0.3, none);
        inside.setColorAt(1.0, solid);
        painter->fillPath(shape, inside);
        painter->setPen(QPen(faint, 1));
        painter->drawPath(shape);
        break;
    }
    default: { // bevel: lit from the top left
        QLinearGradient lit(box.topLeft(), box.bottomRight());
        lit.setColorAt(0.0, faint);
        lit.setColorAt(0.49, faint);
        lit.setColorAt(0.51, solid);
        lit.setColorAt(1.0, solid);
        painter->fillPath(shape, lit);
        break;
    }
    }
    painter->restore();
}
