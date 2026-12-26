/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioFind.h"
#include "KisRetiredEffects.h"
#include "KisStudioTools.h"
#include "KisStudioTips.h"
#include "KisStudioPanelPicker.h"
#include "KisStudioGuides.h"
#include "KisStudioGlass.h"

#include "widgets/KisPopupCloser.h"
#include "KisStretchedIconButton.h"

#include <KisSentenceCase.h>
#include <QAbstractItemView>
#include <QApplication>
#include <QDateTime>
#include <QDockWidget>
#include <QContextMenuEvent>
#include <QDrag>
#include <QMap>
#include <QMimeData>
#include <QScopeGuard>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QSharedPointer>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QTextDocument>
#include <QToolTip>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QScrollBar>
#include <QTabBar>
#include <QToolButton>

#include "KisSuperellipse.h"

#include <algorithm>
#include <cmath>

#include <KoCompositeOpRegistry.h>
#include <compositeops/KoCompositeOpMix.h>
#include <KoToolFactoryBase.h>
#include <KoToolManager.h>
#include <KoToolRegistry.h>
#include <kactioncollection.h>
#include <kfts_fuzzy_match.h>
#include <klocalizedstring.h>
#include <kxmlguiclient.h>
#include <kxmlguifactory.h>
#include <KisResourceModel.h>
#include <KisResourceModelProvider.h>
#include <KisTagResourceModel.h>
#include <KisResourceTypes.h>

#include "KisMainWindow.h"
#include "KisStudioMotion.h"
#include "kis_floating_message.h"
#include "KisTouchMode.h"
#include "KisStudioBrushPicker.h"
#include "KisStudioItemCard.h"
#include "KisStudioItems.h"
#include "KisStudioLayerStyles.h"
#include "KisStudioToolRail.h"
#include "KisRecentFilesManager.h"
#include "kis_layer_utils.h"
#include "utils/KisRecentFileIconCache.h"
#include "KisResourceServerProvider.h"
#include <KoResourceServerProvider.h>
#include <QPointer>
#include "KisDocument.h"
#include "KisView.h"
#include "KisViewManager.h"
#include "kis_paintop_box.h"
#include "KisSettingsRegistry.h"
#include "KisStudioSettings.h"
#include "kis_canvas_resource_provider.h"
#include "kis_config.h"
#include "kis_filter_registry.h"
#include "KisStudioMaskEditor.h"
#include <KisGlobalResourcesInterface.h>
#include <commands/kis_image_layer_add_command.h>
#include <kis_filter_mask.h>
#include <kis_selection.h>
#include <kis_undo_adapter.h>
#include <kis_image.h>
#include <kis_layer.h>
#include <kis_paint_layer.h>
#include "kis_icon_utils.h"
#include "kis_group_layer.h"
#include "kis_image.h"
#include "kis_node_manager.h"
#include "kis_paintop_preset.h"
#include "kis_workspace_resource.h"
#include "filter/kis_filter.h"
#include <KisModernStyle.h>

namespace {
/// The key an effect that is a brush of its own (Patch) runs as; any other \p key as it is
QString toolOfEffect(const QString &key)
{
    return key == QLatin1String("effect:patch") ? QStringLiteral("tool:KritaShape/KisToolSmartPatch") : key;
}


/// An effect found while a layer without pixels of its own (a group, a vector layer) is active: it goes on that layer
/// as an effect mask, its settings open; false when there is no such layer
bool addEffectMask(KisViewManager *view, const QString &filterId)
{
    KisImageSP image = view ? KisImageSP(view->image()) : KisImageSP();
    KisLayerSP layer = view ? qobject_cast<KisLayer *>(view->activeNode().data()) : nullptr;
    KisFilterSP filter = KisFilterRegistry::instance()->value(filterId);
    if (!image || !layer || !filter || qobject_cast<KisPaintLayer *>(layer.data())) return false;
    KisFilterConfigurationSP config = filter->defaultConfiguration(KisGlobalResourcesInterface::instance());
    if (!config) return false;
    KisFilterMaskSP mask = new KisFilterMask(image, KisSentenceCase::of(filter->name().remove(QLatin1Char('&'))).remove(QChar(0x2026)));
    mask->initSelection(view->selection(), layer);
    mask->setFilter(config->cloneWithResourcesSnapshot());
    if (!layer->allowAsChild(mask)) return false;
    image->undoAdapter()->addCommand(new KisImageLayerAddCommand(image, mask, layer, layer->lastChild()));
    KisStudioMaskEditor::edit(view, mask);
    return true;
}

/// Whether each of \p queryWords is the start of one of \p words
bool everyWordStarts(const QStringList &queryWords, const QStringList &words)
{
    return std::all_of(queryWords.cbegin(), queryWords.cend(), [&words](const QString &queryWord) {
        return std::any_of(words.cbegin(), words.cend(), [&queryWord](const QString &word) {
            return word.startsWith(queryWord, Qt::CaseInsensitive);
        });
    });
}

/// How a query matches a name, best last: the class decides the order, use only orders a class
enum MatchClass {
    FuzzyMatch = 1,
    KeywordMatch,
    InnerMatch,
    AllWordsMatch,
    InitialsMatch,
    WordStartMatch,
    PrefixMatch,
    ExactMatch,
};

/**
 * A score of \p matchClass, \p fit ordering names within it (shorter, closer). A query of one or two letters says
 * little about which class is meant, so there classes lie close and what is used often can pass one; from three
 * letters on, the class decides alone.
 */
qreal ranked(MatchClass matchClass, qreal fit, const QString &query)
{
    const qreal classStep = query.size() <= 2 ? 15.0 : 1000.0;
    return matchClass * classStep + fit;
}

/**
 * Scores how well \p query matches \p title; negative if it doesn't match.
 * Only predictable matches count, best first: the whole title, a prefix of the title, a prefix
 * of a word, the initials ("gb" for Gaussian Blur), every query word starting
 * a title word ("gaus bl"), and last a substring inside a word. The last one
 * needs three letters, as shorter queries hit it by accident ("gb" in RGBA).
 */
qreal strictMatch(const QString &query, const QString &title)
{
    if (title.compare(query, Qt::CaseInsensitive) == 0) {
        return ranked(ExactMatch, 0.0, query);
    }
    const qreal lengthPenalty = title.size() * 0.3;
    qreal best = -1.0;

    for (int at = title.indexOf(query, 0, Qt::CaseInsensitive); at >= 0;
         at = title.indexOf(query, at + 1, Qt::CaseInsensitive)) {
        if (at == 0) {
            best = qMax(best, ranked(PrefixMatch, -lengthPenalty, query));
        } else if (!title.at(at - 1).isLetterOrNumber()) {
            best = qMax(best, ranked(WordStartMatch, -lengthPenalty, query));
        } else if (query.size() >= 3) {
            best = qMax(best, ranked(InnerMatch, -lengthPenalty, query));
        }
    }
    if (best >= ranked(WordStartMatch, -lengthPenalty, query)) {
        return best;
    }

    static const QRegularExpression nonWord(QStringLiteral("[^\\w]+"));
    const QStringList titleWords = title.split(nonWord, Qt::SkipEmptyParts);
    const QStringList queryWords = query.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (queryWords.size() > 1 && everyWordStarts(queryWords, titleWords)) {
        best = qMax(best, ranked(AllWordsMatch, -lengthPenalty, query));
    }

    if (query.size() >= 2 && !query.contains(QLatin1Char(' ')) && titleWords.size() >= query.size()) {
        QString initials;
        Q_FOREACH (const QString &word, titleWords) {
            initials += word.at(0);
        }
        if (initials.startsWith(query, Qt::CaseInsensitive)) {
            best = qMax(best, ranked(InitialsMatch, initials.size() == query.size() ? 0.0 : -8.0, query));
        }
    }
    return best;
}

enum class Kind {
    Tool,
    Command,
    Effect,
    Brush,
    BlendMode,
    Panel,
    Layer,
    Image,
    Setting,
    Workspace,
    Pattern,
    Gradient,
};

QString kindTitle(Kind kind)
{
    switch (kind) {
    case Kind::Tool: return i18nc("@title find results", "Tools");
    case Kind::Command: return i18nc("@title find results", "Commands");
    case Kind::Effect: return i18nc("@title find results", "Effects");
    case Kind::Brush: return i18nc("@title find results", "Brushes");
    case Kind::BlendMode: return i18nc("@title find results", "Blend Modes");
    case Kind::Panel: return i18nc("@title find results", "Panels");
    case Kind::Layer: return i18nc("@title find results", "Layers");
    case Kind::Image: return i18nc("@title find results", "Images");
    case Kind::Setting: return i18nc("@title find results", "Settings");
    case Kind::Workspace: return i18nc("@title find results", "Workspaces");
    case Kind::Pattern: return i18nc("@title find results", "Patterns");
    case Kind::Gradient: return i18nc("@title find results", "Gradients");
    }
    return QString();
}

/// A small ranking boost for the kinds people usually look for
int kindBias(Kind kind)
{
    switch (kind) {
    case Kind::Tool: return 6;
    case Kind::Effect: return 5;
    case Kind::Command: return 4;
    case Kind::Brush: return 2;
    case Kind::Panel: return 2;
    case Kind::Layer: return 1;
    case Kind::Image: return 3;
    case Kind::Setting: return 0;
    case Kind::Workspace: return 0;
    case Kind::Pattern: return 0;
    case Kind::Gradient: return 0;
    case Kind::BlendMode: return -4; // there are over a hundred; don't let them crowd out the rest
    }
    return 0;
}

using KisStudioShortcuts::plainText;

bool isCommandKind(Kind kind)
{
    return kind == Kind::Tool || kind == Kind::Command || kind == Kind::Effect || kind == Kind::Panel || kind == Kind::Setting;
}

enum Roles {
    HeaderRole = Qt::UserRole + 1,
    DetailRole,
    ShortcutRole,
    EntryRole,
    MessageRole,          ///< a plain text line shown instead of results
    PinnableRole,         ///< can be pinned to the tools panel
    PinnedRole,           ///< is pinned to the tools panel
    ShortcutEditableRole, ///< clicking the key cap records a new shortcut
    RecordingRole,        ///< the key cap is recording a shortcut
    SwitchRole,           ///< state of a boolean setting, toggled by clicking its switch
    PictureRole,          ///< the icon is a picture (an image, a layer), shown large and whole
};

/// The switch at the right end of a setting's row
QRect switchRect(const QRect &row)
{
    return QRect(row.right() - 14 - 34, row.center().y() - 10, 34, 20);
}

/// The pin at the right end of a result row, which pins the result to the tools panel
QRect pinRect(const QRect &row)
{
    return QRect(row.right() - 38, row.center().y() - 12, 24, 24);
}

/// The shortcut's key cap (or a "+" when there is none), left of the pin
QRectF shortcutCapRect(const QModelIndex &index, const QRect &row, const QFont &font, KisModernStyle::KeyCap state)
{
    const int right = index.data(PinnableRole).toBool() ? pinRect(row).left() - 8 : row.right() - 12;
    return KisModernStyle::keyCapRect(QRectF(row.left(), row.top(), right - row.left(), row.height()),
                                      KisModernStyle::keyCapFont(font),
                                      KisModernStyle::keyCapText(index.data(ShortcutRole).toString()), state);
}

struct Entry {
    QString key;       ///< stable id, also used for the usage statistics
    Kind kind;
    QString title;
    QString detail;    ///< where it lives or what it does
    QString keywords;  ///< extra search words
    QString shortcut;
    mutable QIcon icon; ///< see shownIcon()
    std::function<void()> run;
    QStringList aliases; ///< names other applications use for it
    QPointer<QAction> action; ///< the action holding its shortcut, if any
    /// Creates the icon on first display when that is expensive (e.g. decoding a brush thumbnail)
    mutable std::function<QIcon()> makeIcon;
    /// Id of a boolean setting (see KisSettingsRegistry); its row gets a switch
    QString toggleId;
    /// The icon is a picture of it, shown large
    bool picture {false};
    /// Added to its rank (a recent image ranks by how recently it was opened)
    qreal bias {0};
    /// Every word it is found by, split once rather than at every key typed (see allWords())
    mutable QStringList words;
    mutable bool wordsMade {false};

    const QStringList &allWords() const
    {
        if (!wordsMade) {
            wordsMade = true;
            const QString text = title + QLatin1Char(' ') + aliases.join(QLatin1Char(' ')) + QLatin1Char(' ') + keywords + QLatin1Char(' ') + detail;
            words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        }
        return words;
    }

