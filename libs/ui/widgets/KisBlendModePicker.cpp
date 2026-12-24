/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisBlendModePicker.h"

#include "KisColorMath.h"

#include <QCheckBox>
#include <QHash>
#include <QLayout>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <memory>

#include <KoColorSpace.h>
#include <KoColorSpaceRegistry.h>
#include <KoCompositeOp.h>
#include <KoCompositeOpRegistry.h>
#include <compositeops/KoCompositeOpGlow.h>
#include <compositeops/KoCompositeOpMix.h>
#include <compositeops/KoLinearBlend.h>
#include <KoColorModelStandardIds.h>
#include <KoColorProfile.h>
#include <KConfigGroup>
#include <KSharedConfig>
#include <klocalizedstring.h>

#include "kis_config.h"
#include "kis_group_layer.h"
#include "kis_image.h"
#include "kis_layer.h"
#include "kis_node.h"
#include "kis_paint_device.h"
#include <KisLanczos.h>

namespace {

using Group = KisStudioPicker::Group;

/// Earlier places of the user's list: their own order, then starred modes
const QString oldListKey = QStringLiteral("StudioBlendModes");
const QString oldFavoritesKey = QStringLiteral("StudioFavoriteBlendModes");

} // namespace

QStringList KisBlendModePicker::defaultModes()
{
    return {
        QStringLiteral("normal"),
        // shading, light and glows
        QStringLiteral("multiply"), QStringLiteral("screen"), QStringLiteral("overlay"), QStringLiteral("soft_light"),
        QStringLiteral("dodge"),
        // color over values, paint into paint
        QStringLiteral("color"), KoMixing::layerMode().id(),
        QStringLiteral("add"),
    };
}

namespace {

/// Blends \p source over \p backdrop using the real composite op \p id
QImage compositeWith(const QImage &backdrop, const QImage &source, qreal opacity, const QString &id)
{
    // Krita's 8-bit RGB is BGRA in memory, the same as ARGB32 on little endian
    QImage dst = backdrop.convertToFormat(QImage::Format_ARGB32);
    const QImage src = source.convertToFormat(QImage::Format_ARGB32);
    const KoColorSpace *cs = KoColorSpaceRegistry::instance()->rgb8();
    const KoCompositeOp *op = cs ? cs->compositeOp(id) : nullptr;
    if (op && op->id() == id && dst.size() == src.size()) {
        KoCompositeOp::ParameterInfo params;
        params.dstRowStart = dst.bits();
        params.dstRowStride = dst.bytesPerLine();
        params.srcRowStart = src.constBits();
        params.srcRowStride = src.bytesPerLine();
        params.rows = dst.height();
        params.cols = dst.width();
        // Dissolve at full opacity looks the same as Normal
        params.opacity = float(opacity) * (id == QLatin1String("dissolve") ? 0.5f : 1.0f);
        params.flow = 1.0f;
        params.channelFlags = QBitArray();
        op->composite(params);
    }
    return dst;
}

/// Background that shows where a picture is transparent
void paintCheckerboard(QPainter &painter, const QRect &rect, int cell, const QColor &dark)
{
    for (int y = rect.top(); y < rect.bottom(); y += cell) {
        for (int x = rect.left(); x < rect.right(); x += cell) {
            painter.fillRect(QRect(x, y, cell, cell) & rect,
                             ((x - rect.left() + y - rect.top()) / cell) % 2 ? QColor(150, 150, 150) : dark);
        }
    }
}

/**
 * A warm color blended over a gray ramp (top) and a hue ramp (bottom).
 * For the transparency modes the backdrop fades out to the right, since on
 * an opaque backdrop Behind would show nothing and Erase only a hole.
 */
QImage swatchFor(const QString &id)
{
    static QHash<QString, QImage> cache;
    auto it = cache.constFind(id);
    if (it != cache.constEnd()) {
        return *it;
    }

    const int w = 30;
    const int h = 20;
    const bool transparencyMode = id == QLatin1String("behind") || id == QLatin1String("erase")
                                  || id == QLatin1String("dissolve");
    QImage backdrop(w, h, QImage::Format_ARGB32);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const qreal t = qreal(x) / (w - 1);
            QColor c = y < h / 2 ? QColor::fromRgbF(0.08 + 0.86 * t, 0.08 + 0.86 * t, 0.08 + 0.86 * t)
                                 : QColor::fromHsvF(0.55 + 0.45 * t, 0.65, 0.85);
            if (transparencyMode) {
                c.setAlphaF(qBound(0.0, 1.4 - 1.6 * t, 1.0));
            }
            backdrop.setPixel(x, y, c.rgba());
        }
    }
    QImage source(w, h, QImage::Format_ARGB32);
    source.fill(QColor(200, 85, 61));

    QImage swatch(w, h, QImage::Format_ARGB32_Premultiplied);
    QPainter painter(&swatch);
    paintCheckerboard(painter, swatch.rect(), 5, QColor(105, 105, 105));
    painter.drawImage(0, 0, compositeWith(backdrop, source, 1.0, id));
    painter.end();

    cache.insert(id, swatch);
    return swatch;
}

