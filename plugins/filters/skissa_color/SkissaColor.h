/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef SKISSACOLOR_H
#define SKISSACOLOR_H

#include <QColor>
#include <QPair>
#include <QPointF>
#include <QString>
#include <QVector>

#include <array>

#include <widgets/KisStudioCurve.h>

class KisPropertiesConfiguration;

/**
 * The Color effect: every pixel's color changed by its color alone, in OKLCH. A gradient map first, if any: each
 * lightness becomes a color, blended between its stops in Oklab. Then curves give each of lightness, chroma and hue
 * by each of them (lightness by lightness is the tone curve, chroma by hue the saturation of one hue), a white
 * balance, tints for the shadows and highlights, and red, green and blue curves.
 */
namespace SkissaColor
{

enum Axis { Lightness = 0, Chroma = 1, Hue = 2 };

/// The chroma at the right end of the chroma axis: sRGB's most vivid colors reach about this
constexpr float chromaRange = 0.32f;
/// How far a curve at its top or bottom moves lightness (OKLab), and hue (degrees), where it changes them by another axis
constexpr float lightnessShift = 0.3f;
constexpr float hueShift = 60.0f;

using Curve = KisStudioCurve;

/// Whether the curve of \p change by \p by gives the new value (its default the diagonal) or a change (flat)
inline bool isMapping(int by, int change) { return by == change; }
Curve defaultCurve(int by, int change);
Curve defaultRgbCurve();
/// \p count values of the curve, evenly across 0 to 1; a curve by hue wraps around
QVector<float> sampled(const Curve &curve, bool wraps, bool mapping, int count);

/// Where OKLCH hue \p degrees is on the hue axis, spaced as an HSV wheel (pure colors evenly), 0 to 1
float axisOfHue(float degrees);
/// The OKLCH hue, in degrees, at \p x on the hue axis
float hueOfAxis(float x);

using Stops = QVector<QPair<qreal, QColor>>;

/// The color of a gradient map's \p stops at lightness \p at (Oklab, linear): blended in Oklab, or in \p steps
void mapAt(const Stops &stops, bool steps, float at, float lab[3]);

struct Settings {
    /// The gradient map, from black to white; empty: none
    Stops map;
    /// Each lightness takes its nearest stop's color, not a blend
    bool mapSteps {false};
    /// The map gives only hue and chroma; each pixel keeps its lightness
    bool mapKeepsLightness {false};
    /// How much of the map's color, mixed in Oklab with the pixel's own
    float mapStrength {1};
    std::array<std::array<Curve, 3>, 3> curves; ///< [by][change]
    std::array<Curve, 3> rgb;
    /// Opacity by opacity
    Curve alpha;
    /// OKLab a and b: the cast added to the whole image (moved toward orange, it warms), and the tints
    QPointF balance;
    QPointF shadows;
    QPointF highlights;
    /// The simple shifts, after the curves: lightness added (OKLCH, -1 to 1), chroma scaled, hue turned in degrees
    std::array<float, 3> shift {0.0f, 1.0f, 0.0f}; ///< [Lightness, Chroma, Hue]

    Settings();
    static Settings from(const KisPropertiesConfiguration &config);
    void writeTo(KisPropertiesConfiguration &config) const;
    bool operator==(const Settings &other) const;
    bool operator!=(const Settings &other) const { return !(*this == other); }
};

QString curveKey(int by, int change);
QString rgbKey(int channel);

/// The settings made into tables, for pixels
class Recipe
{
public:
    explicit Recipe(const Settings &settings);

    /// Changes linear sRGB \p rgb; \p fit keeps it below white (integer images), and with \p inSrgb within sRGB,
    /// giving up chroma (the image's gamut is sRGB's: KoOklch::fitsInSrgb)
    void apply(float rgb[3], bool fit, bool inSrgb = true) const;
    bool changesNothing() const { return m_nothing && m_alpha.isEmpty(); }
    bool changesAlpha() const { return !m_alpha.isEmpty(); }
    /// The opacity \p a (0 to 1) as the alpha curve makes it
    float alphaOf(float a) const;

private:
    static constexpr int size = 1024;
    std::array<std::array<QVector<float>, 3>, 3> m_curves;
    std::array<QVector<float>, 3> m_rgb;
    QVector<float> m_alpha;
    std::array<std::array<bool, 3>, 3> m_used {};
    bool m_anyRgb {false};
    bool m_oklch {false};
    std::array<float, 3> m_shift {0.0f, 1.0f, 0.0f};
    bool m_byHue {false};
    bool m_turns {false};
    bool m_nothing {true};
    float m_gain[3] {1, 1, 1};
    /// The gains' share that keeps white inside a picture that stops there
    float m_whiteKept {1};
    /// The gradient map in Oklab, a color for each step of lightness
    QVector<float> m_map;
    bool m_mapKeepsLightness {false};
    float m_mapStrength {1};
    QPointF m_shadows;
    QPointF m_highlights;
};

} // namespace SkissaColor

#endif