    const QIcon &shownIcon() const
    {
        if (makeIcon) {
            icon = makeIcon();
            makeIcon = nullptr;
        }
        return icon;
    }
};

/// Names other painting applications use ("lasso" for Freehand Selection), by item key
QHash<QString, QStringList> aliasTable()
{
    const QVector<QPair<const char *, QString>> table = {
        {"tool:KisToolSelectOutline", i18nc("@info find aliases, comma separated", "lasso, lasso tool, freehand selection, snap selection, quick selection, polygonal lasso, polygon selection, magic wand, wand, contiguous, similar color, flood select, select color area, color range")},
        {"tool:KisToolSelectPolygonal", i18nc("@info find aliases, comma separated", "polygonal lasso")},
        {"tool:KisToolSelectMagnetic", i18nc("@info find aliases, comma separated", "magnetic lasso")},
        {"tool:KisToolSelectRectangular", i18nc("@info find aliases, comma separated", "marquee, rectangular marquee")},
        {"tool:KisToolSelectElliptical", i18nc("@info find aliases, comma separated", "elliptical marquee")},
        {"tool:KritaSelected/KisToolColorSampler", i18nc("@info find aliases, comma separated", "eyedropper, color picker, pipette, picker")},
        {"tool:KritaFill/KisToolFill", i18nc("@info find aliases, comma separated", "paint bucket, bucket, flood fill, fill tool, reference fill")},
        {"tool:KritaShape/KisToolSuperellipse", i18nc("@info find aliases, comma separated", "rectangle, ellipse, circle, square, rounded rectangle, squircle, superellipse, diamond, star, pill, oval, box")},
        {"tool:KisToolTransform", i18nc("@info find aliases, comma separated", "transform tool, free transform, scale, rotate, warp, liquify, perspective, distort, nudge, drag layer, arrange")},
        {"tool:KritaShape/KisToolSmartPatch", i18nc("@info find aliases, comma separated", "healing brush, spot healing, content aware fill")},
        {"tool:KritaShape/KisToolBrush", i18nc("@info find aliases, comma separated", "paintbrush, pencil, pen, airbrush, inking, quickshape, quick shape")},
        {"tool:KritaShape/KisToolLazyBrush", i18nc("@info find aliases, comma separated", "flatting, flats")},
        {"tool:KritaShape/KisToolCurveStroke", i18nc("@info find aliases, comma separated", "curve, line, straight line, polyline, line art, lineart, tapered stroke, bend")},
        {"tool:KisToolPath", i18nc("@info find aliases, comma separated", "pen tool, vector path")},
        {"tool:SvgTextTool", i18nc("@info find aliases, comma separated", "type")},
        {"tool:ToolReferenceImages", i18nc("@info find aliases, comma separated", "references")},
        {"bar:symmetry", i18nc("@info find aliases, comma separated", "symmetry, mirror, radial, kaleidoscope, tile, perspective grid, vanishing point, ruler, ellipse guide, assistants")},
        {"effect:skissa_color", i18nc("@info find aliases, comma separated", "curves, levels, hue saturation, hue/saturation, saturation, vibrance, brightness, contrast, exposure, color balance, white balance, temperature, tint, split toning, color grading, black and white, grayscale, greyscale, desaturate, invert, negative, gradient map, colorize, duotone")},
        {"effect:gaussian blur", i18nc("@info find aliases, comma separated", "gaussian blur, soften, defocus")},
        {"effect:unsharp", i18nc("@info find aliases, comma separated", "unsharp mask, crisp, enhance")},
        {"effect:gaussianhighpass", i18nc("@info find aliases, comma separated", "highpass, gaussian high pass, frequency separation")},
        {"effect:skissa_smooth", i18nc("@info find aliases, comma separated", "denoise, noise reduction, reduce noise, surface blur, smart blur, bilateral")},
        {"effect:skissa_noise", i18nc("@info find aliases, comma separated", "grain, random noise, add noise, film grain, dither, speckle, random pick, scatter, displace, turbulence, clouds, paper texture, perlin, fractal noise, wobble")},
        {"effect:skissa_lens", i18nc("@info find aliases, comma separated", "vignette, chromatic aberration, color fringe, lens distortion, barrel, pincushion, fisheye, bloom, halation, glare, purple fringing, camera")},
        {"effect:skissa_ink", i18nc("@info find aliases, comma separated", "ink, difference of gaussians, dog, xdog, edge detection, find edges, outline, line art, lineart, sketch, pencil sketch, photo to sketch, charcoal, comic, manga, cel shading, toon, hatching, crosshatch, engraving, etching, stipple, stippling, pointillism, woodcut, watercolor, coloring book, halftone, screentone, screen tone, comic dots, ben day dots, pop art, cmyk, contour lines, topographic, paper texture")},
        {"effect:skissa_radial", i18nc("@info find aliases, comma separated", "zoom blur, spin blur, twirl, swirl, spiral, vortex, god rays, light rays, sun rays, sunbeams, light shafts, crepuscular rays, volumetric light, speed lines, warp, burst")},
        {"effect:skissa_fewer_colors", i18nc("@info find aliases, comma separated", "posterize, threshold, palettize, index colors, reduce colors, quantize, dither, dithering, limited palette, pixel art, 1-bit, black and white, retro, gameboy, pixelize, pixelate, mosaic, 8-bit, sprite")},
        {"effect:skissa_detail", i18nc("@info find aliases, comma separated", "clarity, local contrast, structure, texture, frequency, equalizer, sharpen, unsharp mask, crisp")},
        {"effect:skissa_light", i18nc("@info find aliases, comma separated", "glow, bloom, optical glow, deep glow, glare, star filter, starburst, sparkle, twinkle, diffraction spikes, aperture, iris, blades, lens flare, anamorphic, streak, light leak, highlights glow, dreamy, orton, neon, halation, film halation, red halo")},
        {"effect:skissa_paint", i18nc("@info find aliases, comma separated", "painterly, oil paint, oil painting, kuwahara, anisotropic kuwahara, paint, gouache, impasto, brush strokes, artistic, watercolor, abstract, photo to painting")},
        {"effect:skissa_replace", i18nc("@info find aliases, comma separated", "color to alpha, remove white, white to transparent, remove paper, transparent background, make transparent, knock out, swap color, change color, recolor, line color, line art color, color lines")},
        {"effect:skissa_shape", i18nc("@info find aliases, comma separated", "shape, shrink, expand, contract, dilate, erode, thicken lines, thin lines, bolder lines, offset, distance field")},
        {"effect:style_2", i18nc("@info find aliases, comma separated", "stroke, border, sticker, contour, layer style, layer effect")},
        {"effect:style_0", i18nc("@info find aliases, comma separated", "drop shadow, inner shadow, cut in, layer style, layer effect")},
        {"effect:style_1", i18nc("@info find aliases, comma separated", "outer glow, inner glow, halo, aura, layer style, layer effect")},
        {"effect:style_5", i18nc("@info find aliases, comma separated", "emboss, bevel and emboss, chisel, button, raised, pressed, layer style, layer effect")},
        {"effect:skissa_focus", i18nc("@info find aliases, comma separated", "depth of field, dof, bokeh, defocus, out of focus, tilt shift, tilt-shift, miniature, background blur, portrait blur, field blur, iris blur, aperture")},
        {"action:invert_selection", i18nc("@info find aliases, comma separated", "inverse selection")},
        {"action:mirror_canvas", i18nc("@info find aliases, comma separated", "flip canvas, flip view, mirror view")},
        {"action:merge_layer", i18nc("@info find aliases, comma separated", "merge down")},
        {"action:flatten_image", i18nc("@info find aliases, comma separated", "flatten")},
        {"action:imagesize", i18nc("@info find aliases, comma separated", "image size, resize image, resample")},
        {"action:canvassize", i18nc("@info find aliases, comma separated", "canvas size, resize canvas")},
        {"action:view_show_canvas_only", i18nc("@info find aliases, comma separated", "full screen, focus mode, hide interface")},
        {"action:zoom_to_100pct", i18nc("@info find aliases, comma separated", "actual pixels, actual size")},
        {"action:studio_stay_inside", i18nc("@info find aliases, comma separated", "inside the lines, alpha lock, clip to paint, mask, protect")},
        {"action:preserve_alpha", i18nc("@info find aliases, comma separated", "alpha lock, lock alpha, lock transparency, lock transparent pixels")},
        {"action:studio_clip_below", i18nc("@info find aliases, comma separated", "clipping mask, clip, clip to layer below, inherit alpha, alpha inheritance")},
        {"action:KisToolTransformLiquify", i18nc("@info find aliases, comma separated", "liquify, push, smudge shape, warp brush")},
        {"action:create_quick_clipping_group", i18nc("@info find aliases, comma separated", "clipping mask, clip to layer below")},
        {"action:layer_style", i18nc("@info find aliases, comma separated", "layer effects, drop shadow, outer glow, stroke")},
        {"action:copy_merged", i18nc("@info find aliases, comma separated", "copy visible")},
        {"action:isolate_active_layer", i18nc("@info find aliases, comma separated", "solo layer")},
        {"action:wrap_around_mode", i18nc("@info find aliases, comma separated", "tile, seamless, pattern")},
        {"action:hmirror_action", i18nc("@info find aliases, comma separated", "symmetry")},
        {"action:fill_selection_foreground_color", i18nc("@info find aliases, comma separated", "fill")},
        {"tool:KritaFill/KisToolGradient", i18nc("@info find aliases, comma separated", "gradient tool, blend tool, gradient fill, linear gradient, radial gradient")},
        {"tool:KisToolCrop", i18nc("@info find aliases, comma separated", "crop tool, trim, cut to size")},
        {"tool:ZoomTool", i18nc("@info find aliases, comma separated", "magnifier, magnifying glass, zoom tool")},
        {"tool:PanTool", i18nc("@info find aliases, comma separated", "hand tool, hand, pan, scroll")},
        {"tool:KritaShape/KisToolMultiBrush", i18nc("@info find aliases, comma separated", "symmetry, mirror painting, kaleidoscope, radial symmetry, mandala")},
        {"tool:KritaShape/KisToolMeasure", i18nc("@info find aliases, comma separated", "ruler tool, measure, angle")},
        {"action:add_new_group_layer", i18nc("@info find aliases, comma separated", "new folder, folder, new group, layer folder")},
        {"action:create_quick_group", i18nc("@info find aliases, comma separated", "group layers, group selected, put in folder")},
        {"action:quick_ungroup", i18nc("@info find aliases, comma separated", "ungroup, release group")},
        {"action:add_new_transparency_mask", i18nc("@info find aliases, comma separated", "layer mask, add mask, mask")},
        {"action:add_new_adjustment_layer", i18nc("@info find aliases, comma separated", "adjustment layer, filter layer")},
        {"action:add_new_fill_layer", i18nc("@info find aliases, comma separated", "solid color layer, color fill layer, pattern layer, gradient layer")},
        {"action:add_new_paint_layer", i18nc("@info find aliases, comma separated", "new layer, add layer, raster layer")},
        {"action:new_from_visible", i18nc("@info find aliases, comma separated", "stamp visible, merge visible to new layer, new layer from visible")},
        {"action:duplicatelayer", i18nc("@info find aliases, comma separated", "duplicate layer, copy layer, clone layer")},
        {"action:copy_selection_to_new_layer", i18nc("@info find aliases, comma separated", "layer via copy")},
        {"action:cut_selection_to_new_layer", i18nc("@info find aliases, comma separated", "layer via cut")},
        {"action:select_all", i18nc("@info find aliases, comma separated", "select all, select canvas")},
        {"action:deselect", i18nc("@info find aliases, comma separated", "select none, drop selection, clear selection")},
        {"action:toggle_fg_bg", i18nc("@info find aliases, comma separated", "swap colors, switch colors, exchange colors")},
        {"action:reset_fg_bg", i18nc("@info find aliases, comma separated", "default colors, black and white colors")},
        {"action:rotate_canvas_right", i18nc("@info find aliases, comma separated", "rotate view, rotate canvas")},
        {"action:reset_canvas_rotation", i18nc("@info find aliases, comma separated", "reset rotation, straighten view")},
        {"action:zoom_to_fit", i18nc("@info find aliases, comma separated", "fit to screen, fit on screen, fit canvas, show all")},
        {"action:view_ruler", i18nc("@info find aliases, comma separated", "rulers, show rulers")},
        {"action:view_grid", i18nc("@info find aliases, comma separated", "show grid, grid")},
        {"action:file_export_file", i18nc("@info find aliases, comma separated", "export as, save for web, save a copy, export png, export jpeg")},
        {"action:resizeimagetoselection", i18nc("@info find aliases, comma separated", "crop to selection, trim to selection")},
        {"action:mirrorImageHorizontal", i18nc("@info find aliases, comma separated", "flip horizontal, flip image horizontally, flip canvas horizontal")},
        {"action:mirrorImageVertical", i18nc("@info find aliases, comma separated", "flip vertical, flip image vertically")},
        {"action:rotateImageCW90", i18nc("@info find aliases, comma separated", "rotate image, rotate canvas 90")},
        {"action:edit_undo", i18nc("@info find aliases, comma separated", "step backward, go back")},
        {"action:edit_redo", i18nc("@info find aliases, comma separated", "step forward")},
        {"action:convert_to_paint_layer", i18nc("@info find aliases, comma separated", "rasterize, rasterize layer, flatten layer")},
        {"action:clear", i18nc("@info find aliases, comma separated", "delete pixels, erase selection, clear selection contents")},
        {"action:increase_brush_size", i18nc("@info find aliases, comma separated", "bigger brush, brush size up")},
        {"action:decrease_brush_size", i18nc("@info find aliases, comma separated", "smaller brush, brush size down")},
        {"action:toggle_layer_visibility", i18nc("@info find aliases, comma separated", "hide layer, show layer")},
        {"action:layer_properties", i18nc("@info find aliases, comma separated", "layer settings, layer options, rename layer")},
        {"action:paste_as_reference", i18nc("@info find aliases, comma separated", "reference image, paste reference")},
        {"action:set_stabilizer_brush_smoothing", i18nc("@info find aliases, comma separated", "stabilizer, streamline, lazy mouse, lazy nezumi, smoothing, stroke smoothing, stabilize, smooth line")},
        {"action:toggle_brush_outline", i18nc("@info find aliases, comma separated", "brush cursor, cursor outline")},
        {"panel:StudioColor", i18nc("@info find aliases, comma separated", "palette, swatches, color picker, colour")},
        {"panel:ReferencesDocker", i18nc("@info find aliases, comma separated", "reference, ref, reference image, mood board, pureref, inspiration")},
        {"panel:OverviewDocker", i18nc("@info find aliases, comma separated", "time-lapse, timelapse, record, recording, navigator, minimap")},
        {"action:recorder_export", i18nc("@info find aliases, comma separated", "timelapse, time-lapse, replay, export timelapse")},
        {"action:studio_squint", i18nc("@info find aliases, comma separated", "squint, blur view, judge values")},
        {"action:studio_value_view", i18nc("@info find aliases, comma separated", "value check, values, grayscale view, black and white view, luminosity")},
        {"action:skissa_check_updates", i18nc("@info find aliases, comma separated", "check for updates, update, upgrade, new version, latest version, download update")},
        {"action:skissa_restart_to_update", i18nc("@info find aliases, comma separated", "install update, update now, upgrade")},
        {"action:help_about_app", i18nc("@info find aliases, comma separated", "about, version, credits")},
        {"action:options_configure", i18nc("@info find aliases, comma separated", "settings, preferences, options, configure, setup")},
        {"action:studio_krita_check", i18nc("@info find aliases, comma separated", "krita, upstream, compatibility, compatible, check file, will it open, lost, fallback")},
        {"action:studio_gestures", i18nc("@info find aliases, comma separated", "how to, how do I, help, tips, tutorial, mouse, pen, hold, drag, right-click, hidden")},
        {"action:find_anything", i18nc("@info find aliases, comma separated", "command palette, search, quick actions, spotlight")},
        {"action:file_new", i18nc("@info find aliases, comma separated", "new document, new canvas, new file, new image")},
        {"action:file_open", i18nc("@info find aliases, comma separated", "open file, load, import image")},
        {"action:file_close", i18nc("@info find aliases, comma separated", "close image, close document, close file")},
        {"action:save_incremental_version", i18nc("@info find aliases, comma separated", "save version, save iteration, incremental save")},
        {"action:paste_new", i18nc("@info find aliases, comma separated", "new from clipboard, paste as new image, paste as new document")},
        {"action:studio_reset_layout", i18nc("@info find aliases, comma separated", "reset workspace, reset windows, reset panels, reset toolbar, default layout, restore layout, factory layout")},
        {"action:studio_home", i18nc("@info find aliases, comma separated", "start page, home screen, welcome, recent files, gallery")},
        {"action:studio_color_picker", i18nc("@info find aliases, comma separated", "color selector, color wheel, color popup, choose color, colour picker")},
        {"action:studio_effects", i18nc("@info find aliases, comma separated", "filters, adjustments, image adjustments")},
        {"action:filter_apply_again", i18nc("@info find aliases, comma separated", "repeat filter, last filter, apply again, reapply effect")},
        {"action:show_brush_editor", i18nc("@info find aliases, comma separated", "brush settings, brush studio, brush options, brush engine, edit brush")},
        {"action:show_brush_presets", i18nc("@info find aliases, comma separated", "brush library, brushes, brush presets")},
        {"action:studio_make_brush", i18nc("@info find aliases, comma separated", "define brush, define brush preset, custom brush, stamp brush, brush from image")},
        {"action:erase_action", i18nc("@info find aliases, comma separated", "eraser, eraser mode, erase")},
        {"action:view_zoom_in", i18nc("@info find aliases, comma separated", "magnify, zoom closer")},
        {"action:view_zoom_out", i18nc("@info find aliases, comma separated", "zoom away")},
        {"action:fill_selection_background_color", i18nc("@info find aliases, comma separated", "fill with background")},
        {"action:fill_selection_pattern", i18nc("@info find aliases, comma separated", "fill with pattern, pattern fill")},
        {"action:stroke_selection", i18nc("@info find aliases, comma separated", "outline selection, border, edge, stroke")},
        {"action:featherselection", i18nc("@info find aliases, comma separated", "feather, soften selection, blur selection, soft edge")},
        {"action:growselection", i18nc("@info find aliases, comma separated", "expand selection, enlarge selection, dilate")},
        {"action:shrinkselection", i18nc("@info find aliases, comma separated", "contract selection, erode")},
        {"action:borderselection", i18nc("@info find aliases, comma separated", "border selection, selection outline")},
        {"action:smoothselection", i18nc("@info find aliases, comma separated", "smooth selection, refine edge")},
        {"action:snap_selection_to_edges", i18nc("@info find aliases, comma separated", "refine selection, magnetic, fit selection to edges, tighten")},
        {"action:selectionscale", i18nc("@info find aliases, comma separated", "transform selection, scale selection")},
        {"action:selectopaque", i18nc("@info find aliases, comma separated", "select layer pixels, alpha to selection, load selection, layer transparency to selection, select non-transparent")},
        {"action:reselect", i18nc("@info find aliases, comma separated", "restore selection, last selection")},
        {"action:toggle_display_selection", i18nc("@info find aliases, comma separated", "marching ants, hide selection, show selection, selection edges")},
        {"action:image_properties", i18nc("@info find aliases, comma separated", "document properties, image info")},
        {"action:imagecolorspaceconversion", i18nc("@info find aliases, comma separated", "color mode, image mode, convert color space, color profile, bit depth, 16 bit, cmyk")},
        {"action:rotateImageCCW90", i18nc("@info find aliases, comma separated", "rotate image left, rotate canvas left")},
        {"action:rotateImage180", i18nc("@info find aliases, comma separated", "rotate image 180, upside down")},
        {"action:mirrorNodeX", i18nc("@info find aliases, comma separated", "flip layer horizontal, mirror layer")},
        {"action:mirrorNodeY", i18nc("@info find aliases, comma separated", "flip layer vertical")},
        {"action:offsetlayer", i18nc("@info find aliases, comma separated", "offset, wrap layer, shift layer, tile offset")},
        {"action:trim_to_image", i18nc("@info find aliases, comma separated", "crop layer to canvas, trim layer, crop layers, clean outside, off canvas, outside the canvas, paint outside")},
        {"action:layersplit", i18nc("@info find aliases, comma separated", "split layer, split by color, separate colors")},
        {"action:toggle_layer_lock", i18nc("@info find aliases, comma separated", "lock layer, unlock layer")},
        {"action:toggle_layer_alpha_lock", i18nc("@info find aliases, comma separated", "alpha lock, lock transparency")},
        {"action:move_layer_up", i18nc("@info find aliases, comma separated", "bring forward, raise layer")},
        {"action:move_layer_down", i18nc("@info find aliases, comma separated", "send backward, lower layer")},
        {"action:import_layer_from_file", i18nc("@info find aliases, comma separated", "place, place embedded, import as layer, insert image")},
        {"action:add_new_file_layer", i18nc("@info find aliases, comma separated", "linked layer, smart object, place linked")},
        {"action:add_new_clone_layer", i18nc("@info find aliases, comma separated", "instance, linked copy")},
        {"action:add_new_selection_mask", i18nc("@info find aliases, comma separated", "local selection, selection mask, save selection")},
        {"action:copy_layer_style", i18nc("@info find aliases, comma separated", "copy layer effects, copy effects")},
        {"action:paste_layer_style", i18nc("@info find aliases, comma separated", "paste layer effects, paste effects")},
        {"action:histogram", i18nc("@info find aliases, comma separated", "levels graph, tonal range")},
        {"action:view_show_guides", i18nc("@info find aliases, comma separated", "guides, show guides")},
        {"action:view_snap_to_guides", i18nc("@info find aliases, comma separated", "snap, snapping")},
        {"action:toggle_assistant", i18nc("@info find aliases, comma separated", "snap to guides, perspective snap, ruler snap")},
        {"action:set_no_brush_smoothing", i18nc("@info find aliases, comma separated", "no smoothing, raw strokes")},
        {"action:create_template", i18nc("@info find aliases, comma separated", "save as template, template")},
    };
    QHash<QString, QStringList> aliases;
    for (const auto &entry : table) {
        QStringList words = entry.second.split(QLatin1Char(','), Qt::SkipEmptyParts);
        for (QString &word : words) {
            word = word.trimmed();
        }
        aliases.insert(QLatin1String(entry.first), words);
    }
    return aliases;
}

/// Uses fade with a time constant of a month: what is used now outranks what was used often long ago
constexpr qreal usesFadeDays = 30;

struct Usage {
    /// Uses as of lastUsed, each faded by its age then
    qreal count {0};
    qint64 lastUsed {0};