/**
 * Backdrop used when there is nothing under the layer: dark to light from
 * left to right (Multiply shows on the light side, Screen on the dark),
 * cool to warm from top to bottom for the color modes, with perceptually
 * even (OKLab) lightness steps.
 */
QImage blendBackdrop(const QSize &size)
{
    static QHash<qint64, QImage> made;
    const qint64 key = (qint64(size.width()) << 32) | size.height();
    auto it = made.constFind(key);
    if (it != made.constEnd()) {
        return *it;
    }

    QImage image(size, QImage::Format_ARGB32);
    const int w = size.width(), h = size.height();
    for (int y = 0; y < h; y++) {
        QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        const qreal v = h > 1 ? qreal(y) / (h - 1) : 0.5;
        // Blue at the top, through violet, to amber at the bottom
        const qreal hue = (250.0 + 150.0 * v) * M_PI / 180.0;
        for (int x = 0; x < w; x++) {
            const qreal u = w > 1 ? qreal(x) / (w - 1) : 0.5;
            const qreal L = 0.2 + 0.74 * u;
            // Less chroma near black and white, where the gamut is narrow
            const qreal C = 0.085 * std::sin(M_PI * qBound(0.0, (L - 0.08) / 0.9, 1.0));
            qreal r, g, b;
            KisColorMath::linearFromOklab({L, C * std::cos(hue), C * std::sin(hue)}, r, g, b);
            r = KisColorMath::toSrgb(r);
            g = KisColorMath::toSrgb(g);
            b = KisColorMath::toSrgb(b);
            // Dither below one 8-bit step to avoid banding
            const qreal noise = (((x * 7 + y * 13) % 16) + 0.5) / 16.0 - 0.5;
            line[x] = qRgb(qBound(0, int(r * 255 + 0.5 + noise), 255), qBound(0, int(g * 255 + 0.5 + noise), 255),
                           qBound(0, int(b * 255 + 0.5 + noise), 255));
        }
    }
    if (made.size() > 16) made.clear();
    made.insert(key, image);
    return image;
}

/// A soft blob to blend when the layer is empty
QImage sampleShape(const QSize &size, const QColor &color)
{
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF r(QPointF(0, 0), QSizeF(size));
    QRadialGradient fill(QPointF(r.width() * 0.42, r.height() * 0.5), r.height() * 0.62);
    fill.setColorAt(0.0, color);
    fill.setColorAt(0.75, color);
    QColor edge = color;
    edge.setAlpha(0);
    fill.setColorAt(1.0, edge);
    painter.setPen(Qt::NoPen);
    painter.setBrush(fill);
    painter.drawEllipse(QPointF(r.width() * 0.42, r.height() * 0.5), r.height() * 0.62, r.height() * 0.62);
    painter.end();
    return image.convertToFormat(QImage::Format_ARGB32);
}

/// A thick brush-like stroke across the picture
QImage strokeShape(const QSize &size, const QColor &color)
{
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const qreal w = size.width();
    const qreal h = size.height();
    QPainterPath wave;
    wave.moveTo(w * 0.1, h * 0.62);
    wave.cubicTo(w * 0.3, h * 0.05, w * 0.55, h * 1.0, w * 0.9, h * 0.36);
    QPen pen(color, h * 0.3);
    pen.setCapStyle(Qt::RoundCap);
    painter.setPen(pen);
    painter.drawPath(wave);
    painter.end();
    return image.convertToFormat(QImage::Format_ARGB32);
}

