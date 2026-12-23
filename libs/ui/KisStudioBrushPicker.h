/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOBRUSHPICKER_H
#define KISSTUDIOBRUSHPICKER_H

#include "widgets/KisStudioPicker.h"

class KisMainWindow;
class KisViewManager;

/**
 * Picker for brush presets, each tile the brush's picture. Brushes that aren't
 * pinned are grouped by Krita's tags.
 */
class KRITAUI_EXPORT KisStudioBrushPicker : public KisStudioPicker
{
    Q_OBJECT
public:
    explicit KisStudioBrushPicker(KisMainWindow *mainWindow);

    /// Moves \p presetName to the front of the recently used brushes
    static void recordUse(const QString &presetName);
    /// The brushes painted with lately, the latest first
    static QStringList recentBrushes();
    /// The pinned brush \p step places from \p current (e.g. for the mouse wheel); empty past either end
    static QString neighbour(KisMainWindow *mainWindow, const QString &current, int step);
    /// Makes the preset named \p presetName the current brush
    static void use(KisViewManager *view, const QString &presetName);
    /// Strips the bundled presets' sorting prefix: "d) Ink-2 Fineliner" -> "Ink-2 Fineliner"
    static QString title(const QString &presetName);
    /// Whether the preset in \p file is one of Krita's that Skissa ships under a short name: listed once, as Skissa's
    static bool isReplaced(const QString &file);
    /// Whether the active tool paints with the current brush preset
    static bool paintToolActive();
    /// The user's pinned brushes, in their order
    static QStringList yourBrushes();
    /// The brushes' tags as the picker groups by them, and changing them (a setting, so Ctrl+Z takes it back)
    static QString tagsText();
    static void setTagsText(const QString &text);
};

#endif // KISSTUDIOBRUSHPICKER_H