    /// Uses as of now
    qreal countNow() const
    {
        const qreal days = qMax<qint64>(0, QDateTime::currentSecsSinceEpoch() - lastUsed) / 86400.0;
        return count * std::exp(-days / usesFadeDays);
    }
};

/// Paints result rows (icon tile, title, dimmed detail, shortcut on the right) and section headers
class FindDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &index) const override
    {
        if (index.data(PictureRole).toBool()) return QSize(100, 52);
        return QSize(100, index.data(MessageRole).toBool() ? 44 : index.data(HeaderRole).toBool() ? 28 : 40);
    }

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QPalette &pal = option.palette;
        // a header can't be chosen, so the list gives it a disabled row's ink
        const QColor text = index.data(HeaderRole).toBool() ? pal.color(QPalette::Active, QPalette::Text) : pal.color(QPalette::Text);
        const QColor dim = KisModernStyle::secondaryInk(text);
        const QRect r = option.rect;

        if (index.data(MessageRole).toBool()) {
            painter->setPen(dim);
            painter->drawText(r.adjusted(12, 0, -12, 0), Qt::AlignLeft | Qt::AlignVCenter, index.data(Qt::DisplayRole).toString());
            painter->restore();
            return;
        }

        if (index.data(HeaderRole).toBool()) {
            QFont font = option.font;
            font.setPointSizeF(font.pointSizeF() * 0.9);
            font.setBold(true);
            painter->setFont(font);
            painter->setPen(dim);
            painter->drawText(r.adjusted(12, 6, -12, 0), Qt::AlignLeft | Qt::AlignVCenter, index.data(Qt::DisplayRole).toString());
            painter->restore();
            return;
        }

        if (option.state.testFlag(QStyle::State_Selected)) {
            painter->setPen(Qt::NoPen);
            painter->setBrush(KisModernStyle::selectedRow(pal));
            painter->drawPath(KisModernStyle::squircle(QRectF(r).adjusted(4, 1, -4, -1), KisModernStyle::tileRadius));
        }

        // the icon on a faint tile of the ink, which reads on any theme; no tile without an icon. A picture fills a larger
        // tile, whole
        const bool picture = index.data(PictureRole).toBool();
        const QRectF tile = picture ? QRectF(r.left() + 12, r.top() + 6, 40, 40) : QRectF(r.left() + 12, r.top() + 6, 28, 28);
        const QIcon icon = index.data(Qt::DecorationRole).value<QIcon>();
        if (picture) {
            QColor tileFill = text;
            tileFill.setAlphaF(0.07);
            const QPainterPath shape = KisModernStyle::squircle(tile, KisModernStyle::tileRadius);
            painter->fillPath(shape, tileFill);
            const QPixmap pixmap = icon.isNull() ? QPixmap() : icon.pixmap(QSize(80, 80));
            if (!pixmap.isNull()) {
                const QSizeF size = QSizeF(pixmap.size()).scaled(tile.size(), Qt::KeepAspectRatio);
                const QRectF at(tile.center() - QPointF(size.width(), size.height()) / 2, size);
                painter->save();
                painter->setClipPath(shape);
                painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
                painter->drawPixmap(at, pixmap, QRectF(pixmap.rect()));
                painter->restore();
            }
        } else if (!icon.isNull()) {
            QColor tileFill = text;
            tileFill.setAlphaF(0.07);
            painter->setPen(Qt::NoPen);
            painter->setBrush(tileFill);
            painter->drawPath(KisModernStyle::squircle(tile, KisModernStyle::tileRadius));
            icon.paint(painter, tile.adjusted(5, 5, -5, -5).toRect());
        }

        const bool pointed = option.state.testFlag(QStyle::State_Selected) || option.state.testFlag(QStyle::State_MouseOver);
        int right = r.right() - 14;
        // a boolean setting's switch, drawn like the ones in Settings
        const QVariant on = index.data(SwitchRole);
        if (on.isValid()) {
            const QRectF track = switchRect(r);
            QColor fill = text;
            fill.setAlphaF(on.toBool() ? 0.9 : 0.22);
            painter->setPen(Qt::NoPen);
            painter->setBrush(fill);
            painter->drawPath(KisModernStyle::squircle(track, track.height() / 2));
            QColor knob = on.toBool() ? pal.color(QPalette::Window) : text;
            knob.setAlpha(on.toBool() ? 255 : 242);
            painter->setBrush(knob);
            painter->drawEllipse(QPointF(track.left() + (on.toBool() ? 24 : 10), track.center().y()), 7, 7);
            right = int(track.left()) - 10;
        }
        // the pin shows on the hovered row, when pinned, and always in touch mode
        if (index.data(PinnableRole).toBool()) {
            const bool pinned = index.data(PinnedRole).toBool();
            if (pinned || pointed || KisTouchMode::isActive()) {
                // pinned: upright, filled, on a tile; not: leaning, an outline
                QColor ink = text;
                ink.setAlphaF(pinned ? 0.95 : 0.45);
                if (pinned) {
                    QColor tileFill = text;
                    tileFill.setAlphaF(0.12);
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(tileFill);
                    painter->drawPath(KisModernStyle::squircle(QRectF(pinRect(r)).adjusted(-4, -4, 4, 4), KisModernStyle::cornerRadius));
                }
                KisStudioFind::paintPin(painter, pinRect(r), ink, pinned);
            }
            right = pinRect(r).left() - 8;
        }

        // the shortcut as a key cap, as in menus; clicking it records a new one
        using KeyCap = KisModernStyle::KeyCap;
        const QString shortcut = KisModernStyle::keyCapText(index.data(ShortcutRole).toString());
        const bool editable = index.data(ShortcutEditableRole).toBool();
        KeyCap state = KeyCap::Shown;
        bool shown = !shortcut.isEmpty();
        if (index.data(RecordingRole).toBool()) {
            state = KeyCap::Recording;
            shown = true;
        } else if (!shortcut.isEmpty()) {
            state = pointed && editable ? KeyCap::Pointed : KeyCap::Shown;
        } else if (pointed && editable) {
            state = KeyCap::Add;
            shown = true;
        }
        if (shown) {
            const QRectF cap = shortcutCapRect(index, r, option.font, state);
            KisModernStyle::drawKeyCap(painter, cap, KisModernStyle::keyCapFont(option.font), shortcut, pal, state);
            right = int(cap.left()) - 12;
        }

        painter->setFont(option.font);
        painter->setPen(text);
        const QString title = index.data(Qt::DisplayRole).toString();
        const int left = int(tile.right()) + 12;
        const QFontMetrics titleMetrics(option.font);
        const QString elidedTitle = titleMetrics.elidedText(title, Qt::ElideRight, right - left);
        painter->drawText(QRect(left, r.top(), right - left, r.height()), Qt::AlignVCenter, elidedTitle);

        const QString detail = index.data(DetailRole).toString();
        const int detailLeft = left + titleMetrics.horizontalAdvance(elidedTitle) + 10;
        if (!detail.isEmpty() && detailLeft < right - 30) {
            QFont font = option.font;
            font.setPointSizeF(font.pointSizeF() * 0.92);
            painter->setFont(font);
            painter->setPen(dim);
            const QString elided = QFontMetrics(font).elidedText(detail, Qt::ElideRight, right - detailLeft);
            painter->drawText(QRect(detailLeft, r.top(), right - detailLeft, r.height()), Qt::AlignVCenter, elided);
        }

        painter->restore();
    }
};