/// Scales \p image to \p full if needed and crops its center to \p size
QImage cropTo(QImage image, const QSize &full, const QSize &size)
{
    if (image.isNull()) {
        return QImage();
    }
    image = image.convertToFormat(QImage::Format_ARGB32);
    if (image.size() != full) {
        image = KisLanczos::scaled(image, full);
    }
    return image.copy((full.width() - size.width()) / 2, (full.height() - size.height()) / 2, size.width(), size.height());
}

/// The middle of \p bounds that \p size's shape covers, as a picture \p size big: only that part is made, not a
/// picture of the whole image cut down afterwards (thousands of pixels long for a very long image)
QImage middleOf(KisPaintDeviceSP device, const QRect &bounds, const QSize &size)
{
    QRect source(QPoint(), size.scaled(bounds.size(), Qt::KeepAspectRatio));
    source.moveCenter(bounds.center());
    // read at four times the size and brought down with Lanczos: read at its own size, every pixel was one sample and edges stepped
    return cropTo(device->createThumbnailUncached(4 * size.width(), 4 * size.height(), source), size, size);
}

/// "Soft Light (Photoshop)" -> "Soft Light"; used in the user's list, where the variant rarely matters
QString withoutQualifier(QString name)
{
    static const QRegularExpression qualifier(QStringLiteral("\\s*\\([^)]*\\)$"));
    return name.remove(qualifier);
}

QString nameOf(const QString &id)
{
    return KoCompositeOpRegistry::instance().getKoID(id).name();
}

/// Every registered mode, without duplicates; for a brush, without those only layers have
QList<KoID> allOps(bool forBrush)
{
    QList<KoID> ops;
    QSet<QString> seen;
    const auto map = KoCompositeOpRegistry::instance().getCompositeOps();
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        if (!seen.contains(it.value().id()) && !KoMixing::isRetired(it.value().id()) && !(forBrush && KoMixing::isLayerOnly(it.value().id()))) {
            seen.insert(it.value().id());
            ops << it.value();
        }
    }
    return ops;
}

struct Intent {
    QString id;
    QString name;
    /// The ones painters use, best known first; Krita's other modes of the kind follow by name
    QStringList first;
};

/// Modes by what they do to the picture under them, most used first
const QVector<Intent> &intents()
{
    static const QVector<Intent> all{
        {QStringLiteral("dark"), i18nc("blend mode group: modes that darken", "Darker"),
         {COMPOSITE_MULT, COMPOSITE_DARKEN, COMPOSITE_BURN, COMPOSITE_LINEAR_BURN, COMPOSITE_EASY_BURN, COMPOSITE_DARKER_COLOR, COMPOSITE_SUBTRACT}},
        {QStringLiteral("light"), i18nc("blend mode group: modes that lighten", "Lighter"),
         {COMPOSITE_SCREEN, COMPOSITE_ADD, KoGlow::dodgeId(), COMPOSITE_LUMINOSITY_SAI, COMPOSITE_DODGE, COMPOSITE_LIGHTEN, COMPOSITE_EASY_DODGE,
          COMPOSITE_LINEAR_DODGE, COMPOSITE_LIGHTER_COLOR, COMPOSITE_DIVIDE}},
        {QStringLiteral("contrast"), i18nc("blend mode group: modes that darken the dark and lighten the light", "Contrast"),
         {COMPOSITE_OVERLAY, COMPOSITE_SOFT_LIGHT_PHOTOSHOP, COMPOSITE_HARD_LIGHT, COMPOSITE_VIVID_LIGHT, COMPOSITE_LINEAR_LIGHT, COMPOSITE_PIN_LIGHT,
          COMPOSITE_HARD_MIX_PHOTOSHOP, COMPOSITE_GRAIN_MERGE, COMPOSITE_HARD_OVERLAY, COMPOSITE_FLAT_LIGHT, COMPOSITE_SUPER_LIGHT,
          COMPOSITE_SOFT_LIGHT_SVG, COMPOSITE_SOFT_LIGHT_PEGTOP_DELPHI, COMPOSITE_SOFT_LIGHT_IFS_ILLUSIONS, COMPOSITE_HARD_MIX,
          COMPOSITE_HARD_MIX_SOFTER_PHOTOSHOP, COMPOSITE_HARD_MIX_HDR, COMPOSITE_HARD_OVERLAY_HDR, COMPOSITE_VIVID_LIGHT_HDR}},
        {QStringLiteral("color"), i18nc("blend mode group: modes that change color or mix paint", "Color"),
         {COMPOSITE_COLOR, KoMixing::layerMode().id()}},
        {QStringLiteral("difference"), i18nc("blend mode group: modes that show how two pictures differ", "Difference"),
         {COMPOSITE_DIFF, COMPOSITE_EXCLUSION, COMPOSITE_GRAIN_EXTRACT}},
        {QStringLiteral("cover"), i18nc("blend mode group: modes for what covers and what shows", "Cover"),
         {COMPOSITE_OVER, COMPOSITE_BEHIND, COMPOSITE_ERASE, COMPOSITE_DISSOLVE, COMPOSITE_GREATER, COMPOSITE_MARKER, COMPOSITE_ALPHA_DARKEN,
          COMPOSITE_COPY, COMPOSITE_COPY_RED, COMPOSITE_COPY_GREEN, COMPOSITE_COPY_BLUE, COMPOSITE_DESTINATION_IN, COMPOSITE_DESTINATION_ATOP}},
        {QStringLiteral("other"), i18nc("blend mode group: the rest, mostly odd math", "Other"), {}},
    };
    return all;
}

