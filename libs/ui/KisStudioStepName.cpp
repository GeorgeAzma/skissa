/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioStepName.h"

#include <QHash>

#include <KisSentenceCase.h>
#include <klocalizedstring.h>

namespace
{
/// Krita's English names to the Studio's; a translated name matches none and keeps its translation
QHash<QString, QString> names()
{
    const QString stroke = i18nc("an undo step", "Stroke");
    const QString fill = i18nc("an undo step", "Fill");
    const QString select = i18nc("an undo step", "Select");
    const QString line = i18nc("an undo step", "Line");
    const QString curve = i18nc("an undo step", "Curve");
    const QString newLayer = i18nc("an undo step", "New layer");
    const QString deleteLayer = i18nc("an undo step", "Delete layer");
    const QString moveLayer = i18nc("an undo step", "Move layer");
    const QString duplicate = i18nc("an undo step", "Duplicate layer");
    const QString opacity = i18nc("an undo step", "Opacity");
    const QString blend = i18nc("an undo step", "Blend mode");
    const QString settings = i18nc("an undo step", "Layer settings");
    const QString imageSize = i18nc("an undo step", "Image size");
    const QString flip = i18nc("an undo step: mirrored left to right", "Flip");
    const QString flipVertically = i18nc("an undo step: mirrored top to bottom", "Flip vertically");
    const QString resolution = i18nc("an undo step", "Resolution");
    const QString colorSpace = i18nc("an undo step", "Color space");
    const QString selectColor = i18nc("an undo step", "Select color");
    const QString grow = i18nc("an undo step: a selection made larger", "Grow");
    const QString shrink = i18nc("an undo step: a selection made smaller", "Shrink");
    const QString selectOpaque = i18nc("an undo step", "Select opaque");
    const QString group = i18nc("an undo step", "Group");
    const QString ungroup = i18nc("an undo step", "Ungroup");
    const QString move = i18nc("an undo step", "Move");
    const QString paste = i18nc("an undo step", "Paste");
    const QString effect = i18nc("an undo step", "Effect");
    const QString frame = i18nc("an undo step: an animation frame added", "New frame");
    return {
        // painting
        {QStringLiteral("Freehand Brush Stroke"), stroke},
        {QStringLiteral("Freehand Stroke"), stroke},
        {QStringLiteral("Dynamic Brush Stroke"), stroke},
        {QStringLiteral("Multibrush Stroke"), stroke},
        {QStringLiteral("Scripted Brush Stroke"), stroke},
        {QStringLiteral("Flood Fill"), fill},
        {QStringLiteral("Flood Fill Layer"), fill},
        {QStringLiteral("Enclose and Fill"), fill},
        {QStringLiteral("Smart Patch"), i18nc("an undo step", "Patch")},
        {QStringLiteral("Draw Line"), line},
        {QStringLiteral("Draw Polyline"), line},
        {QStringLiteral("Draw Rectangle"), i18nc("an undo step", "Rectangle")},
        {QStringLiteral("Draw Ellipse"), i18nc("an undo step", "Ellipse")},
        {QStringLiteral("Draw Polygon"), i18nc("an undo step", "Polygon")},
        {QStringLiteral("Draw Curve"), curve},
        {QStringLiteral("Draw Bezier Curve"), curve},
        {QStringLiteral("Draw Freehand Path"), i18nc("an undo step", "Path")},
        {QStringLiteral("Draw Shape"), i18nc("an undo step", "Shape")},
        {QStringLiteral("Colorize Mask Key Stroke"), stroke},
        // selections
        {QStringLiteral("Select Rectangle"), select},
        {QStringLiteral("Select Ellipse"), select},
        {QStringLiteral("Select Polygon"), select},
        {QStringLiteral("Freehand Selection"), select},
        {QStringLiteral("Magnetic Selection"), select},
        {QStringLiteral("Select by Bezier Curve"), select},
        {QStringLiteral("Select Contiguous Area"), i18nc("an undo step", "Magic wand")},
        {QStringLiteral("Select Similar Color"), selectColor},
        {QStringLiteral("Color Range Selection"), selectColor},
        {QStringLiteral("Select Opaque"), selectOpaque},
        {QStringLiteral("Select Opaque (Add)"), selectOpaque},
        {QStringLiteral("Select Opaque (Subtract)"), selectOpaque},
        {QStringLiteral("Select Opaque (Intersect)"), selectOpaque},
        {QStringLiteral("Select Opaque (Symmetric Difference)"), selectOpaque},
        {QStringLiteral("Grow Selection"), grow},
        {QStringLiteral("Dilate Selection"), grow},
        {QStringLiteral("Grow Selection Until Darkest Pixel"), grow},
        {QStringLiteral("Shrink Selection"), shrink},
        {QStringLiteral("Erode Selection"), shrink},
        {QStringLiteral("Feather Selection"), i18nc("an undo step: a selection's edge made soft", "Soft")},
        {QStringLiteral("Grow or Soften Selection"), i18nc("an undo step: a selection grown or made soft", "Grow and soft")},
        {QStringLiteral("Smooth Selection"), i18nc("an undo step", "Smooth")},
        {QStringLiteral("Anti-Alias Selection"), i18nc("an undo step", "Smooth edges")},
        {QStringLiteral("Border Selection"), i18nc("an undo step: a selection made into a band along its edge", "Border")},
        {QStringLiteral("Clear Vector Selection"), i18nc("an undo step", "Deselect")},
        // layers
        {QStringLiteral("Add Layer"), newLayer},
        {QStringLiteral("Add Nodes"), newLayer},
        {QStringLiteral("Add colors layer"), newLayer},
        {QStringLiteral("Add Filter Mask"), i18nc("an undo step", "New effect")},
        {QStringLiteral("Add Fast Color Overlay"), i18nc("an undo step", "New color overlay")},
        {QStringLiteral("Add Transparency Mask"), i18nc("an undo step", "New mask")},
        {QStringLiteral("Add Selection Mask"), i18nc("an undo step", "New selection mask")},
        {QStringLiteral("Add Transform Mask"), i18nc("an undo step", "New transform mask")},
        {QStringLiteral("Add Colorize Mask"), i18nc("an undo step", "New colorize mask")},
        {QStringLiteral("Remove Layer"), deleteLayer},
        {QStringLiteral("Remove Nodes"), deleteLayer},
        {QStringLiteral("Move Layer"), moveLayer},
        {QStringLiteral("Move Nodes"), moveLayer},
        {QStringLiteral("Raise Nodes"), moveLayer},
        {QStringLiteral("Lower Nodes"), moveLayer},
        {QStringLiteral("Node Rename"), i18nc("an undo step", "Rename layer")},
        {QStringLiteral("Duplicate Layers"), duplicate},
        {QStringLiteral("Duplicate Nodes"), duplicate},
        {QStringLiteral("Copy Nodes"), i18nc("an undo step", "Copy layer")},
        {QStringLiteral("Cut Nodes"), i18nc("an undo step", "Cut layer")},
        {QStringLiteral("Merge Selected Nodes"), i18nc("an undo step", "Merge layers")},
        {QStringLiteral("MERGE_LABELED_LAYERS"), i18nc("an undo step", "Merge layers")},
        {QStringLiteral("Flatten Image"), i18nc("an undo step", "Flatten")},
        {QStringLiteral("Opacity Change"), opacity},
        {QStringLiteral("Change opacity"), opacity},
        {QStringLiteral("Set opacity"), opacity},
        {QStringLiteral("Composition Mode Change"), blend},
        {QStringLiteral("Change blend mode"), blend},
        {QStringLiteral("Property Changes"), settings},
        {QStringLiteral("Change Layer Properties"), settings},
        {QStringLiteral("change-layer-command"), settings},
        {QStringLiteral("change-visibility-command"), i18nc("an undo step: a layer shown or hidden", "Show or hide")},
        {QStringLiteral("change-channel-flags-command"), i18nc("an undo step", "Channels")},
        {QStringLiteral("change-channel-lock-flags-command"), i18nc("an undo step", "Channel locks")},
        {QStringLiteral("Change Layer Style"), i18nc("an undo step", "Layer style")},
        {QStringLiteral("Quick Group"), group},
        {QStringLiteral("Quick Ungroup"), ungroup},
        {QStringLiteral("Quick Clipping Group"), i18nc("an undo step", "Clip")},
        {QStringLiteral("Convert to a Paint Layer"), i18nc("an undo step", "To paint layer")},
        {QStringLiteral("Convert to Reference Image"), i18nc("an undo step", "To reference image")},
        {QStringLiteral("Convert to a file layer"), i18nc("an undo step", "To file layer")},
        {QStringLiteral("Convert to a Selection Mask"), i18nc("an undo step", "To selection mask")},
        {QStringLiteral("Recolor Layer"), i18nc("an undo step", "Recolor")},
        {QStringLiteral("Change Filter"), i18nc("an undo step", "Effect settings")},
        {QStringLiteral("Apply Effect"), effect},
        {QStringLiteral("Make clones Unique"), i18nc("an undo step", "Make clones unique")},
        {QStringLiteral("studio-solo"), i18nc("an undo step: one layer shown alone", "Solo")},
        // the image
        {QStringLiteral("Resize Image"), imageSize},
        {QStringLiteral("Scale Image"), imageSize},
        {QStringLiteral("Crop Image"), i18nc("an undo step", "Crop")},
        {QStringLiteral("Rotate Image"), i18nc("an undo step", "Rotate image")},
        {QStringLiteral("Shear Image"), i18nc("an undo step", "Shear")},
        {QStringLiteral("Mirror Image Horizontally"), flip},
        {QStringLiteral("Mirror Image Vertically"), flipVertically},
        {QStringLiteral("Mirror All Layers Horizontally"), flip},
        {QStringLiteral("Mirror All Layers Vertically"), flipVertically},
        {QStringLiteral("Mirror Object Horizontally"), flip},
        {QStringLiteral("Mirror Object Vertically"), flipVertically},
        {QStringLiteral("Mirror Mask Horizontally"), flip},
        {QStringLiteral("Mirror Mask Vertically"), flipVertically},
        {QStringLiteral("Rotate Object 90° CW"), i18nc("an undo step", "Turn right")},
        {QStringLiteral("Rotate Object 90° CCW"), i18nc("an undo step", "Turn left")},
        {QStringLiteral("Rotate Object 180°"), i18nc("an undo step", "Turn around")},
        {QStringLiteral("Change Image Resolution"), resolution},
        {QStringLiteral("Set Image Resolution"), resolution},
        {QStringLiteral("Convert Image Color Space"), colorSpace},
        {QStringLiteral("Convert Layer Color Space"), colorSpace},
        {QStringLiteral("Unify Layers Color Space"), colorSpace},
        {QStringLiteral("Assign Profile"), i18nc("an undo step", "Color profile")},
        {QStringLiteral("Assign Profile to Layer"), i18nc("an undo step", "Color profile")},
        {QStringLiteral("CHANGE_PROJECTION_COLOR_COMMAND"), i18nc("an undo step", "Background color")},
        {QStringLiteral("Change projection color"), i18nc("an undo step", "Background color")},
        {QStringLiteral("Offset Image"), i18nc("an undo step", "Offset")},
        {QStringLiteral("Purge Unused Data"), i18nc("an undo step", "Clean up")},
        {QStringLiteral("Separate Image"), i18nc("an undo step", "Separate channels")},
        {QStringLiteral("Wavelet decompose"), i18nc("an undo step", "Split into details")},
        // moving and editing
        {QStringLiteral("Move shapes"), move},
        {QStringLiteral("Move text"), move},
        {QStringLiteral("Resize shapes"), i18nc("an undo step", "Resize")},
        {QStringLiteral("Shear shapes"), i18nc("an undo step", "Shear")},
        {QStringLiteral("Paste shapes"), paste},
        {QStringLiteral("internal-clear-command"), i18nc("an undo step", "Clear")},
        {QStringLiteral("Activate transform tool"), i18nc("an undo step", "Transform")},
        // guides
        {QStringLiteral("Add Assistant"), i18nc("an undo step", "New guide")},
        {QStringLiteral("Remove Assistant"), i18nc("an undo step", "Delete guide")},
        {QStringLiteral("Edit Assistants"), i18nc("an undo step", "Edit guide")},
        {QStringLiteral("Add Guide"), i18nc("an undo step: a straight guide line from the ruler", "New guide line")},
        {QStringLiteral("Remove Guide"), i18nc("an undo step", "Delete guide line")},
        {QStringLiteral("Edit Guides"), i18nc("an undo step", "Move guide line")},
        // text and shapes
        {QStringLiteral("Insert Text"), i18nc("an undo step", "Type")},
        {QStringLiteral("Insert Rich Text"), paste},
        {QStringLiteral("Remove Text"), i18nc("an undo step", "Delete text")},
        {QStringLiteral("Change Text Properties"), i18nc("an undo step", "Text style")},
        {QStringLiteral("Change Text Shape Properties"), i18nc("an undo step", "Text style")},
        {QStringLiteral("Change SvgTextTool"), i18nc("an undo step", "Text")},
        {QStringLiteral("Put Text On Path"), i18nc("an undo step", "Text on path")},
        {QStringLiteral("Adjust character transforms on text."), i18nc("an undo step", "Adjust letters")},
        {QStringLiteral("Remove Character Transforms"), i18nc("an undo step", "Reset letters")},
        {QStringLiteral("Add shapes to text flow."), i18nc("an undo step", "Flow text into shape")},
        {QStringLiteral("Remove shapes from text flow."), i18nc("an undo step", "Unflow text")},
        {QStringLiteral("Subtract shapes from text flow."), i18nc("an undo step", "Cut out of text")},
        {QStringLiteral("Group shapes"), group},
        {QStringLiteral("Ungroup shapes"), ungroup},
        {QStringLiteral("Knife tool: cut through shapes"), i18nc("an undo step", "Cut shapes")},
        {QStringLiteral("Knife tool: remove a gutter"), i18nc("an undo step", "Remove gap")},
        {QStringLiteral("RESET_SHAPES_COMMAND"), i18nc("an undo step", "Reset shapes")},
        // animation
        {QStringLiteral("Add Keyframe"), frame},
        {QStringLiteral("Insert keyframe"), frame},
        {QStringLiteral("Copy Keyframe"), i18nc("an undo step", "Copy frame")},
        {QStringLiteral("Switch Frames"), i18nc("an undo step", "Swap frames")},
        {QStringLiteral("Mirror Frames"), i18nc("an undo step", "Reverse frames")},
        {QStringLiteral("<bug: unnamed command>"), i18nc("an undo step whose kind isn't known", "Change")},
    };
}
} // namespace

QString KisStudioStepName::of(const QString &text, int merged)
{
    static const QHash<QString, QString> known = names();
    const QString name = known.value(text, KisSentenceCase::of(text));
    // several quick steps made into one: how many, after the name
    return merged > 1 ? i18nc("an undo step made of several, e.g. Stroke ×3", "%1 ×%2", name, merged) : name;
}