constexpr int glassShadowMargin = 18;

constexpr int maxResults = 40;

} // namespace

struct KisStudioFind::Private
{
    KisMainWindow *mainWindow {nullptr};
    std::function<void(QDockWidget *)> openPanel;
    std::function<void(const QString &cardId)> openSettings;

    QLineEdit *edit {nullptr};
    QListView *list {nullptr};
    QStandardItemModel *model {nullptr};
    QPoint dragStart;
    QPersistentModelIndex dragIndex;
    /// Set while Find is used as a chooser (see pick())
    std::function<void(const QString &key)> picker;
    QString pickPrefix; ///< while picking, only keys with this prefix are offered
    std::function<bool(const QString &key)> isOnTools;
    std::function<void(const QString &key, bool on)> setOnTools;
    QPersistentModelIndex pinPress;
    QPersistentModelIndex switchPress;
    /// The row whose key cap is recording a shortcut
    QPersistentModelIndex recording;
    bool capPress {false};
    /// Commands only exist once the GUI is built, so the index is rebuilt when these counts change
    int indexedClients {-1};
    int indexedActions {-1};
    /// A theme was applied since: the icons are the old theme's
    bool themeChanged {false};
    QString placeholder;

    int clientCount() const
    {
        return mainWindow->guiFactory() ? mainWindow->guiFactory()->clients().size() : 0;
    }
    bool isStale() const
    {
        return entries.isEmpty() || indexedClients != clientCount() || indexedActions != mainWindow->actionCollection()->count()
               || themeChanged;
    }

    QVector<Entry> entries;
    /// Where each key's first entry is, for item() and run(): the rail and the Keys page ask for hundreds
    QHash<QString, int> byKey;
    /// The brushes' entries, kept until the presets or their tags change: each one's tags are a query of their own
    QVector<Entry> brushes;
    bool brushesStale {true};
    bool watchingBrushes {false};
    QHash<QString, Usage> usage;
    /// Window buttons without an action of their own, by key, with the hidden action holding their shortcut
    struct Button {
        QPointer<QAbstractButton> button;
        QPointer<QAction> action;
        QString title;
        QString where;
    };
    QHash<QString, Button> buttons;

    void loadUsage()
    {
        usage.clear();
        const QStringList stored = KisConfig(true).readEntry<QStringList>(QStringLiteral("StudioFindUsage"));
        Q_FOREACH (const QString &line, stored) {
            // "key|count|time"; the key may contain '|' itself (brush names), so split at the last two
            const int second = line.lastIndexOf(QLatin1Char('|'));
            const int first = second > 0 ? line.lastIndexOf(QLatin1Char('|'), second - 1) : -1;
            if (first > 0) {
                usage.insert(line.left(first), {line.mid(first + 1, second - first - 1).toDouble(), line.mid(second + 1).toLongLong()});
            }
        }
    }

    void recordUse(const QString &key)
    {
        Usage &u = usage[key];
        u.count = u.countNow() + 1;
        u.lastUsed = QDateTime::currentSecsSinceEpoch();

        // keep only the 200 most recent
        QVector<QPair<QString, Usage>> sorted;
        for (auto it = usage.begin(); it != usage.end(); ++it) {
            sorted.append(qMakePair(it.key(), it.value()));
        }
        std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) {
            return a.second.lastUsed > b.second.lastUsed;
        });
        QStringList stored;
        for (int i = 0; i < sorted.size() && i < 200; i++) {
            stored << QStringLiteral("%1|%2|%3").arg(sorted[i].first).arg(sorted[i].second.count, 0, 'g', 4).arg(sorted[i].second.lastUsed);
        }
        KisSettingsRegistry::writeLater(QStringLiteral("StudioFindUsage"), stored);
    }

    /// Results used often rank higher within their match class; the uses fade (usesFadeDays), so recent ones count most
    qreal frecency(const QString &key) const
    {
        const auto it = usage.constFind(key);
        if (it == usage.constEnd()) {
            return 0.0;
        }
        return 6.0 * std::log2(1.0 + it->countNow());
    }
};