/// Modes not in the user's list, by what they do, without duplicates
QVector<Group> otherGroups(const QStringList &pinned, bool forBrush)
{
    QVector<Group> groups;
    QHash<QString, int> place;
    for (const Intent &intent : intents()) {
        Q_FOREACH (const QString &id, intent.first) place.insert(id, groups.size());
        groups << Group{intent.name, {}, intent.id};
    }
    const int other = groups.size() - 1;
    // Krita's categories say it for the modes no one asks for by name
    const QHash<QString, int> byCategory{{QStringLiteral("dark"), 0}, {QStringLiteral("light"), 1}, {QStringLiteral("negative"), 4}};
    const auto ops = KoCompositeOpRegistry::instance().getCompositeOps();
    for (auto it = ops.constBegin(); it != ops.constEnd(); ++it) {
        const QString id = it.value().id();
        if (place.contains(id)) continue;
        place.insert(id, id.contains(QLatin1String("oklch")) ? 3 : byCategory.value(it.key().id(), other));
    }
    Q_FOREACH (const KoID &op, allOps(forBrush)) {
        if (!pinned.contains(op.id())) groups[place.value(op.id(), other)].ids << op.id();
    }
    for (int i = 0; i < groups.size(); i++) {
        const QStringList &first = intents()[i].first;
        std::sort(groups[i].ids.begin(), groups[i].ids.end(), [&first](const QString &a, const QString &b) {
            const uint placeA = uint(first.indexOf(a)), placeB = uint(first.indexOf(b));
            return placeA != placeB ? placeA < placeB : nameOf(a).localeAwareCompare(nameOf(b)) < 0;
        });
    }
    groups.erase(std::remove_if(groups.begin(), groups.end(), [](const Group &group) { return group.ids.isEmpty(); }), groups.end());
    return groups;
}

} // namespace

KisStudioPicker::Source KisBlendModePicker::source(const Pictures &pictures, bool forBrush)
{
    Source source;
    // Krita's own favorites, so Take Krita's settings brings them; a setting, so Ctrl+Z undoes it
    source.pinnedKey = QStringLiteral("favoriteCompositeOps");
    source.initialPinned = []() {
        KisConfig cfg(true);
        if (KSharedConfig::openConfig()->group(QString()).hasKey(oldListKey)) return cfg.readEntry<QStringList>(oldListKey, QStringList());
        QStringList pinned = cfg.readEntry<QStringList>(oldFavoritesKey, QStringList());
        Q_FOREACH (const QString &id, defaultModes()) {
            if (!pinned.contains(id)) pinned << id;
        }
        return pinned;
    };
    source.groupsKey = QStringLiteral("StudioBlendModeGroups");
    // groups of the user's own from the start: every mode, layers' too, so either picker keeps them
    source.initialGroups = []() { return otherGroups(QStringList(), false); };
    source.addedLater = QStringList{KoGlow::dodgeId()};
    // the names the glow blends have in other apps
    source.aliases = [](const QString &id) {
        if (id == COMPOSITE_LUMINOSITY_SAI) return QStringList{QStringLiteral("luminosity"), QStringLiteral("shine"), QStringLiteral("SAI"), QStringLiteral("linear dodge")};
        if (id == KoGlow::dodgeId()) return QStringList{QStringLiteral("color dodge"), QStringLiteral("dodge glow")};
        return QStringList();
    };
    source.allIds = [forBrush]() {
        QStringList ids;
        Q_FOREACH (const KoID &op, allOps(forBrush)) ids << op.id();
        return ids;
    };
    source.otherGroups = [forBrush](const QStringList &pinned) { return otherGroups(pinned, forBrush); };
    source.name = nameOf;
    source.pinnedName = [](const QString &id) { return withoutQualifier(nameOf(id)); };
    if (pictures.isValid()) {
        // Rendered lazily, the first time each tile is shown
        auto made = std::make_shared<QHash<QString, QImage>>();
        source.tiles = true;
        source.paintPreview = [pictures, made](QPainter &painter, const QRect &rect, const QString &shown) {
            const QString id = pictures.linear && *pictures.linear ? KoLinearBlend::linearOf(shown) : shown;
            if (!made->contains(id)) {
                made->insert(id, compositeWith(pictures.backdrop, pictures.source, pictures.sourceOpacity, id));
            }
            paintCheckerboard(painter, rect, 8, QColor(110, 110, 110));
            painter.save();
            painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
            painter.drawImage(rect, made->value(id));
            painter.restore();
        };
    } else {
        source.paintPreview = [](QPainter &painter, const QRect &rect, const QString &id) {
            painter.drawImage(rect, swatchFor(id));
        };
    }
    source.yoursTitle = i18nc("blend mode group", "Favorites");
    source.onceEach = true;
    source.slides = true;
    source.searchPlaceholder = i18nc("@info:placeholder", "Search %1 blend modes", allOps(forBrush).size());
    return source;
}

KisBlendModePicker::KisBlendModePicker(const QString &current, const QSet<QString> &available, QWidget *parent,
                                       const Pictures &pictures, bool forBrush)
    : KisStudioPicker(source(pictures, forBrush), KoLinearBlend::plainOf(current), available, parent)
{
    std::shared_ptr<bool> linear = forBrush ? nullptr : pictures.linear;
    // the mode as it applies: in linear light when the switch is on and the mode has a linear twin
    auto applied = [linear](const QString &id) {
        return linear && *linear && !id.isEmpty() ? KoLinearBlend::linearOf(id) : id;
    };
    connect(this, &KisStudioPicker::sigPreview, this, [this, applied](const QString &id) {
        Q_EMIT previewed(applied(id));
    });
    connect(this, &KisStudioPicker::sigPicked, this, [this, applied](const QString &id) {
        Q_EMIT picked(KoCompositeOpRegistry::instance().getKoID(applied(id)));
    });
    if (!linear) return;
    const QString plain = KoLinearBlend::plainOf(current);
    // a layer in a mode with a twin shows how it mixes; any other layer starts from the last choice, light by default
    KConfigGroup remembered = KSharedConfig::openConfig()->group(QString());
    *linear = KoLinearBlend::hasLinear(plain) ? KoLinearBlend::isLinear(current) : remembered.readEntry("StudioBlendLinear", true);
    auto *box = new QCheckBox(i18nc("@option:check blend modes worked out in linear light", "Linear"), this);
    box->setFocusPolicy(Qt::NoFocus);
    box->setChecked(*linear);
    box->setToolTip(i18nc("@info:tooltip", "Multiply, Screen, Add, Overlay and glow mix as light does"));
    layout()->addWidget(box);
    connect(box, &QCheckBox::toggled, this, [this, linear, applied, plain](bool on) {
        *linear = on;
        KSharedConfig::openConfig()->group(QString()).writeEntry("StudioBlendLinear", on);
        updatePreviews();
        // the layer's own mode follows at once
        if (KoLinearBlend::hasLinear(plain)) Q_EMIT picked(KoCompositeOpRegistry::instance().getKoID(applied(plain)));
    });
}