KisStudioFind::KisStudioFind(KisMainWindow *mainWindow)
    // not Qt::Popup on Windows, where translucent popups get a black background (see KisStudioGlass::popupWindowType)
    : QFrame(mainWindow, KisStudioGlass::popupWindowType() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
    , d(new Private)
{
    d->mainWindow = mainWindow;
    // once the window has the new theme's icons, after its palette: the rail asks again then
    connect(mainWindow, &KisMainWindow::themeChanged, this, [this]() { d->themeChanged = true; });
    setAttribute(Qt::WA_TranslucentBackground, KisStudioGlass::seeThroughWindows());
    new KisPopupCloser(this);
    setObjectName(QStringLiteral("studioFind"));

    auto *layout = new QVBoxLayout(this);
    const int shadowMargin = KisStudioGlass::shadowMargin(this, glassShadowMargin);
    layout->setContentsMargins(shadowMargin + 8, shadowMargin + 8, shadowMargin + 8, shadowMargin + 8);
    layout->setSpacing(KisModernStyle::space2);

    d->edit = new QLineEdit(this);
    d->edit->setPlaceholderText(i18nc("@info:placeholder", "Find anything, or > for commands"));
    d->edit->setClearButtonEnabled(false);
    d->edit->setMinimumHeight(36);
    QFont editFont = d->edit->font();
    editFont.setPointSizeF(editFont.pointSizeF() * 1.12);
    d->edit->setFont(editFont);
    d->edit->setTextMargins(6, 0, 6, 0);
    d->edit->installEventFilter(this);
    layout->addWidget(d->edit);

    d->model = new QStandardItemModel(this);
    d->list = new QListView(this);
    d->list->setModel(d->model);
    d->list->setItemDelegate(new FindDelegate(d->list));
    d->list->setFrameShape(QFrame::NoFrame);
    d->list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    d->list->viewport()->installEventFilter(this);
    d->list->setSelectionMode(QAbstractItemView::SingleSelection);
    d->list->setMouseTracking(true);
    d->list->setFocusPolicy(Qt::NoFocus);
    d->list->viewport()->setAutoFillBackground(false);
    d->list->setAutoFillBackground(false);
    layout->addWidget(d->list);

    connect(d->edit, &QLineEdit::textChanged, this, &KisStudioFind::updateResults);
    // an image's picture is read on a thread the first time it is asked for
    connect(KisRecentFileIconCache::instance(), &KisRecentFileIconCache::fileIconChanged, this, [this](const QUrl &url, const QIcon &icon) {
        const QString key = QStringLiteral("image:") + url.toLocalFile();
        for (Entry &entry : d->entries) {
            if (entry.key == key) entry.icon = icon;
        }
        for (int row = 0; row < d->model->rowCount(); row++) {
            QStandardItem *item = d->model->item(row);
            const int index = item->data(EntryRole).toInt();
            if (!item->data(HeaderRole).toBool() && index >= 0 && index < d->entries.size() && d->entries[index].key == key) item->setIcon(icon);
        }
    });
    connect(d->list, &QListView::clicked, this, [this](const QModelIndex &index) { runRow(index.row()); });
    connect(d->list, &QListView::entered, this, [this](const QModelIndex &index) {
        if (!index.data(HeaderRole).toBool()) {
            d->list->setCurrentIndex(index);
        }
    });
}

KisStudioFind::~KisStudioFind() = default;

void KisStudioFind::setSettingsOpener(std::function<void(const QString &cardId)> opener)
{
    d->openSettings = std::move(opener);
}

void KisStudioFind::setPanelOpener(std::function<void(QDockWidget *)> opener)
{
    d->openPanel = std::move(opener);
}

void KisStudioFind::setTools(std::function<bool(const QString &key)> isOnTools, std::function<void(const QString &key, bool on)> setOnTools)
{
    d->isOnTools = std::move(isOnTools);
    d->setOnTools = std::move(setOnTools);
}

bool KisStudioFind::canPin() const
{
    return d->isOnTools && d->setOnTools;
}

bool KisStudioFind::isPinned(const QString &key) const
{
    return d->isOnTools && d->isOnTools(key);
}

void KisStudioFind::setPinned(const QString &key, bool on)
{
    if (d->setOnTools) d->setOnTools(key, on);
}

void KisStudioFind::paintPin(QPainter *painter, const QRectF &rect, const QColor &ink, bool pinned)
{
    painter->save();
    painter->translate(rect.center());
    if (!pinned) painter->rotate(45);
    QPen pen(ink, 1.3);
    pen.setJoinStyle(Qt::RoundJoin);
    pen.setCapStyle(Qt::RoundCap);
    painter->setPen(pen);
    painter->setBrush(pinned ? ink : Qt::NoBrush);
    // head, collar and needle
    QPainterPath head;
    head.addPath(KisModernStyle::squircle(QRectF(-3.2, -7.0, 6.4, 6.0), 1.2));
    painter->drawPath(head);
    painter->drawLine(QPointF(-5.5, -1.0), QPointF(5.5, -1.0));
    painter->drawLine(QPointF(0, -1.0), QPointF(0, 6.5));
    painter->restore();
}

void KisStudioFind::pick(const QString &placeholder, std::function<void(const QString &key)> picked, const QString &keyPrefix)
{
    open();
    d->picker = std::move(picked);
    d->pickPrefix = keyPrefix;
    d->edit->setPlaceholderText(placeholder);
    updateResults();
}

void KisStudioFind::open(const QString &text)
{
    d->picker = nullptr;
    d->pickPrefix.clear();
    if (d->placeholder.isNull()) {
        d->placeholder = d->edit->placeholderText();
    }
    d->edit->setPlaceholderText(d->placeholder);
    d->loadUsage();
    rebuildIndex();
    d->edit->setText(text);
    updateResults();
    adjustGeometry();
    KisStudioMotion::showFaded(this);
    raise();
    activateWindow();
    d->edit->setFocus();
}

void KisStudioFind::rebuildIndex()
{
    d->entries.clear();
    d->indexedClients = d->clientCount();
    d->indexedActions = d->mainWindow->actionCollection()->count();
    d->themeChanged = false;
    // attach the aliases once every source has added its entries
    auto attachAliases = qScopeGuard([this]() {
        static const QHash<QString, QStringList> aliases = aliasTable();
        static const QRegularExpression blending(QStringLiteral("blend|smudge|smear"), QRegularExpression::CaseInsensitiveOption);
        const QStringList blendWords = i18nc("@info find aliases, comma separated", "smudge, smear, blend").split(QLatin1Char(','));
        for (Entry &entry : d->entries) {
            entry.aliases = aliases.value(entry.key);
            if (entry.kind == Kind::Brush && blending.match(entry.title).hasMatch()) {
                for (const QString &word : blendWords) {
                    entry.aliases << word.trimmed();
                }
            }
        }
        d->byKey.clear();
        for (int i = 0; i < d->entries.size(); i++) {
            const QString &key = d->entries[i].key;
            if (!key.isEmpty() && !d->byKey.contains(key)) d->byKey.insert(key, i);
        }
    });
    KisMainWindow *mainWindow = d->mainWindow;
    KisViewManager *viewManager = mainWindow->viewManager();

    // tools
    QSet<QString> toolIds;
    Q_FOREACH (KoToolFactoryBase *factory, KoToolRegistry::instance()->values()) {
        const QString id = factory->id();
        toolIds.insert(id);
        // the shape tool draws both; Line draws straight lines, polylines by bending, Shape's Sides polygons; brushes
        // do calligraphy and freehand paths
        static const QSet<QString> covered = {QStringLiteral("KritaShape/KisToolRectangle"), QStringLiteral("KritaShape/KisToolEllipse"),
                                              QStringLiteral("KritaShape/KisToolLine"), QStringLiteral("KisToolPolygon"),
                                              QStringLiteral("KisToolPolyline"), QStringLiteral("KisToolPencil"),
                                              QStringLiteral("KarbonCalligraphyTool"),
                                              // a tap of the lasso takes an area or a color
                                              QStringLiteral("KisToolSelectContiguous"), QStringLiteral("KisToolSelectSimilar"),
                                              // Transform moves too, and is named Move
                                              QStringLiteral("KritaTransform/KisToolMove")};
        if (covered.contains(id)) continue;
        if (id == QLatin1String("KisAssistantTool")) {
            // no tool in Studio: its button's panel lays guides, with symmetry and the grid
            d->entries.append({KisStudioItems::symmetryKey(), Kind::Tool, i18nc("symmetry, rulers, perspective and the grid", "Guides"),
                               QString(), factory->section(), QString(), KisIconUtils::loadIcon(QStringLiteral("studio_guides")),
                               [mainWindow]() { KisStudioGuides::open(mainWindow); }});
            continue;
        }
        QAction *action = mainWindow->actionCollection()->action(id);
        const QString shortcut = action ? action->shortcut().toString(QKeySequence::NativeText) : QString();
        d->entries.append({QStringLiteral("tool:") + id, Kind::Tool,
                           KisStudioToolRail::toolName(factory), QString(),
                           factory->section(), shortcut, KisIconUtils::loadIcon(factory->iconName()),
                           [id]() { KisStudioTools::switchTo(id); }});
        d->entries.last().action = action;
    }

    // the rail's slots, on the strip or not; a slot named like a tool is that tool's
    if (auto *rail = mainWindow->findChild<KisStudioToolRail *>()) {
        QSet<QString> toolTitles;
        Q_FOREACH (const Entry &entry, d->entries) {
            if (entry.kind == Kind::Tool) toolTitles.insert(entry.title);
        }
        QPointer<KisStudioToolRail> railPointer = rail;
        Q_FOREACH (const KisStudioToolRail::SlotEntry &slot, rail->slotEntries()) {
            if (toolTitles.contains(slot.title)) continue;
            d->entries.append({QStringLiteral("slot:") + slot.id, Kind::Tool, slot.title, QString(), QString(), QString(), slot.icon,
                               [railPointer, id = slot.id]() {
                                   if (railPointer) railPointer->pickSlot(id);
                               }});
        }
    }

    // the shape tool's shapes, each drawing at once
    const QColor ink = mainWindow->palette().color(QPalette::ButtonText);
    Q_FOREACH (const KisSuperellipse::Preset &preset, KisSuperellipse::presets()) {
        const KisSuperellipse::Look look = preset.look;
        d->entries.append({KisSuperellipse::keyOf(look), Kind::Tool, preset.name, i18nc("find detail: a shape the shape tool draws", "Shape"),
                           QString(), QString(), QIcon(), [look]() { KisSuperellipse::draw(look); }});
        d->entries.last().makeIcon = [look, ink]() { return KisSuperellipse::iconOf(look, ink); };
    }

    // each command's menu path, shown as its detail
    QHash<QAction *, QString> menuPaths;
    QSet<QAction *> hiddenWithMenu;
    std::function<void(QMenu *, const QString &)> walk = [&](QMenu *menu, const QString &path) {
        Q_FOREACH (QAction *action, menu->actions()) {
            if (action->menu()) {
                // a menu the layout took out takes what is only in it along (the toolbars' list)
                if (!action->isVisible()) {
                    Q_FOREACH (QAction *inside, action->menu()->actions()) {
                        if (!menuPaths.contains(inside)) hiddenWithMenu.insert(inside);
                    }
                    continue;
                }
                walk(action->menu(), path.isEmpty() ? plainText(action->text()) : path + QStringLiteral(" › ") + plainText(action->text()));
            } else if (!menuPaths.contains(action)) {
                menuPaths.insert(action, path);
            }
        }
    };
    Q_FOREACH (QAction *top, mainWindow->menuBar()->actions()) {
        if (top->menu()) {
            walk(top->menu(), plainText(top->text()));
        }
    }

    // effects come from the filter registry, which knows their category
    QSet<QString> filterActions;
    Q_FOREACH (const QString &filterId, KisFilterRegistry::instance()->keys()) {
        KisFilterSP filter = KisFilterRegistry::instance()->value(filterId);
        const QString actionName = QStringLiteral("krita_filter_") + filterId;
        QAction *action = mainWindow->actionCollection()->action(actionName);
        if (!action) {
            Q_FOREACH (KisKXMLGUIClient *client, mainWindow->guiFactory()->clients()) {
                if (client && client->actionCollection() && (action = client->actionCollection()->action(actionName))) {
                    break;
                }
            }
        }
        if (!filter || !action) {
            continue;
        }
        filterActions.insert(actionName);
        if (KisRetiredEffects::isRetired(filterId)) continue;
        QPointer<QAction> target = action;
        // "Burn..." is Burn: an effect opens on the canvas, there is no dialog to announce
        QString effectName = KisSentenceCase::of(plainText(filter->name())).trimmed();
        while (effectName.endsWith(QLatin1Char('.')) || effectName.endsWith(QChar(0x2026))) effectName.chop(1);
        d->entries.append({QStringLiteral("effect:") + filterId, Kind::Effect, effectName,
                           KisSentenceCase::of(filter->menuCategory().name()), QStringLiteral("filter"),
                           action->shortcut().toString(QKeySequence::NativeText),
                           action->icon().isNull() ? KisIconUtils::loadIcon(QStringLiteral("studio_effects")) : action->icon(),
                           [target, filterId, view = QPointer<KisViewManager>(viewManager)]() {
                               if (target && target->isEnabled()) target->trigger();
                               else addEffectMask(view, filterId);
                           }});
        d->entries.last().action = action;
    }

    // the layer's styles, which follow its paint
    Q_FOREACH (const QString &id, KisStudioLayerStyles::effectIds()) {
        const int kind = KisStudioLayerStyles::kindOf(id);
        d->entries.append({QStringLiteral("effect:") + id, Kind::Effect, KisStudioLayerStyles::nameOf(kind),
                           i18nc("@item what an effect belongs to", "Layer style"), QStringLiteral("filter"), QString(),
                           KisIconUtils::loadIcon(QStringLiteral("studio_effects")), [kind, view = QPointer<KisViewManager>(viewManager)]() {
                               KisLayerSP layer = view ? view->activeLayer() : KisLayerSP();
                               if (layer) KisStudioLayerStyles::open(view, layer, kind);
                           }});
    }

    // all other commands, from every action collection
    QSet<QAction *> seen;
    Q_FOREACH (KisKXMLGUIClient *client, mainWindow->guiFactory()->clients()) {
        if (!client || !client->actionCollection()) {
            continue;
        }
        Q_FOREACH (QAction *action, client->actionCollection()->actions()) {
            const QString name = action->objectName();
            const QString text = plainText(action->text());
            // every KisAction is a QWidgetAction; skip only those with a widget (toolbar sliders, spacers)
            auto *widgetAction = qobject_cast<QWidgetAction *>(action);
            // a hidden action is one the layout took out (classic-only toolbars, styles…)
            if (seen.contains(action) || text.isEmpty() || action->isSeparator() || action->menu() || !action->isVisible()
                || (hiddenWithMenu.contains(action) && !menuPaths.contains(action))
                || (widgetAction && widgetAction->defaultWidget()) || toolIds.contains(name) || filterActions.contains(name)) {
                continue;
            }
            seen.insert(action);
            QPointer<QAction> target = action;
            // the commands Find offers at first need a picture; Krita has none for these
            static const QHash<QString, QString> pictures = {{QStringLiteral("imagesize"), QStringLiteral("studio_transform")},
                                                             {QStringLiteral("canvassize"), QStringLiteral("studio_crop")}};
            const QIcon icon = action->icon().isNull() && pictures.contains(name) ? KisIconUtils::loadIcon(pictures.value(name)) : action->icon();
            d->entries.append({QStringLiteral("action:") + name, Kind::Command, text, menuPaths.value(action),
                               plainText(action->toolTip()), action->shortcut().toString(QKeySequence::NativeText),
                               icon,
                               [target]() { if (target && target->isEnabled()) target->trigger(); }});
            d->entries.last().action = action;
        }
    }

    // window buttons without an action: findable, pinnable, and able to get a shortcut
    registerButtons();
    for (auto it = d->buttons.constBegin(); it != d->buttons.constEnd(); ++it) {
        if (!it->button || !it->action) continue;
        const QString key = it.key();
        QPointer<QAction> action = it->action;
        QIcon icon = it->button->icon();
        if (auto *stretched = dynamic_cast<KisStretchedIconButton *>(it->button.data())) icon = stretched->stretchedIcon();
        if (icon.isNull()) icon = KisIconUtils::loadIcon(QStringLiteral("hamburger_menu_dots"));
        d->entries.append({key, Kind::Command, it->title, it->where, QStringLiteral("button"),
                           it->action->shortcut().toString(QKeySequence::NativeText), icon,
                           [action]() { if (action) action->trigger(); }});
        d->entries.last().action = it->action;
    }

    // panels
    Q_FOREACH (QDockWidget *dock, mainWindow->dockWidgets()) {
        if (KisStudioPanelPicker::isRetired(dock->objectName()) || dock->property("studioSpare").toBool()) continue;
        QPointer<QDockWidget> target = dock;
        d->entries.append({QStringLiteral("panel:") + dock->objectName(), Kind::Panel, dock->windowTitle(),
                           QString(), QStringLiteral("docker panel"), QString(),
                           dock->property("studioIcon").isValid() ? dock->property("studioIcon").value<QIcon>() : dock->windowIcon(),
                           [this, target]() {
                               if (!target) return;
                               if (d->openPanel) {
                                   d->openPanel(target);
                               } else {
                                   target->show();
                                   target->raise();
                               }
                           }});
        d->entries.last().action = dock->toggleViewAction();
    }

    // brushes, read from the model so that only a chosen preset gets loaded; thumbnails are slow to decode, so made on demand
    KisPaintOpPresetResourceServer *presetServer = KisResourceServerProvider::instance()->paintOpPresetServer();
    if (presetServer && !d->watchingBrushes) {
        d->watchingBrushes = true;
        const QList<QAbstractItemModel *> models{static_cast<QAbstractItemModel *>(presetServer->resourceModel()),
                                                 KisResourceModelProvider::tagResourceModel(ResourceType::PaintOpPresets)};
        Q_FOREACH (QAbstractItemModel *model, models) {
            if (!model) continue;
            auto stale = [this]() { d->brushesStale = true; };
            connect(model, &QAbstractItemModel::modelReset, this, stale);
            connect(model, &QAbstractItemModel::layoutChanged, this, stale);
            connect(model, &QAbstractItemModel::rowsInserted, this, stale);
            connect(model, &QAbstractItemModel::rowsRemoved, this, stale);
            connect(model, &QAbstractItemModel::dataChanged, this, stale);
        }
    }
    if (presetServer && d->brushesStale) {
        d->brushesStale = false;
        d->brushes.clear();
        std::swap(d->entries, d->brushes);
        KisResourceModel *model = presetServer->resourceModel();
        for (int row = 0; row < model->rowCount(); row++) {
            const QModelIndex index = model->index(row, 0);
            const QString name = index.data(Qt::UserRole + KisAbstractResourceModel::Name).toString();
            const QString md5 = index.data(Qt::UserRole + KisAbstractResourceModel::MD5).toString();
            const int resourceId = index.data(Qt::UserRole + KisAbstractResourceModel::Id).toInt();
            if (KisStudioBrushPicker::isReplaced(index.data(Qt::UserRole + KisAbstractResourceModel::Filename).toString())) continue;
            const QString title = KisStudioBrushPicker::title(name);
            d->entries.append({QStringLiteral("brush:") + name, Kind::Brush, title, QString(),
                               index.data(Qt::UserRole + KisAbstractResourceModel::Tags).toStringList().join(QLatin1Char(' ')),
                               QString(), QIcon(),
                               [viewManager, md5, name]() {
                                   KisPaintOpPresetSP preset = KisResourceServerProvider::instance()->paintOpPresetServer()->resource(md5, QString(), name);
                                   if (!preset || !viewManager) return;
                                   // through the paintop box, which switches the editors to the brush's engine
                                   KisStudioTools::brushPicked(viewManager->mainWindow());
                                   if (KisPaintopBox *box = viewManager->paintOpBox()) {
                                       box->resourceSelected(preset);
                                   } else if (viewManager->canvasResourceProvider()) {
                                       viewManager->canvasResourceProvider()->setPaintOpPreset(preset);
                                   }
                               }});
            // made once for the kept brushes, not again for each opening's copy of them
            auto made = QSharedPointer<QIcon>::create();
            d->entries.last().makeIcon = [resourceId, made]() {
                if (!made->isNull()) return *made;
                KisPaintOpPresetResourceServer *server = KisResourceServerProvider::instance()->paintOpPresetServer();
                if (!server) return QIcon();
                // look up by id: the model may have been reset since
                const QModelIndex index = server->resourceModel()->indexForResourceId(resourceId);
                *made = QIcon(QPixmap::fromImage(index.data(Qt::UserRole + KisAbstractResourceModel::Thumbnail).value<QImage>()));
                return *made;
            };
        }
        std::swap(d->entries, d->brushes);
    }
    d->entries += d->brushes;

    // patterns and gradients, made current when picked (so they can be pinned to the rail too); thumbnails on demand
    auto addResources = [&](KisResourceModel *model, Kind kind, const QString &prefix, const QString &keywords,
                            std::function<void(KisCanvasResourceProvider *, KoResourceSP)> use) {
        if (!model) return;
        for (int row = 0; row < model->rowCount(); row++) {
            const QModelIndex index = model->index(row, 0);
            const QString name = index.data(Qt::UserRole + KisAbstractResourceModel::Name).toString();
            const int resourceId = index.data(Qt::UserRole + KisAbstractResourceModel::Id).toInt();
            if (name.isEmpty()) continue;
            d->entries.append({prefix + name, kind, name, QString(),
                               keywords + QLatin1Char(' ') + index.data(Qt::UserRole + KisAbstractResourceModel::Tags).toStringList().join(QLatin1Char(' ')),
                               QString(), QIcon(),
                               [viewManager, model = QPointer<KisResourceModel>(model), resourceId, use]() {
                                   if (!viewManager || !model || !viewManager->canvasResourceProvider()) return;
                                   if (KoResourceSP resource = model->resourceForId(resourceId)) use(viewManager->canvasResourceProvider(), resource);
                               }});
            d->entries.last().makeIcon = [model = QPointer<KisResourceModel>(model), resourceId]() {
                if (!model) return QIcon();
                const QModelIndex index = model->indexForResourceId(resourceId);
                return QIcon(QPixmap::fromImage(index.data(Qt::UserRole + KisAbstractResourceModel::Thumbnail).value<QImage>()));
            };
        }
    };
    if (auto *server = KoResourceServerProvider::instance()->patternServer()) {
        addResources(server->resourceModel(), Kind::Pattern, QStringLiteral("pattern:"), QStringLiteral("pattern texture"),
                     [](KisCanvasResourceProvider *resources, KoResourceSP resource) { resources->slotPatternActivated(resource); });
    }
    if (auto *server = KoResourceServerProvider::instance()->gradientServer()) {
        addResources(server->resourceModel(), Kind::Gradient, QStringLiteral("gradient:"), QStringLiteral("gradient ramp"),
                     [](KisCanvasResourceProvider *resources, KoResourceSP resource) { resources->slotGradientActivated(resource); });
    }

    // brush blend modes
    const auto ops = KoCompositeOpRegistry::instance().getCompositeOps();
    for (auto it = ops.constBegin(); it != ops.constEnd(); ++it) {
        const QString opId = it.value().id();
        if (KoMixing::isLayerOnly(opId) || KoMixing::isRetired(opId)) continue;
        d->entries.append({QStringLiteral("blend:") + opId, Kind::BlendMode, it.value().name(),
                           i18nc("find result detail", "Brush blend mode · %1", it.key().name()),
                           QStringLiteral("blending mode composite"), QString(),
                           KisIconUtils::loadIcon(QStringLiteral("hamburger_menu_dots")),
                           [viewManager, opId]() {
                               if (viewManager && viewManager->canvasResourceProvider()) {
                                   viewManager->canvasResourceProvider()->setCurrentCompositeOp(opId);
                               }
                           }});
    }

    // layers of the current image, each with its picture and the groups it is in
    if (viewManager && mainWindow->activeView() && mainWindow->activeView()->image()) {
        KisNodeSP root = mainWindow->activeView()->image()->rootLayer();
        QPointer<KisNodeManager> nodes = viewManager->nodeManager();
        KisLayerUtils::recursiveApplyNodes(root, [this, root, nodes](KisNodeSP node) {
            if (node == root) return;
            QStringList groups;
            for (KisNodeSP parent = node->parent(); parent && parent != root; parent = parent->parent()) groups.prepend(parent->name());
            KisNodeWSP target = node;
            Entry entry{QString(), Kind::Layer, node->name(), groups.join(QStringLiteral(" › ")), QStringLiteral("layer"),
                        QString(), QIcon(),
                        [target, nodes]() {
                            if (target && nodes) nodes->slotNonUiActivatedNode(KisNodeSP(target));
                        }};
            entry.picture = true;
            entry.makeIcon = [target]() {
                return target ? QIcon(QPixmap::fromImage(KisNodeSP(target)->createThumbnail(80, 80, Qt::KeepAspectRatio))) : QIcon();
            };
            d->entries.append(entry);
        });
    }

    // recent images, ranked by how recently each was opened; their pictures come from the start page's cache
    {
        const QList<QUrl> recent = KisRecentFilesManager::instance()->recentUrlsLatestFirst();
        QString open;
        if (mainWindow->activeView() && mainWindow->activeView()->document()) open = mainWindow->activeView()->document()->localFilePath();
        QPointer<KisMainWindow> window = mainWindow;
        for (int i = 0; i < recent.size(); i++) {
            const QUrl url = recent[i];
            const QString path = url.toLocalFile();
            if (path.isEmpty() || path == open) continue;
            const QFileInfo info(path);
            Entry entry{QStringLiteral("image:") + path, Kind::Image, info.completeBaseName(), info.dir().dirName(),
                        QStringLiteral("image file document open recent"), QString(), QIcon(),
                        [window, path]() {
                            if (window) window->openDocument(path, KisMainWindow::None);
                        }};
            entry.picture = true;
            entry.bias = 4.0 * (1.0 - qreal(i) / recent.size());
            entry.makeIcon = [url]() { return KisRecentFileIconCache::instance()->getOrQueueFileIcon(url); };
            d->entries.append(entry);
        }
    }

    // settings cards; boolean ones can be toggled right in their row
    Q_FOREACH (const KisStudioSettings::CardInfo &card, KisStudioSettings::cardInfos()) {
        QPointer<KisStudioFind> self = this;
        const QString id = card.id;
        const QString key = QStringLiteral("settings:") + card.id + (card.toggleId.isEmpty() ? QString() : QStringLiteral("/") + card.toggleId);
        Entry entry{key, Kind::Setting, card.title, card.section,
                    card.keywords + QStringLiteral(" settings preferences configure"), QString(),
                    KisIconUtils::loadIcon(QStringLiteral("studio_settings")),
                    [self, id]() { if (self && self->d->openSettings) self->d->openSettings(id); }};
        entry.toggleId = card.toggleId;
        d->entries.append(entry);
    }

    // workspaces
    if (KoResourceServer<KisWorkspaceResource> *server = KisResourceServerProvider::instance()->workspaceServer()) {
        KisResourceModel *model = server->resourceModel();
        for (int row = 0; row < model->rowCount(); row++) {
            const QModelIndex index = model->index(row, 0);
            const QString name = index.data(Qt::UserRole + KisAbstractResourceModel::Name).toString();
            const QString md5 = index.data(Qt::UserRole + KisAbstractResourceModel::MD5).toString();
            QPointer<KisMainWindow> window = mainWindow;
            d->entries.append({QStringLiteral("workspace:") + name, Kind::Workspace, name, QString(),
                               QStringLiteral("layout"), QString(), QIcon(),
                               [window, md5, name]() {
                                   KisWorkspaceResourceSP workspace = KisResourceServerProvider::instance()->workspaceServer()->resource(md5, QString(), name);
                                   if (window && workspace) {
                                       window->restoreWorkspace(workspace);
                                   }
                               }});
        }
    }
}

void KisStudioFind::appendResult(int index, const QString &detail)
{
    const Entry &entry = d->entries[index];
    auto *item = new QStandardItem(entry.shownIcon(), entry.title);
    item->setData(detail, DetailRole);
    item->setData(entry.shortcut, ShortcutRole);
    item->setData(!d->picker && entry.action && !entry.action->objectName().isEmpty(), ShortcutEditableRole);
    item->setData(index, EntryRole);
    item->setData(entry.picture, PictureRole);
    const bool pinnable = !d->picker && d->isOnTools && !entry.key.isEmpty()
        && (entry.kind == Kind::Tool || entry.kind == Kind::Command || entry.kind == Kind::Effect
            || entry.kind == Kind::Panel || entry.kind == Kind::Brush);
    item->setData(pinnable, PinnableRole);
    item->setData(pinnable && d->isOnTools(entry.key), PinnedRole);
    if (!entry.toggleId.isEmpty() && !d->picker) item->setData(KisSettingsRegistry::instance()->value(entry.toggleId).toBool(), SwitchRole);
    item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
    d->model->appendRow(item);
}

void KisStudioFind::appendHeader(const QString &title)
{
    auto *header = new QStandardItem(title);
    header->setData(true, HeaderRole);
    header->setFlags(Qt::NoItemFlags);
    d->model->appendRow(header);
}

void KisStudioFind::appendMessage(const QString &text)
{
    auto *message = new QStandardItem(text);
    message->setData(true, HeaderRole);
    message->setData(true, MessageRole);
    message->setFlags(Qt::NoItemFlags);
    d->model->appendRow(message);
}

void KisStudioFind::selectFirst()
{
    for (int row = 0; row < d->model->rowCount(); row++) {
        if (!d->model->item(row)->data(HeaderRole).toBool()) {
            d->list->setCurrentIndex(d->model->index(row, 0));
            break;
        }
    }
}

/// Ranked loosely, so a few letters of each word are enough. With nothing after ">", lists recent, most used, then all.
void KisStudioFind::updateCommands(const QString &query)
{
    auto detailOf = [this](int index) {
        const Entry &entry = d->entries[index];
        return entry.detail.isEmpty() || entry.kind != Kind::Command ? kindTitle(entry.kind) : entry.detail;
    };
    QVector<int> commands;
    for (int i = 0; i < d->entries.size(); i++) {
        if (isCommandKind(d->entries[i].kind) && !d->entries[i].key.isEmpty()) commands << i;
    }

    if (query.isEmpty()) {
        QVector<int> recent = commands;
        recent.erase(std::remove_if(recent.begin(), recent.end(), [this](int i) { return !d->usage.contains(d->entries[i].key); }),
                     recent.end());
        std::sort(recent.begin(), recent.end(), [this](int a, int b) {
            return d->usage.value(d->entries[a].key).lastUsed > d->usage.value(d->entries[b].key).lastUsed;
        });
        QVector<int> often = recent;
        recent.resize(qMin(recent.size(), 6));
        often.erase(std::remove_if(often.begin(), often.end(), [&recent](int i) { return recent.contains(i); }), often.end());
        std::sort(often.begin(), often.end(), [this](int a, int b) {
            return d->usage.value(d->entries[a].key).countNow() > d->usage.value(d->entries[b].key).countNow();
        });
        often.resize(qMin(often.size(), 6));
        if (!recent.isEmpty()) {
            appendHeader(i18nc("@title find results", "Recent"));
            Q_FOREACH (int index, recent) appendResult(index, detailOf(index));
        }
        if (!often.isEmpty()) {
            appendHeader(i18nc("@title find results", "Most used"));
            Q_FOREACH (int index, often) appendResult(index, detailOf(index));
        }
        // then everything to browse, under the menu each is in
        auto groupOf = [this](int index) {
            const Entry &entry = d->entries[index];
            const QString menu = entry.kind == Kind::Command ? entry.detail.section(QStringLiteral(" › "), 0, 0) : QString();
            return menu.isEmpty() ? kindTitle(entry.kind) : menu;
        };
        QMap<QString, QVector<int>> groups;
        Q_FOREACH (int index, commands) groups[groupOf(index)] << index;
        for (auto it = groups.begin(); it != groups.end(); ++it) {
            std::sort(it->begin(), it->end(), [this](int a, int b) {
                return d->entries[a].title.localeAwareCompare(d->entries[b].title) < 0;
            });
            appendHeader(it.key());
            Q_FOREACH (int index, *it) appendResult(index, detailOf(index));
        }
    } else {
        QVector<QPair<qreal, int>> scored;
        Q_FOREACH (int i, commands) {
            const Entry &entry = d->entries[i];
            // the menu path counts too: "new layer" finds Layer › New › Paint Layer
            QStringList path = entry.kind == Kind::Command ? entry.detail.split(QStringLiteral(" › "), Qt::SkipEmptyParts) : QStringList();
            const QString inMenu = path.isEmpty() ? QString() : path.last() + QLatin1Char(' ') + entry.title;
            const QString fullPath = path.isEmpty() ? QString() : path.join(QLatin1Char(' ')) + QLatin1Char(' ') + entry.title;
            qreal score = strictMatch(query, entry.title);
            Q_FOREACH (const QString &alias, entry.aliases) {
                const qreal viaAlias = strictMatch(query, alias);
                if (viaAlias >= 0.0) score = qMax(score, viaAlias - 8.0);
            }
            if (!inMenu.isEmpty()) {
                const qreal viaMenu = qMax(strictMatch(query, inMenu), strictMatch(query, fullPath) - 4.0);
                if (viaMenu >= 0.0) score = qMax(score, viaMenu - 4.0);
            }
            // otherwise fuzzy: a few letters of each word, in order
            bool loose = false;
            if (score < 0.0) {
                int fuzzy = 0;
                if (kfts::fuzzy_match(query, entry.title, fuzzy)) {
                    loose = true;
                    score = ranked(FuzzyMatch, fuzzy * 0.3 - 10, query);
                } else if (!inMenu.isEmpty() && (kfts::fuzzy_match(query, inMenu, fuzzy) || kfts::fuzzy_match(query, fullPath, fuzzy))) {
                    loose = true;
                    score = ranked(FuzzyMatch, fuzzy * 0.3 - 14, query);
                }
            }
            if (score >= 0.0 || loose) {
                scored.append({score + d->frecency(entry.key) + kindBias(entry.kind) + entry.bias, i});
            }
        }
        std::stable_sort(scored.begin(), scored.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
        if (scored.isEmpty()) {
            appendMessage(i18nc("@info find results", "No command “%1”", query));
        }
        for (int i = 0; i < scored.size() && i < 60; i++) {
            appendResult(scored[i].second, detailOf(scored[i].second));
        }
    }
    selectFirst();
    adjustGeometry();
}


/**
 * Gives each window button without an action of its own (panel buttons,
 * switches, options) a hidden action that clicks it, so it can be found like a
 * command and given a shortcut. Its key is its path: the panel, the named
 * widgets in between, and the button.
 */
void KisStudioFind::registerButtons()
{
    // tooltips show a button's shortcut after its name
    KisStudioTips::install([fallback = QPointer<KisStudioFind>(this)](QAbstractButton *button) {
        auto *tool = qobject_cast<QToolButton *>(button);
        if (tool && tool->defaultAction()) return tool->defaultAction()->shortcut();
        if (auto *own = qobject_cast<QAction *>(button->property("studioCardAction").value<QObject *>())) return own->shortcut();
        // the Find of the button's own window: each window installs this, the last one replacing the others
        QPointer<KisStudioFind> self = fallback;
        for (QWidget *w = button; w; w = w->parentWidget()) {
            if (auto *window = qobject_cast<KisMainWindow *>(w)) {
                if (window->studioFind()) self = window->studioFind();
                break;
            }
        }
        if (!self) return QKeySequence();
        // a button that runs one of the window's actions
        const QString runs = button->property("runsAction").toString();
        if (!runs.isEmpty()) {
            QAction *action = self->d->mainWindow->actionCollection()->action(runs);
            return action ? action->shortcut() : QKeySequence();
        }
        for (auto it = self->d->buttons.constBegin(); it != self->d->buttons.constEnd(); ++it) {
            if (it->button == button && it->action) return it->action->shortcut();
        }
        return QKeySequence();
    });
    KisMainWindow *mainWindow = d->mainWindow;
    // buttons of Krita's own actions are already indexed as commands
    QSet<QAction *> known;
    Q_FOREACH (QAction *action, mainWindow->actionCollection()->actions()) known.insert(action);
    if (mainWindow->guiFactory()) {
        Q_FOREACH (KisKXMLGUIClient *client, mainWindow->guiFactory()->clients()) {
            if (client && client->actionCollection()) {
                Q_FOREACH (QAction *action, client->actionCollection()->actions()) known.insert(action);
            }
        }
    }
    // a button keeps its key, and so its shortcut, when its text changes
    QHash<QAbstractButton *, QString> keyOf;
    for (auto it = d->buttons.constBegin(); it != d->buttons.constEnd(); ++it) {
        if (it->button) keyOf.insert(it->button, it.key());
    }
    static const QRegularExpression tags(QStringLiteral("<[^>]*>"));
    static const QRegularExpression cut(QStringLiteral("[:,.]"));
    static const QRegularExpression notInName(QStringLiteral("[^A-Za-z0-9_]"));

    Q_FOREACH (QAbstractButton *button, mainWindow->findChildren<QAbstractButton *>()) {
        auto *tool = qobject_cast<QToolButton *>(button);
        if (tool && tool->defaultAction() && known.contains(tool->defaultAction())) continue;
        auto *stretched = dynamic_cast<KisStretchedIconButton *>(button);
        if (stretched && known.contains(stretched->associatedAction())) continue;
        // a button that runs one of the window's actions is found as that action
        if (!button->property("runsAction").toString().isEmpty()) continue;
        // skip parts of compound widgets, Find itself, and the groups (their items are indexed already)
        bool skip = false;
        QDockWidget *dock = nullptr;
        QStringList path;
        for (QWidget *w = button->parentWidget(); w && w != mainWindow; w = w->parentWidget()) {
            if (qobject_cast<QAbstractSpinBox *>(w) || qobject_cast<QComboBox *>(w) || qobject_cast<QLineEdit *>(w)
                || qobject_cast<QTabBar *>(w) || qobject_cast<QScrollBar *>(w) || qobject_cast<QMenu *>(w)
                || w == this || w->objectName() == QLatin1String("studioGroupButtons") || w->inherits("KisStudioPicker")) {
                skip = true;
                break;
            }
            if (auto *asDock = qobject_cast<QDockWidget *>(w)) {
                dock = asDock;
                path.prepend(asDock->objectName());
                break;
            }
            if (!w->objectName().isEmpty() && !w->objectName().startsWith(QLatin1String("qt_"))) path.prepend(w->objectName());
        }
        // skip buttons hidden on purpose (replaced, or unused in this mode)
        if (skip || !button->isVisibleTo(dock ? static_cast<QWidget *>(dock) : static_cast<QWidget *>(mainWindow))) continue;
        // nor those of panels left out
        if (dock && KisStudioPanelPicker::isRetired(dock->objectName())) continue;

        // title: its text, else its tooltip's first line, cut at a colon, comma or period if long
        QString title = plainText(button->text());
        if (title.isEmpty()) {
            QString tip = button->toolTip();
            tip.remove(tags);
            tip = tip.section(QLatin1Char('\n'), 0, 0).trimmed();
            if (tip.size() > 48) tip = tip.section(cut, 0, 0);
            title = plainText(tip);
        }
        if (title.isEmpty()) title = plainText(button->accessibleName());
        if (title.isEmpty() || title.size() > 60) continue;

        QString key = keyOf.value(button);
        if (key.isEmpty()) {
            const QString base = QStringLiteral("button:") + path.join(QLatin1Char('/')) + QLatin1Char('/')
                + (button->objectName().isEmpty() ? title : button->objectName());
            key = base;
            for (int n = 1;; n++) {
                const auto other = d->buttons.constFind(key);
                if (other == d->buttons.constEnd() || !other->button || other->button == button) break;
                key = base + QLatin1Char('#') + QString::number(n);
            }
        }

        Private::Button &entry = d->buttons[key];
        entry.button = button;
        entry.title = title;
        entry.where = dock ? dock->windowTitle() : i18nc("find result detail: a button of the window, outside the panels", "Window");
        if (!entry.action) {
            QString name = key;
            name.replace(notInName, QStringLiteral("_"));
            auto *action = new QAction(title, mainWindow);
            action->setObjectName(QStringLiteral("studio_button_") + name);
            KisStudioShortcuts::restore(action);
            connect(action, &QAction::triggered, this, [this, key]() {
                QAbstractButton *button = d->buttons.value(key).button;
                if (!button || !button->isEnabled()) return;
                if (button->isVisible()) {
                    button->click();
                    return;
                }
                // in a closed panel: open the panel first, then click
                QDockWidget *dock = nullptr;
                for (QWidget *w = button->parentWidget(); w && !dock; w = w->parentWidget()) dock = qobject_cast<QDockWidget *>(w);
                if (dock && d->openPanel) {
                    d->openPanel(dock);
                    QPointer<QAbstractButton> later = button;
                    QTimer::singleShot(0, this, [later]() {
                        if (later && later->isVisible() && later->isEnabled()) later->click();
                    });
                }
            });
            mainWindow->addAction(action);
            entry.action = action;
        }
        entry.action->setText(title);
    }
}

void KisStudioFind::updateResults()
{
    d->model->clear();
    const QString query = d->edit->text().trimmed();
    if (!d->picker && query.startsWith(QLatin1Char('>'))) {
        updateCommands(query.mid(1).trimmed());
        return;
    }

    struct Scored {
        int entry;
        qreal score;
    };
    QVector<Scored> scored;
    const QStringList queryWords = query.split(QLatin1Char(' '), Qt::SkipEmptyParts);

    for (int i = 0; i < d->entries.size(); i++) {
        const Entry &entry = d->entries[i];
        if (d->picker && !d->pickPrefix.isEmpty() && !entry.key.startsWith(d->pickPrefix)) {
            continue;
        }
        auto frecency = [&]() { return entry.key.isEmpty() ? 0.0 : d->frecency(entry.key); };
        if (query.isEmpty() && d->picker) {
            if (entry.key.isEmpty()) continue;
            // tools, then the commands used, panels and effects; each group is sorted by title below
            qreal rank = 1.0;
            if (d->pickPrefix.isEmpty()) {
                if (entry.kind == Kind::Tool) rank = 4.0;
                else if (entry.kind == Kind::Command && frecency() > 0.0) rank = 3.0;
                else if (entry.kind == Kind::Panel) rank = 2.0;
                else if (entry.kind != Kind::Effect) continue;
            }
            scored.append({i, rank});
            continue;
        }
        if (query.isEmpty()) {
            const qreal used = frecency();
            // images have rows of their own
            if (used > 0.0 && entry.kind != Kind::Image) {
                scored.append({i, used});
            }
            continue;
        }

        qreal total = strictMatch(query, entry.title);
        Q_FOREACH (const QString &alias, entry.aliases) {
            // slightly below a match on the real name, which is what the result shows
            const qreal viaAlias = strictMatch(query, alias);
            if (viaAlias >= 0.0) {
                total = qMax(total, viaAlias - 8.0);
            }
        }
        if (total < 0.0) {
            // each query word must start a word of the name, aliases, keywords or detail; fuzzy matching
            // across words finds nonsense ("blur" in "tablet ... pressure")
            if (query.size() < 2 || !everyWordStarts(queryWords, entry.allWords())) {
                continue;
            }
            total = ranked(KeywordMatch, 0.0, query);
        }
        scored.append({i, total + frecency() + kindBias(entry.kind) + entry.bias});
    }

    // with few predictable matches, add typo-tolerant fuzzy ones (not for one or two letters, which match almost anything)
    if (query.size() >= 3 && scored.size() < 5) {
        QSet<int> have;
        Q_FOREACH (const Scored &s, scored) have.insert(s.entry);
        for (int i = 0; i < d->entries.size(); i++) {
            int score = 0;
            if (d->picker && !d->pickPrefix.isEmpty() && !d->entries[i].key.startsWith(d->pickPrefix)) {
                continue;
            }
            if (!have.contains(i) && kfts::fuzzy_match(query, d->entries[i].title, score)) {
                scored.append({i, ranked(FuzzyMatch, score * 0.3 - 20, query) + kindBias(d->entries[i].kind)});
            }
        }
    }

    const bool browsing = query.isEmpty() && d->picker;

    // empty query: recent items, document commands, then every effect and tool to scroll through
    if (query.isEmpty() && !d->picker) {
        std::sort(scored.begin(), scored.end(), [](const Scored &a, const Scored &b) { return a.score > b.score; });
        if (scored.size() > 8) {
            scored.resize(8);
        }
        if (!scored.isEmpty()) {
            appendHeader(i18nc("@title find results", "Recent"));
            Q_FOREACH (const Scored &s, scored) {
                appendResult(s.entry, kindTitle(d->entries[s.entry].kind));
            }
        }
        // the images opened last, to go back to one
        QVector<int> images;
        for (int i = 0; i < d->entries.size() && images.size() < 4; i++) {
            if (d->entries[i].kind == Kind::Image) images << i;
        }
        if (!images.isEmpty()) {
            appendHeader(kindTitle(Kind::Image));
            Q_FOREACH (int index, images) appendResult(index, d->entries[index].detail);
        }
        QVector<int> document;
        for (const char *name : {"file_new", "file_open", "file_save", "file_save_as", "file_export_file",
                                 "imagesize", "canvassize"}) {
            const QString key = QStringLiteral("action:") + QLatin1String(name);
            for (int i = 0; i < d->entries.size(); i++) {
                if (d->entries[i].key == key) {
                    document << i;
                    break;
                }
            }
        }
        if (!document.isEmpty()) {
            appendHeader(i18nc("@title find results", "Document"));
            Q_FOREACH (int index, document) {
                appendResult(index, QString());
            }
        }
        for (Kind kind : {Kind::Effect, Kind::Tool}) {
            QVector<int> all;
            for (int i = 0; i < d->entries.size(); i++) {
                if (d->entries[i].kind == kind && !d->entries[i].key.isEmpty()) all << i;
            }
            std::sort(all.begin(), all.end(), [this](int a, int b) {
                return d->entries[a].title.localeAwareCompare(d->entries[b].title) < 0;
            });
            appendHeader(kindTitle(kind));
            Q_FOREACH (int index, all) {
                appendResult(index, d->entries[index].detail);
            }
        }
        selectFirst();
        adjustGeometry();
        return;
    }
    if (browsing) {
        std::sort(scored.begin(), scored.end(), [this](const Scored &a, const Scored &b) {
            if (a.score != b.score) return a.score > b.score;
            return d->entries[a.entry].title.localeAwareCompare(d->entries[b.entry].title) < 0;
        });
    } else {
        std::sort(scored.begin(), scored.end(), [](const Scored &a, const Scored &b) { return a.score > b.score; });
        if (scored.size() > maxResults) {
            scored.resize(maxResults);
        }
    }

    // group by kind, the groups ordered by their best result
    QVector<Kind> kindOrder;
    QHash<int, QVector<int>> groups;
    Q_FOREACH (const Scored &s, scored) {
        const Kind kind = d->entries[s.entry].kind;
        if (!groups.contains(int(kind))) {
            kindOrder.append(kind);
        }
        groups[int(kind)].append(s.entry);
    }

    if (!query.isEmpty() && scored.isEmpty()) {
        appendMessage(i18nc("@info find results", "No results for “%1”", query));
    }

    Q_FOREACH (Kind kind, kindOrder) {
        appendHeader(kindTitle(kind));
        Q_FOREACH (int index, groups[int(kind)]) {
            const Entry &entry = d->entries[index];
            appendResult(index, query.isEmpty() ? kindTitle(entry.kind) + (entry.detail.isEmpty() ? QString() : QStringLiteral(" · ") + entry.detail)
                                                : entry.detail);
        }
    }

    selectFirst();
    adjustGeometry();
}

void KisStudioFind::moveSelection(int delta)
{
    const int rows = d->model->rowCount();
    if (!rows) {
        return;
    }
    int row = d->list->currentIndex().isValid() ? d->list->currentIndex().row() : -1;
    for (int step = 0; step < rows; step++) {
        row = qBound(0, row + delta, rows - 1);
        if (!d->model->item(row)->data(HeaderRole).toBool()) {
            break;
        }
        if (row == 0 || row == rows - 1) {
            delta = -delta; // only headers left in this direction
        }
    }
    d->list->setCurrentIndex(d->model->index(row, 0));
}

bool KisStudioFind::item(const QString &wanted, Item *item)
{
    const QString key = toolOfEffect(wanted);
    if (d->isStale()) {
        rebuildIndex();
    }
    const int at = d->byKey.value(key, -1);
    if (at < 0) {
        // a shape of the user's own, pinned somewhere
        KisSuperellipse::Look look;
        if (!KisSuperellipse::lookOf(key, &look)) return false;
        if (item) *item = {key, KisSuperellipse::nameOf(look), KisSuperellipse::iconOf(look, d->mainWindow->palette().color(QPalette::ButtonText)), nullptr, {}};
        return true;
    }
    if (item) {
        const Entry &entry = d->entries[at];
        *item = {entry.key, entry.title, entry.shownIcon(), entry.action, entry.aliases};
    }
    return true;
}

qreal KisStudioFind::usesOf(const QString &key)
{
    const QString prefix = key + QLatin1Char('|');
    Q_FOREACH (const QString &line, KisConfig(true).readEntry<QStringList>(QStringLiteral("StudioFindUsage"))) {
        if (!line.startsWith(prefix)) continue;
        const QStringList parts = line.mid(prefix.size()).split(QLatin1Char('|'));
        if (parts.size() != 2) continue;
        return Usage{parts[0].toDouble(), parts[1].toLongLong()}.countNow();
    }
    return 0;
}

bool KisStudioFind::run(const QString &wanted)
{
    const QString key = toolOfEffect(wanted);
    if (d->isStale()) {
        rebuildIndex();
    }
    Q_FOREACH (const Entry &entry, d->entries) {
        if (entry.key == key && entry.run) {
            d->recordUse(key);
            entry.run();
            return true;
        }
    }
    KisSuperellipse::Look look;
    if (KisSuperellipse::lookOf(key, &look)) {
        KisSuperellipse::draw(look);
        return true;
    }
    return false;
}

void KisStudioFind::runSelected()
{
    if (d->list->currentIndex().isValid()) {
        runRow(d->list->currentIndex().row());
    }
}

void KisStudioFind::runRow(int row)
{
    QStandardItem *item = d->model->item(row);
    if (!item || item->data(HeaderRole).toBool()) {
        return;
    }
    const int index = item->data(EntryRole).toInt();
    if (index < 0 || index >= d->entries.size()) {
        return;
    }
    const Entry entry = d->entries[index];
    if (d->picker) {
        auto picked = d->picker;
        d->picker = nullptr;
        hide();
        if (!entry.key.isEmpty()) {
            picked(entry.key);
        }
        return;
    }
    if (!entry.key.isEmpty()) {
        d->recordUse(entry.key);
    }
    hide();
    // run once the popup is gone, so that dialogs get the focus
    QTimer::singleShot(0, this, [run = entry.run]() { if (run) run(); });
}

void KisStudioFind::adjustGeometry()
{
    const int width = 640 + 2 * KisStudioGlass::shadowMargin(this, glassShadowMargin);
    int listHeight = 0;
    for (int row = 0; row < d->model->rowCount(); row++) {
        listHeight += d->list->sizeHintForRow(row);
    }
    listHeight = qMin(listHeight + 4, 440);
    d->list->setFixedHeight(qMax(listHeight, 0));
    d->list->setVisible(listHeight > 4);
    // apply the new minimum size now, or the window stays tall until the next layout pass
    layout()->activate();

    const int height = d->edit->sizeHint().height() + 36 + (d->list->isVisible() ? listHeight + 6 : 0) + 2 * KisStudioGlass::shadowMargin(this, glassShadowMargin);
    const QRect window = d->mainWindow->geometry();
    setGeometry(window.center().x() - width / 2, window.top() + int(window.height() * 0.12), width, height);
}

bool KisStudioFind::showCard(QAbstractButton *button)
{
    QString key;
    QString title;
    QPointer<QAction> action;
    auto *tool = qobject_cast<QToolButton *>(button);
    if (tool && tool->defaultAction() && !tool->defaultAction()->objectName().isEmpty()
        && d->mainWindow->actionCollection()->action(tool->defaultAction()->objectName()) == tool->defaultAction()) {
        action = tool->defaultAction();
        key = QStringLiteral("action:") + action->objectName();
        title = plainText(action->text());
    } else if (auto *own = qobject_cast<QAction *>(button->property("studioCardAction").value<QObject *>())) {
        // a button that mirrors a tool's option, standing for the command that toggles it
        action = own;
        key = QStringLiteral("action:") + own->objectName();
        title = button->toolTip().section(QLatin1Char('\n'), 0, 0);
    } else {
        registerButtons();
        for (auto it = d->buttons.constBegin(); it != d->buttons.constEnd(); ++it) {
            if (it->button == button && it->action) {
                key = it.key();
                title = it->title;
                action = it->action;
                break;
            }
        }
    }
    if (!action) {
        return false;
    }
    popupCard(button->icon().isNull() ? action->icon() : button->icon(), title, action, key, button);
    return true;
}

bool KisStudioFind::showCard(const QString &key, QWidget *anchor)
{
    Item found;
    if (!item(key, &found)) return false;
    popupCard(found.icon, found.title, found.action, key, anchor);
    return true;
}

/// Shows an item's card: its shortcut, and "Pin to tools" if it isn't pinned yet
void KisStudioFind::popupCard(const QIcon &icon, const QString &title, QAction *action, const QString &key, QWidget *anchor)
{
    auto *card = new KisStudioItemCard(d->mainWindow, icon, title, action);
    if (d->setOnTools && d->isOnTools && !d->isOnTools(key)) {
        auto set = d->setOnTools;
        card->addCommand({KisIconUtils::loadIcon(QStringLiteral("list-add")), i18nc("@info:tooltip", "Pin to tools"),
                          [set, key]() { set(key, true); }});
    }
    card->popupBeside(anchor);
}

bool KisStudioFind::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == d->list->viewport()) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (event->type() == QEvent::ContextMenu) {
            const QModelIndex at = d->list->indexAt(static_cast<QContextMenuEvent *>(event)->pos());
            const int index = at.data(EntryRole).isValid() ? at.data(EntryRole).toInt() : -1;
            if (index >= 0 && index < d->entries.size() && !d->entries[index].key.isEmpty()) {
                const Entry &entry = d->entries[index];
                QWidget *anchor = new QWidget(d->list->viewport());
                anchor->setGeometry(d->list->visualRect(at));
                popupCard(entry.shownIcon(), entry.title, entry.action, entry.key, anchor);
                anchor->deleteLater();
            }
            return true;
        }
        if ((event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick)
            && mouse->button() == Qt::LeftButton) {
            const QModelIndex at = d->list->indexAt(mouse->pos());
            if (at.data(SwitchRole).isValid() && switchRect(d->list->visualRect(at)).adjusted(-4, -6, 4, 6).contains(mouse->pos())) {
                d->switchPress = at;
                return true;
            }
            if (at.data(PinnableRole).toBool() && pinRect(d->list->visualRect(at)).adjusted(-4, -4, 4, 4).contains(mouse->pos())) {
                d->pinPress = at;
                return true;
            }
            stopRecording();
            const KisModernStyle::KeyCap state = at.data(ShortcutRole).toString().isEmpty() ? KisModernStyle::KeyCap::Add : KisModernStyle::KeyCap::Pointed;
            if (at.data(ShortcutEditableRole).toBool()
                && shortcutCapRect(at, d->list->visualRect(at), d->list->font(), state).adjusted(-4, -4, 4, 4).contains(mouse->pos())) {
                d->recording = at;
                d->model->setData(at, true, RecordingRole);
                d->pinPress = QModelIndex();
                d->capPress = true;
                return true;
            }
        }
        if (event->type() == QEvent::MouseButtonRelease && d->switchPress.isValid()) {
            const QModelIndex at = d->switchPress;
            d->switchPress = QModelIndex();
            const int index = at.data(EntryRole).toInt();
            if (d->list->indexAt(mouse->pos()) == at && index >= 0 && index < d->entries.size()) {
                const QString id = d->entries[index].toggleId;
                KisStudioSettings::flip(id);
                d->model->setData(at, KisSettingsRegistry::instance()->value(id).toBool(), SwitchRole);
            }
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease && d->capPress) {
            d->capPress = false;
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease && d->pinPress.isValid()) {
            const QModelIndex at = d->pinPress;
            d->pinPress = QModelIndex();
            if (d->list->indexAt(mouse->pos()) == at && d->setOnTools) {
                const int index = at.data(EntryRole).toInt();
                const bool pinned = !at.data(PinnedRole).toBool();
                d->setOnTools(d->entries[index].key, pinned);
                d->model->setData(at, pinned, PinnedRole);
            }
            return true;
        }
        if (event->type() == QEvent::MouseButtonPress && mouse->button() == Qt::LeftButton) {
            d->dragStart = mouse->pos();
            d->dragIndex = d->list->indexAt(mouse->pos());
        } else if (event->type() == QEvent::MouseMove && (mouse->buttons() & Qt::LeftButton) && d->dragIndex.isValid()
                   && (mouse->pos() - d->dragStart).manhattanLength() > KisModernStyle::dragDistance(mouse)) {
            const int index = d->dragIndex.data(EntryRole).toInt();
            d->dragIndex = QModelIndex();
            if (index >= 0 && index < d->entries.size() && !d->entries[index].key.isEmpty()) {
                // dragged to the tool rail: hide Find so it doesn't cover the drop target
                const Entry entry = d->entries[index];
                auto *drag = new QDrag(this);
                auto *mime = new QMimeData();
                mime->setData(KisStudioShortcuts::itemMimeType(), entry.key.toUtf8());
                drag->setMimeData(mime);
                drag->setPixmap(entry.shownIcon().pixmap(32, 32));
                hide();
                drag->exec(Qt::CopyAction);
                return true;
            }
        }
    }
    if (watched == d->edit && d->recording.isValid()) {
        if (event->type() == QEvent::ShortcutOverride) {
            event->accept();
            return true;
        }
        if (event->type() == QEvent::KeyPress) {
            recordShortcut(static_cast<QKeyEvent *>(event));
            return true;
        }
    }
    if (watched == d->edit && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        switch (key->key()) {
        case Qt::Key_Down: moveSelection(1); return true;
        case Qt::Key_Up: moveSelection(-1); return true;
        case Qt::Key_PageDown: moveSelection(6); return true;
        case Qt::Key_PageUp: moveSelection(-6); return true;
        case Qt::Key_Return:
        case Qt::Key_Enter: runSelected(); return true;
        case Qt::Key_Escape: hide(); return true;
        default: break;
        }
    }
    return QFrame::eventFilter(watched, event);
}