QStringList KisBlendModePicker::scrollOrder(bool forBrush)
{
    return KisStudioPicker::scrollOrder(source(Pictures(), forBrush));
}

QImage KisBlendModePicker::modePicture(const Pictures &pictures, const QString &id)
{
    if (!pictures.isValid()) return QImage();
    return compositeWith(pictures.backdrop, pictures.source, pictures.sourceOpacity, id);
}

QSize KisBlendModePicker::pictureSize(const QWidget *widget)
{
    // A default tile's picture size, see KisStudioPicker
    return QSize(112, 64) * (widget ? widget->devicePixelRatioF() : 1.0);
}

KisBlendModePicker::Pictures KisBlendModePicker::layerPictures(KisNodeSP node, const QSize &size, const QColor &color)
{
    // Masks don't blend by themselves; use their layer
    while (node && !node->inherits("KisLayer")) {
        node = node->parent();
    }
    KisImageSP image = node ? KisImageSP(node->image()) : KisImageSP();
    if (!node || !image || !node->parent() || size.isEmpty()) {
        return Pictures();
    }
    // Composite everything below the layer, bottom up, each in its own mode. Groups are flattened
    // into their children rather than blended as one, which is close enough at this size
    QImage backdrop(size, QImage::Format_ARGB32);
    backdrop.fill(image->defaultProjectionColor().toQColor());
    bool reached = false;
    std::function<void(KisNodeSP)> below = [&](KisNodeSP parent) {
        for (KisNodeSP child = parent->firstChild(); child && !reached; child = child->nextSibling()) {
            if (child == node) {
                reached = true;
                return;
            }
            if (!child->inherits("KisLayer") || child->inherits("KisAdjustmentLayer")) {
                continue;
            }
            if (child->inherits("KisGroupLayer") && child->childCount() > 0) {
                below(child);
                continue;
            }
            if (!child->visible(true)) {
                continue;
            }
            const QImage picture = child->projection() ? middleOf(child->projection(), image->bounds(), size) : QImage();
            if (!picture.isNull()) {
                backdrop = compositeWith(backdrop, picture, child->opacity() / 255.0, child->compositeOpId());
            }
        }
    };
    below(image->root());

    Pictures pictures;
    pictures.backdrop = KisStudioPicker::isFlat(backdrop) ? blendBackdrop(size) : backdrop;
    // Cover the whole image so it lines up with the layers below (a cached thumbnail covers only the painted part)
    const QImage layer = node->projection() ? middleOf(node->projection(), image->bounds(), size) : QImage();
    pictures.source = KisStudioPicker::isFlat(layer) ? sampleShape(size, color) : layer;
    pictures.sourceOpacity = node->opacity() / 255.0;
    // linear light is offered where the image isn't worked in it already
    const KoColorSpace *space = image->colorSpace();
    if (space && space->colorModelId() == RGBAColorModelID && space->profile() && !space->profile()->isLinear()) {
        pictures.linear = std::make_shared<bool>(false);
    }
    return pictures;
}

KisBlendModePicker::Pictures KisBlendModePicker::brushPictures(KisImageSP image, const QSize &size, const QColor &color)
{
    if (size.isEmpty()) {
        return Pictures();
    }
    QImage backdrop;
    if (image && image->projection()) {
        backdrop = QImage(size, QImage::Format_ARGB32);
        backdrop.fill(image->defaultProjectionColor().toQColor());
        const QImage projection = middleOf(image->projection(), image->bounds(), size);
        backdrop = compositeWith(backdrop, projection, 1.0, QStringLiteral("normal"));
    }
    Pictures pictures;
    pictures.backdrop = KisStudioPicker::isFlat(backdrop) ? blendBackdrop(size) : backdrop;
    pictures.source = strokeShape(size, color);
    return pictures;
}