void KisStudioFind::stopRecording()
{
    if (d->recording.isValid()) {
        d->model->setData(d->recording, false, RecordingRole);
    }
    d->recording = QModelIndex();
}

void KisStudioFind::recordShortcut(QKeyEvent *event)
{
    QKeySequence sequence;
    const KisStudioShortcuts::KeyPress press = KisStudioShortcuts::recordKey(event, &sequence);
    if (press == KisStudioShortcuts::KeyPress::Modifier) {
        return;
    }
    const QPersistentModelIndex at = d->recording;
    stopRecording();
    const int index = at.data(EntryRole).isValid() ? at.data(EntryRole).toInt() : -1;
    if (press == KisStudioShortcuts::KeyPress::Cancel || index < 0 || index >= d->entries.size() || !d->entries[index].action) {
        return;
    }
    const QString taken = KisStudioShortcuts::assign(d->mainWindow, d->entries[index].action, sequence);
    // refresh all shortcuts: the new one may have been taken from another item
    for (Entry &entry : d->entries) {
        if (entry.action && entry.kind != Kind::Panel) entry.shortcut = entry.action->shortcut().toString(QKeySequence::NativeText);
    }
    d->entries[index].shortcut = sequence.toString(QKeySequence::NativeText);
    for (int row = 0; row < d->model->rowCount(); row++) {
        QStandardItem *item = d->model->item(row);
        const QVariant entry = item->data(EntryRole);
        if (entry.isValid() && entry.toInt() >= 0 && entry.toInt() < d->entries.size()) {
            item->setData(d->entries[entry.toInt()].shortcut, ShortcutRole);
        }
    }
    if (!taken.isEmpty()) {
        const QRect row = d->list->visualRect(at);
        QToolTip::showText(d->list->viewport()->mapToGlobal(QPoint(row.right() - 60, row.bottom())),
                           i18nc("@info", "Taken from “%1”", taken), d->list);
    }
}

void KisStudioFind::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const int shadowMargin = KisStudioGlass::shadowMargin(this, glassShadowMargin);
    const QRectF panel = QRectF(rect()).adjusted(shadowMargin, shadowMargin, -shadowMargin, -shadowMargin);
    const qreal radius = 12;

    if (shadowMargin) KisStudioGlass::paintShadow(painter, panel, radius, shadowMargin, 36, 4);
    const QPainterPath shape = KisStudioGlass::paint(painter, this, panel.adjusted(0.5, 0.5, -0.5, -0.5), radius);
    QColor border = palette().color(QPalette::WindowText);
    border.setAlphaF(0.08);
    KisStudioGlass::paintBorder(painter, this, shape, border);
}
