/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "widgets/KisPopupCloser.h"
#include "KisStudioColorPanel.h"
#include "KisStudioClear.h"
#include "KisStudioMaskColors.h"

#include <limits>
#include <KisValueSteps.h>
#include "KisStudioTools.h"
#include "KisColorDrop.h"
#include "KisColorMath.h"

#include <algorithm>
#include <array>

#include <QActionGroup>
#include <kactioncollection.h>
#include "KisMainWindow.h"
#include "KisPart.h"
#include <QApplication>
#include <QClipboard>
#include <QKeyEvent>
#include <QElapsedTimer>
#include <QGraphicsOpacityEffect>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMap>
#include <QMenu>
#include <QMouseEvent>
#include <QContextMenuEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QRegularExpression>
#include <QScreen>
#include <QToolButton>
#include <QToolTip>
#include <QHelpEvent>
#include <QLocale>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <cmath>
#include <functional>
#include <memory>
#include <optional>

#include <KoColorSpaceTraits.h>
#include <KoCanvasBase.h>
#include <KoCanvasResourceProvider.h>
#include <KoCanvasResourcesIds.h>
#include <KoColor.h>
#include <KoColorSpaceRegistry.h>
#include <KoColorModelStandardIds.h>
#include <KoDockRegistry.h>
#include <klocalizedstring.h>

#include "KisStudioGlass.h"
#include "KisDocument.h"
#include "KisViewManager.h"
#include "kis_canvas_resource_provider.h"
#include <KisUniqueColorSet.h>
#include <KoCompositeOpRegistry.h>
#include <compositeops/KoCompositeOpOklch.h>
#include "canvas/kis_canvas2.h"
#include "kis_image.h"
#include "KisSettingsRegistry.h"
#include "KisStudioTips.h"
#include "widgets/KisStudioGradientStrip.h"
#include "KisStudioGradientDrag.h"
#include "widgets/KisStudioPopup.h"
#include <kis_icon_utils.h>
#include "widgets/gradient/KisGradientChooser.h"
#include "widgets/KisStudioInlineEdit.h"
#include "kis_config.h"
#include "KisStudioPaint.h"
#include "KisStudioTools.h"
#include <KisModernStyle.h>
#include <KoCanvasController.h>
#include <KoToolManager.h>
#include <brushengine/kis_paintop_preset.h>

namespace {

struct Oklch {
    qreal l {0.0};
    qreal c {0.0};
    qreal h {0.0}; ///< degrees
};

using KisColorMath::toLinear;

Oklch oklchFromRgb(const QColor &color)
{
    const KisColorMath::Oklab lab = KisColorMath::oklabOf(color);
    qreal h = std::atan2(lab.b, lab.a) * 180.0 / M_PI;
    if (h < 0) h += 360.0;
    return {lab.l, std::hypot(lab.a, lab.b), h};
}

/// Converts to linear sRGB without clamping, so that callers can check the gamut
void linearRgbFromOklch(const Oklch &c, qreal &r, qreal &g, qreal &b)
{
    const qreal hr = c.h * M_PI / 180.0;
    KisColorMath::linearFromOklab({c.l, c.c * std::cos(hr), c.c * std::sin(hr)}, r, g, b);
}

bool inGamut(qreal r, qreal g, qreal b)
{
    const qreal e = 1e-4;
    return r >= -e && r <= 1 + e && g >= -e && g <= 1 + e && b >= -e && b <= 1 + e;
}

QColor rgbFromLinear(qreal r, qreal g, qreal b)
{
    // the gamut test lets a hair past the edge through, and QColor makes a value outside 0..1 an invalid (black) color:
    // blues at their most vivid have red a little below zero
    auto channel = [](qreal linear) { return qBound(0.0, KisColorMath::toSrgb(linear), 1.0); };
    return QColor::fromRgbF(channel(r), channel(g), channel(b));
}

bool inGamut(const Oklch &c)
{
    qreal r, g, b;
    linearRgbFromOklch(c, r, g, b);
    return inGamut(r, g, b);
}

QColor rgbFromOklch(const Oklch &c)
{
    qreal r, g, b;
    linearRgbFromOklch(c, r, g, b);
    return rgbFromLinear(r, g, b);
}

/// The highest in-gamut chroma at this lightness and hue
qreal maxChroma(qreal l, qreal h)
{
    // near black the gamut test's tolerance lets any chroma pass, so taper the maximum linearly to zero instead
    const qreal darkest = 0.12;
    if (l < darkest) {
        return l <= 0.0 ? 0.0 : maxChroma(darkest, h) * l / darkest;
    }
    // out from gray in steps to the first color past the edge, then finer: for some dark blues the colors in
    // gamut aren't one stretch, and halving the whole range landed on either edge from one lightness to the next
    const qreal step = 0.005;
    qreal low = 0.0;
    while (low + step <= 0.4 && inGamut({l, low + step, h})) low += step;
    qreal high = low + step;
    for (int i = 0; i < 12; i++) {
        const qreal mid = (low + high) / 2;
        (inGamut({l, mid, h}) ? low : high) = mid;
    }
    return low;
}

/// Converts to 16-bit sRGB, since the pickers are finer than 8 bits
KoColor koColorFromRgb(const QColor &rgb)
{
    KoColorSpaceRegistry *registry = KoColorSpaceRegistry::instance();
    KoColor color(registry->rgb16(registry->rgb8()->profile()));
    auto *pixel = reinterpret_cast<KoBgrU16Traits::Pixel *>(color.data());
    const QRgba64 rgba = rgb.rgba64();
    pixel->red = rgba.red();
    pixel->green = rgba.green();
    pixel->blue = rgba.blue();
    pixel->alpha = rgba.alpha();
    return color;
}

/// A knob filled with \p fill, with a white ring and a dark edge so that it shows on any color
void drawKnob(QPainter &painter, const QPointF &center, qreal radius, const QColor &fill)
{
    painter.setPen(QPen(QColor(0, 0, 0, 150), 1));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(center, radius + 0.5, radius + 0.5);
    painter.setPen(QPen(Qt::white, 2.5));
    painter.setBrush(fill);
    painter.drawEllipse(center, radius - 1.25, radius - 1.25);
}

/// The cusp of the sRGB gamut at a hue: its most vivid color
Oklch cuspOf(qreal h)
{
    // Björn Ottosson's cusp of the sRGB gamut (from Okhsv): the most saturated chroma/lightness ratio of the hue
    // (a polynomial fit and one Halley step), then the lightness at which it touches the gamut
    const qreal a = std::cos(h * M_PI / 180.0);
    const qreal b = std::sin(h * M_PI / 180.0);
    qreal k0, k1, k2, k3, k4, wl, wm, ws;
    if (-1.88170328 * a - 0.80936493 * b > 1) {
        // red is the channel that runs out
        k0 = 1.19086277; k1 = 1.76576728; k2 = 0.59662641; k3 = 0.75515197; k4 = 0.56771245;
        wl = 4.0767416621; wm = -3.3077115913; ws = 0.2309699292;
    } else if (1.81444104 * a - 1.19445276 * b > 1) {
        // green
        k0 = 0.73956515; k1 = -0.45954404; k2 = 0.08285427; k3 = 0.12541070; k4 = 0.14503204;
        wl = -1.2684380046; wm = 2.6097574011; ws = -0.3413193965;
    } else {
        // blue
        k0 = 1.35733652; k1 = -0.00915799; k2 = -1.15130210; k3 = -0.50559606; k4 = 0.00692167;
        wl = -0.0041960863; wm = -0.7034186147; ws = 1.7076147010;
    }
    qreal saturation = k0 + k1 * a + k2 * b + k3 * a * a + k4 * a * b;
    const qreal kl = 0.3963377774 * a + 0.2158037573 * b;
    const qreal km = -0.1055613458 * a - 0.0638541728 * b;
    const qreal ks = -0.0894841775 * a - 1.2914855480 * b;
    {
        const qreal l = 1 + saturation * kl, m = 1 + saturation * km, s = 1 + saturation * ks;
        const qreal f = wl * l * l * l + wm * m * m * m + ws * s * s * s;
        const qreal f1 = wl * 3 * kl * l * l + wm * 3 * km * m * m + ws * 3 * ks * s * s;
        const qreal f2 = wl * 6 * kl * kl * l + wm * 6 * km * km * m + ws * 6 * ks * ks * s;
        saturation -= f * f1 / (f1 * f1 - 0.5 * f * f2);
    }
    qreal r, g, bl;
    KisColorMath::linearFromOklab({1, saturation * a, saturation * b}, r, g, bl);
    const qreal lightness = std::cbrt(1 / qMax(qMax(r, g), qMax(bl, 1e-6)));
    return {lightness, lightness * saturation, h};
}

/**
 * The color of a hue: its most vivid color, the cusp of the sRGB gamut. At one lightness and chroma for all,
 * yellows and cyans came out dull and alike.
 */
QColor hueColor(qreal h)
{
    return rgbFromOklch(cuspOf(h));
}

/// The OKLCH ring's angle at \p offset from its center, in degrees clockwise from the top
qreal ringAngleAt(const QPointF &offset)
{
    return std::fmod(std::atan2(offset.x(), -offset.y()) * 180.0 / M_PI + 360.0, 360.0);
}

/// The Color effect's hue axis is spaced by the same table
const QVector<qreal> &ringHues()
{
    return KoOklch::wheelHues();
}

/**
 * Where along the hue ring or strip each pure color sits (0..1 both ways): spaced so that equal steps are equal
 * changes as seen (distance in OKLab along the loop of pure colors), where HSV's even hue angles gave blues a long
 * stretch and yellows a sliver
 */
const QVector<qreal> &trackTable()
{
    static const QVector<qreal> table = []() {
        constexpr int samples = 3600;
        QVector<qreal> along(samples + 1);
        auto lab = [](qreal hsv) {
            const Oklch c = oklchFromRgb(QColor::fromHsvF(std::fmod(hsv, 1.0), 1.0, 1.0));
            return std::array<qreal, 3>{c.l, c.c * std::cos(qDegreesToRadians(c.h)), c.c * std::sin(qDegreesToRadians(c.h))};
        };
        std::array<qreal, 3> previous = lab(0.0);
        along[0] = 0.0;
        for (int i = 1; i <= samples; i++) {
            const std::array<qreal, 3> here = lab(qreal(i) / samples);
            along[i] = along[i - 1] + std::hypot(here[0] - previous[0], here[1] - previous[1], here[2] - previous[2]);
            previous = here;
        }
        for (qreal &value : along) value /= along.last();
        return along;
    }();
    return table;
}

/// The place on the ring or strip of HSV hue \p hsv (0..1)
qreal trackOfHsv(qreal hsv)
{
    const QVector<qreal> &table = trackTable();
    const qreal at = std::fmod(std::fmod(hsv, 1.0) + 1.0, 1.0) * (table.size() - 1);
    const int i = qMin(int(at), table.size() - 2);
    return table[i] + (table[i + 1] - table[i]) * (at - i);
}

/// The HSV hue (0..1) at place \p track on the ring or strip
qreal hsvOfTrack(qreal track)
{
    const QVector<qreal> &table = trackTable();
    const qreal t = std::fmod(std::fmod(track, 1.0) + 1.0, 1.0);
    const auto above = std::upper_bound(table.cbegin(), table.cend(), t);
    const int i = qBound(1, int(above - table.cbegin()), table.size() - 1);
    const qreal span = table[i] - table[i - 1];
    return (i - 1 + (span > 0 ? (t - table[i - 1]) / span : 0.0)) / (table.size() - 1);
}

/**
 * The OKLCH ring and hue track are spaced as an HSV wheel is: at \p hsvHue (degrees) is the pure color of that
 * HSV hue, and picking there picks its OKLCH hue. Spaced by OKLCH hue, greens and blues took most of the ring.
 */
qreal oklchHueOfHsv(qreal hsvHue)
{
    const QVector<qreal> &hues = ringHues();
    qreal at = std::fmod(hsvHue, 360.0);
    if (at < 0) at += 360.0;
    const int i = qMin(int(at * 4), hues.size() - 2);
    const qreal along = at * 4 - i;
    return std::fmod(hues[i] + (hues[i + 1] - hues[i]) * along, 360.0);
}

/// Where OKLCH hue \p oklchHue is on the HSV-spaced ring and track, in HSV degrees (see oklchHueOfHsv())
qreal hsvHueOfOklch(qreal oklchHue)
{
    const QVector<qreal> &hues = ringHues();
    qreal h = std::fmod(oklchHue - hues.first(), 360.0);
    if (h < 0) h += 360.0;
    h += hues.first();
    const auto above = std::upper_bound(hues.cbegin(), hues.cend(), h);
    const int i = qBound(1, int(above - hues.cbegin()), hues.size() - 1);
    const qreal span = hues[i] - hues[i - 1];
    const qreal along = span > 0 ? (h - hues[i - 1]) / span : 0.0;
    return std::fmod((i - 1 + along) * 0.25, 360.0);
}

/// At HSV hue \p hue (0..1), into \p s and \p v the color as light (OKLCH) as \p lightness at saturation \p saturation
void keptLightness(qreal hue, qreal lightness, qreal saturation, qreal &s, qreal &v)
{
    auto lightnessAt = [hue](qreal sat, qreal val) { return oklchFromRgb(QColor::fromHsvF(hue, sat, val)).l; };
    auto solve = [lightness](const std::function<qreal(qreal)> &of) {
        qreal low = 0.0, high = 1.0;
        for (int i = 0; i < 20; i++) {
            const qreal middle = (low + high) / 2;
            if (of(middle) < lightness) low = middle;
            else high = middle;
        }
        return (low + high) / 2;
    };
    if (lightnessAt(saturation, 1.0) >= lightness) {
        s = saturation;
        v = solve([&](qreal value) { return lightnessAt(saturation, value); });
    } else {
        v = 1.0;
        s = 1.0 - solve([&](qreal w) { return lightnessAt(1.0 - w, 1.0); });
    }
}

/// Darkens \p color to mark the area past the edge of sRGB
QRgb veiled(const QColor &color)
{
    const qreal veil = 0.66;
    return qRgb(qRound(color.red() * (1 - veil) + 13 * veil), qRound(color.green() * (1 - veil) + 18 * veil),
                qRound(color.blue() * (1 - veil) + 24 * veil));
}

/// Clears the pixels of \p image outside \p shape, with antialiased edges
void clipTo(QImage &image, const QPainterPath &shape)
{
    QImage mask(image.size(), QImage::Format_ARGB32_Premultiplied);
    mask.fill(Qt::transparent);
    {
        QPainter painter(&mask);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.fillPath(shape, Qt::black);
    }
    QPainter painter(&image);
    painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
    painter.drawImage(0, 0, mask);
}

/// Where the hues are: around a ring, or down a strip beside the shape
enum class HueLayout { Ring, Strip };
/// The shape the hue's colors are picked in: HSV's triangle or square, or OKLCH's lightness by chroma
enum class PickerShape { Triangle, Square, Oklch };

/// What a mask has no use for, while one is painted on
constexpr qreal stillOpacity = 0.35;

/**
 * The picker: the hues around a ring (clockwise from red at the top) or down a strip beside the shape, and the shape
 * the hue's colors are picked in. HSV's triangle has black at the top and white and the pure hue at the bottom
 * corners, as Krita's Advanced Color Selector draws it; HSV's square has saturation across and value up; OKLCH's
 * has chroma across and lightness up, with the colors past sRGB veiled and its edge drawn.
 */
class ColorPicker : public QWidget
{
public:
    /// The hue as HSV has it, 0..1
    std::function<void(qreal hue)> huePicked;
    std::function<void(qreal s, qreal v)> svPicked;
    std::function<void(qreal chroma, qreal lightness)> planePicked;

    explicit ColorPicker(QWidget *parent) : QWidget(parent)
    {
        setMinimumSize(140, 140);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        setCursor(Qt::CrossCursor);
        // a long press here picks a color; it must not open a context menu
        setProperty("ownLongPress", true);
    }

    /// Asks for the height that makes its shape as tall as it is wide, and takes no more
    bool squared {false};
    /// How far the knobs reach past the edges
    static constexpr int knobRoom = KisModernStyle::space1;

    QSize sizeHint() const override { return QSize(240, squared && width() >= minimumWidth() ? qMax(minimumHeight(), heightFor(width())) : 240); }

    /// The height that leaves no room around the shape at \p width
    int heightFor(int width) const
    {
        if (m_layout == HueLayout::Strip) return qMax(0, int(std::ceil(width - stripWidth - KisModernStyle::space1)));
        return width;
    }

    void fitHeight()
    {
        if (!squared) return;
        // stretched, it looks broken: a taller panel leaves the rest to what stands beside it
        setMaximumHeight(qMax(minimumHeight(), heightFor(width())));
        updateGeometry();
    }

    void setStyle(HueLayout layout, PickerShape shape)
    {
        if (layout == m_layout && shape == m_shape) return;
        m_layout = layout;
        m_shape = shape;
        m_hues = QImage();
        m_plane = QImage();
        fitHeight();
        update();
    }

    /// Drawn in gray, the hues still: a mask has no colors
    void setGray(bool gray)
    {
        if (gray == m_gray) return;
        m_gray = gray;
        m_hues = QImage();
        m_plane = QImage();
        update();
    }

    /// The color as HSV's hue, saturation and value, 0..1
    void setHsv(qreal hue, qreal s, qreal v, const QColor &rgb)
    {
        if (hue != m_hue) m_plane = QImage();
        m_hue = hue;
        m_s = s;
        m_v = v;
        m_rgb = rgb;
        update();
    }

    /// The color as OKLCH, its hue where the pure color of that hue is
    void setOklch(const Oklch &color, const QColor &rgb)
    {
        if (color.h != m_color.h || !m_widest) {
            m_plane = QImage();
            m_widest = cuspOf(color.h).c;
        }
        m_color = color;
        m_hue = hsvHueOfOklch(color.h) / 360.0;
        m_rgb = rgb;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        const qreal dpr = devicePixelRatioF();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        if (m_gray) painter.setOpacity(stillOpacity);
        paintHues(painter, dpr);
        painter.setOpacity(1.0);
        paintShape(painter, dpr);
        if (!m_gray) {
            const QColor pure = QColor::fromHsvF(std::fmod(m_hue, 1.0), 1.0, 1.0);
            const qreal radius = (m_layout == HueLayout::Ring ? ringWidth() : stripWidth) / 2 + 2;
            drawKnob(painter, whole(huePoint(), radius), radius, pure);
        }
        drawKnob(painter, whole(shapePoint(), 8), 8, m_rgb);
    }

    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        if (event->oldSize().width() != width()) fitHeight();
        m_hues = QImage();
        m_plane = QImage();
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        m_part = partAt(event->pos());
        if (m_gray && m_part == Hues) m_part = None;
        if (m_part == None) return;
        pick(m_part, event->pos());
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_part != None && (event->buttons() & Qt::LeftButton)) pick(m_part, event->pos());
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) m_part = None;
    }

private:
    enum Part { None, Hues, Shape };
    static constexpr qreal stripWidth = 18;

    QPointF center() const { return QRectF(rect()).center(); }

    /// \p at moved just enough that a knob there isn't cut off by the picker's edges
    QPointF whole(const QPointF &at, qreal radius) const
    {
        const qreal room = radius + 1;
        return QPointF(qBound(room, at.x(), qMax(room, width() - room)), qBound(room, at.y(), qMax(room, height() - room)));
    }

    qreal outerRadius() const { return qMin(width(), height()) / 2.0 - 1; }
    qreal ringWidth() const { return qBound(10.0, outerRadius() * 0.11, 18.0); }
    qreal innerRadius() const { return outerRadius() - ringWidth(); }

    /// Where the shape is: a square inside the ring with a small gap, or beside the strip; on whole pixels
    QRectF planeRect() const
    {
        if (m_layout == HueLayout::Strip) {
            // room around for the knobs, which reach past the edges
            const QRectF area = QRectF(rect()).adjusted(knobRoom, knobRoom, -knobRoom, -knobRoom);
            // all of it: the shape has two axes, neither needs the other's length
            return QRectF(area.left(), area.top(), std::floor(qMax(1.0, area.width() - stripWidth - KisModernStyle::space1)), std::floor(qMax(1.0, area.height())));
        }
        const qreal side = std::floor((innerRadius() - 6) * std::sqrt(2.0));
        const QPointF c = center();
        return QRectF(std::round(c.x() - side / 2), std::round(c.y() - side / 2), side, side);
    }

    QRectF stripRect() const
    {
        const QRectF plane = planeRect();
        return QRectF(plane.right() + KisModernStyle::space1, plane.top(), stripWidth, plane.height());
    }

    /// The triangle's corners, scaled by \p scale: black at the top, white at the bottom left, the pure hue at the
    /// bottom right
    void corners(QPointF &black, QPointF &white, QPointF &pure, qreal scale = 1.0) const
    {
        if (m_layout == HueLayout::Ring) {
            // in the circle just inside the ring
            const QPointF c = center() * scale;
            const qreal r = (innerRadius() - 4) * scale;
            black = c + QPointF(0, -r);
            white = c + QPointF(-r * std::sqrt(3.0) / 2, r / 2);
            pure = c + QPointF(r * std::sqrt(3.0) / 2, r / 2);
        } else {
            const QRectF plane = planeRect();
            black = QPointF(plane.center().x(), plane.top()) * scale;
            white = plane.bottomLeft() * scale;
            pure = plane.bottomRight() * scale;
        }
    }

    QPointF huePoint() const
    {
        if (m_layout == HueLayout::Strip) {
            const QRectF strip = stripRect();
            return QPointF(strip.center().x(), strip.top() + trackOfHsv(m_hue) * strip.height());
        }
        const qreal angle = trackOfHsv(m_hue) * 2 * M_PI;
        return center() + (outerRadius() - ringWidth() / 2) * QPointF(std::sin(angle), -std::cos(angle));
    }

    QPointF shapePoint() const
    {
        const QRectF plane = planeRect();
        switch (m_shape) {
        case PickerShape::Triangle: {
            QPointF black, white, pure;
            corners(black, white, pure);
            const QPointF left = black + (white - black) * m_v;
            return left + (black + (pure - black) * m_v - left) * m_s;
        }
        case PickerShape::Square:
            return QPointF(plane.left() + m_s * plane.width(), plane.top() + (1.0 - m_v) * plane.height());
        case PickerShape::Oklch:
            return QPointF(plane.left() + qMin(1.0, m_color.c / m_widest) * plane.width(), plane.top() + (1.0 - m_color.l) * plane.height());
        }
        return plane.center();
    }

    Part partAt(const QPoint &pos) const
    {
        if (m_layout == HueLayout::Strip) {
            const QRectF strip = stripRect();
            if (pos.y() < strip.top() - 8 || pos.y() > strip.bottom() + 8) return None;
            return pos.x() >= strip.left() - KisModernStyle::hairline ? Hues : Shape;
        }
        const QPointF offset = QPointF(pos) - center();
        const qreal distance = std::hypot(offset.x(), offset.y());
        if (distance > outerRadius() + 2) return None;
        // the whole inside of the ring belongs to the shape, so that its corners are easy to reach
        return distance >= innerRadius() - 2 ? Hues : Shape;
    }

    void pick(Part part, const QPoint &pos)
    {
        if (part == Hues) {
            const QRectF strip = stripRect();
            const qreal hue = m_layout == HueLayout::Ring ? ringAngleAt(QPointF(pos) - center()) / 360.0
                                                          : qBound(0.0, (pos.y() - strip.top()) / strip.height(), 0.9999);
            if (huePicked) huePicked(hsvOfTrack(hue));
            return;
        }
        const QRectF plane = planeRect();
        const qreal x = qBound(0.0, (pos.x() - plane.left()) / plane.width(), 1.0);
        const qreal y = qBound(0.0, (pos.y() - plane.top()) / plane.height(), 1.0);
        switch (m_shape) {
        case PickerShape::Triangle: {
            // outside the triangle, the nearest row, then the nearest point on it
            QPointF black, white, pure;
            corners(black, white, pure);
            const qreal v = qBound(0.0, (pos.y() - black.y()) / (white.y() - black.y()), 1.0);
            const QPointF left = black + (white - black) * v;
            const qreal rowLength = (black.x() + (pure.x() - black.x()) * v) - left.x();
            // at the apex every saturation gives black, so keep the current one
            const qreal s = rowLength < 1.0 ? m_s : qBound(0.0, (pos.x() - left.x()) / rowLength, 1.0);
            if (svPicked) svPicked(s, v);
            break;
        }
        case PickerShape::Square:
            if (svPicked) svPicked(x, 1.0 - y);
            break;
        case PickerShape::Oklch: {
            // past the gamut's edge, the nearest point on it as the eye measures on screen: dragged past the tip,
            // the most vivid color, not the one level with the pointer
            qreal px = x, py = y;
            if (m_widest * x > maxChroma(1.0 - y, m_color.h)) {
                const QPointF at(x * plane.width(), y * plane.height());
                qreal nearest = std::numeric_limits<qreal>::max();
                const int samples = 96;
                for (int i = 0; i <= samples; i++) {
                    const qreal row = qreal(i) / samples;
                    const qreal edge = qMin(1.0, maxChroma(1.0 - row, m_color.h) / m_widest);
                    const QPointF on(edge * plane.width(), row * plane.height());
                    const qreal distance = QPointF::dotProduct(on - at, on - at);
                    if (distance < nearest) {
                        nearest = distance;
                        px = edge;
                        py = row;
                    }
                }
            }
            if (planePicked) planePicked(m_widest * px, 1.0 - py);
            break;
        }
        }
    }

    void paintHues(QPainter &painter, qreal dpr)
    {
        if (m_layout == HueLayout::Strip) {
            // close stops: between them the pure colors run straight in RGB
            const QRectF strip = stripRect();
            QLinearGradient hues(strip.topLeft(), strip.bottomLeft());
            for (int i = 0; i <= 72; i++) {
                const QColor hue = QColor::fromHsvF(hsvOfTrack(i / 72.0), 1.0, 1.0);
                hues.setColorAt(i / 72.0, m_gray ? KisStudioMaskColors::grayOf(hue) : hue);
            }
            painter.fillPath(KisModernStyle::squircle(strip, stripWidth / 2), hues);
            return;
        }
        const QSize pixels = size() * dpr;
        if (m_hues.size() != pixels) {
            m_hues = QImage(pixels, QImage::Format_ARGB32_Premultiplied);
            m_hues.fill(Qt::transparent);
            const QPointF c(pixels.width() / 2.0, pixels.height() / 2.0);
            const qreal outer = outerRadius() * dpr;
            const qreal inner = innerRadius() * dpr;
            for (int y = 0; y < pixels.height(); y++) {
                QRgb *line = reinterpret_cast<QRgb *>(m_hues.scanLine(y));
                for (int x = 0; x < pixels.width(); x++) {
                    const QPointF offset(x + 0.5 - c.x(), y + 0.5 - c.y());
                    const qreal distance = std::hypot(offset.x(), offset.y());
                    if (distance > inner - 2 && distance < outer + 2) line[x] = QColor::fromHsvF(hsvOfTrack(ringAngleAt(offset) / 360.0), 1.0, 1.0).rgb();
                }
            }
            QPainterPath ring;
            ring.addEllipse(c, outer, outer);
            ring.addEllipse(c, inner, inner);
            clipTo(m_hues, ring);
            if (m_gray) makeGray(m_hues);
            m_hues.setDevicePixelRatio(dpr);
        }
        painter.drawImage(0, 0, m_hues);
    }

    void paintShape(QPainter &painter, qreal dpr)
    {
        const QRectF plane = planeRect();
        if (m_shape == PickerShape::Triangle) {
            if (m_plane.size() != size() * dpr) {
                m_plane = renderTriangle(size() * dpr, dpr);
                if (m_gray) makeGray(m_plane);
            }
            painter.drawImage(0, 0, m_plane);
            return;
        }
        const QSize pixels = (plane.size() * dpr).toSize();
        if (m_plane.size() != pixels) {
            m_plane = m_shape == PickerShape::Square ? renderSquare(pixels, dpr) : renderOklch(pixels, dpr);
            if (m_gray) makeGray(m_plane);
        }
        painter.save();
        painter.setClipPath(KisModernStyle::squircle(plane, KisModernStyle::tileRadius));
        painter.drawImage(plane.topLeft(), m_plane);
        painter.restore();
    }

    static void makeGray(QImage &image)
    {
        for (int y = 0; y < image.height(); y++) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < image.width(); x++) {
                const int alpha = qAlpha(line[x]);
                if (!alpha) continue;
                const int level = KisStudioMaskColors::grayOf(QColor(qUnpremultiply(line[x]))).red();
                line[x] = qPremultiply(qRgba(level, level, level, alpha));
            }
        }
    }

    QImage renderTriangle(const QSize &pixels, qreal dpr) const
    {
        QImage image(pixels, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPointF black, white, pure;
        corners(black, white, pure, dpr);
        // at a fixed hue, HSV is v * ((1 - s) * white + s * pure hue) in encoded RGB
        const QColor hue = QColor::fromHsvF(std::fmod(m_hue, 1.0), 1.0, 1.0);
        const qreal pr = hue.redF(), pg = hue.greenF(), pb = hue.blueF();
        const int top = qMax(0, int(black.y()) - 1);
        const int bottom = qMin(pixels.height() - 1, int(white.y()) + 1);
        const int left = qMax(0, int(white.x()) - 1);
        const int right = qMin(pixels.width() - 1, int(pure.x()) + 1);
        for (int y = top; y <= bottom; y++) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            const qreal v = qBound(0.0, (y + 0.5 - black.y()) / (white.y() - black.y()), 1.0);
            const qreal rowStart = black.x() + (white.x() - black.x()) * v;
            const qreal rowLength = black.x() + (pure.x() - black.x()) * v - rowStart;
            for (int x = left; x <= right; x++) {
                // also fill past the edges, clamped, so that the antialiased border gets the edge color
                const qreal s = rowLength > 0 ? qBound(0.0, (x + 0.5 - rowStart) / rowLength, 1.0) : 0.0;
                line[x] = qRgb(qRound(255 * v * (1 - s + s * pr)), qRound(255 * v * (1 - s + s * pg)), qRound(255 * v * (1 - s + s * pb)));
            }
        }
        QPainterPath triangle;
        triangle.moveTo(black);
        triangle.lineTo(pure);
        triangle.lineTo(white);
        triangle.closeSubpath();
        clipTo(image, triangle);
        image.setDevicePixelRatio(dpr);
        return image;
    }

    QImage renderSquare(const QSize &pixels, qreal dpr) const
    {
        QImage image(pixels, QImage::Format_ARGB32_Premultiplied);
        const QColor hue = QColor::fromHsvF(std::fmod(m_hue, 1.0), 1.0, 1.0);
        const qreal pr = hue.redF(), pg = hue.greenF(), pb = hue.blueF();
        for (int y = 0; y < pixels.height(); y++) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            const qreal v = 1.0 - qreal(y) / qMax(1, pixels.height() - 1);
            for (int x = 0; x < pixels.width(); x++) {
                const qreal s = qreal(x) / qMax(1, pixels.width() - 1);
                line[x] = qRgb(qRound(255 * v * (1 - s + s * pr)), qRound(255 * v * (1 - s + s * pg)), qRound(255 * v * (1 - s + s * pb)));
            }
        }
        image.setDevicePixelRatio(dpr);
        return image;
    }

    QImage renderOklch(const QSize &pixels, qreal dpr) const
    {
        QImage image(pixels, QImage::Format_ARGB32_Premultiplied);
        if (pixels.isEmpty()) return image;
        const qreal h = m_color.h;
        // made again at every hue while the ring is dragged: the hue's angle once, and 8-bit sRGB found among
        // the 255 steps' linear thresholds rather than through a power per channel and pixel
        const qreal cosH = std::cos(h * M_PI / 180.0);
        const qreal sinH = std::sin(h * M_PI / 180.0);
        static const std::array<qreal, 255> steps = []() {
            std::array<qreal, 255> thresholds;
            for (int i = 0; i < 255; i++) thresholds[i] = toLinear((i + 0.5) / 255.0);
            return thresholds;
        }();
        auto channel = [](qreal linear) { return int(std::upper_bound(steps.begin(), steps.end(), linear) - steps.begin()); };
        auto rgbAt = [&](qreal l, qreal c) {
            const qreal A = c * cosH;
            const qreal B = c * sinH;
            const qreal lc = l + 0.3963377774 * A + 0.2158037573 * B;
            const qreal mc = l - 0.1055613458 * A - 0.0638541728 * B;
            const qreal sc = l - 0.0894841775 * A - 1.2914855480 * B;
            const qreal L = lc * lc * lc, M = mc * mc * mc, S = sc * sc * sc;
            return qRgb(channel(4.0767416621 * L - 3.3077115913 * M + 0.2309699292 * S),
                        channel(-1.2684380046 * L + 2.6097574011 * M - 0.3413193965 * S),
                        channel(-0.0041960863 * L - 0.7034186147 * M + 1.7076147010 * S));
        };
        QPolygonF edge;
        for (int y = 0; y < pixels.height(); y++) {
            QRgb *line = reinterpret_cast<QRgb *>(image.scanLine(y));
            const qreal l = 1.0 - qreal(y) / qMax(1, pixels.height() - 1);
            const qreal widest = maxChroma(l, h);
            const QRgb past = veiled(rgbFromOklch({l, widest, h}));
            for (int x = 0; x < pixels.width(); x++) {
                const qreal c = m_widest * x / qMax(1, pixels.width() - 1);
                line[x] = c <= widest ? rgbAt(l, c) : past;
            }
            edge << QPointF(qMin(1.0, widest / m_widest) * (pixels.width() - 1) + 0.5, y + 0.5);
        }
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(QPen(QColor(255, 255, 255, 140), 1.2 * dpr));
        painter.drawPolyline(edge);
        painter.end();
        image.setDevicePixelRatio(dpr);
        return image;
    }

    HueLayout m_layout {HueLayout::Ring};
    PickerShape m_shape {PickerShape::Oklch};
    /// The most chroma its hue has, at the plane's right edge
    qreal m_widest {0.0};
    qreal m_hue {0.0};
    qreal m_s {0.0};
    qreal m_v {0.0};
    Oklch m_color {-1.0, -1.0, -1.0};
    QColor m_rgb;
    Part m_part {None};
    QImage m_hues;
    QImage m_plane;
    bool m_gray {false};
};

} // namespace

/// A small picture of a picker: the hues around a ring or down a strip, and the shape inside or beside them
static QIcon pickerIcon(HueLayout layout, PickerShape shape)
{
    const qreal dpr = 2.0;
    const qreal size = 20;
    QImage image(QSize(size * dpr, size * dpr), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    image.setDevicePixelRatio(dpr);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);

    // a faint dark edge, so light hues show on a light panel too
    const QPen edge(QColor(0, 0, 0, 70), 0.8);
    QRectF area;
    if (layout == HueLayout::Ring) {
        const QRectF bounds(1, 1, size - 2, size - 2);
        for (int i = 0; i < 72; i++) {
            painter.setBrush(QColor::fromHsvF(hsvOfTrack(i / 72.0), 1.0, 1.0));
            painter.drawPie(bounds, int((90 - i * 5) * 16), -6 * 16);
        }
        painter.setCompositionMode(QPainter::CompositionMode_Clear);
        painter.setBrush(Qt::black);
        painter.drawEllipse(bounds.center(), 6.4, 6.4);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(edge);
        painter.drawEllipse(bounds.adjusted(0.4, 0.4, -0.4, -0.4));
        painter.setPen(Qt::NoPen);
        area = QRectF(bounds.center() - QPointF(4.2, 4.2), QSizeF(8.4, 8.4));
    } else {
        QLinearGradient hues(QPointF(0, 1.5), QPointF(0, size - 1.5));
        for (int i = 0; i <= 12; i++) hues.setColorAt(i / 12.0, QColor::fromHsvF(hsvOfTrack(i / 12.0), 1.0, 1.0));
        painter.setBrush(hues);
        painter.setPen(edge);
        painter.drawRoundedRect(QRectF(size - 5.5, 1.5, 4, size - 3), 2, 2);
        area = QRectF(1.5, (size - 12.5) / 2, 12.5, 12.5);
    }

    const QColor hue = hueColor(35);
    // the hue's colors: white to the hue across, darkening toward black
    auto shaded = [&](const QPainterPath &shape, bool blackAtTop) {
        QLinearGradient across(area.topLeft(), area.topRight());
        across.setColorAt(0, Qt::white);
        across.setColorAt(1, hue);
        painter.fillPath(shape, across);
        QLinearGradient down(area.topLeft(), area.bottomLeft());
        down.setColorAt(blackAtTop ? 0 : 1, Qt::black);
        down.setColorAt(blackAtTop ? 1 : 0, QColor(0, 0, 0, 0));
        painter.fillPath(shape, down);
        painter.strokePath(shape, edge);
    };
    switch (shape) {
    case PickerShape::Triangle: {
        QPainterPath triangle;
        triangle.moveTo(area.center().x(), area.top());
        triangle.lineTo(area.bottomRight());
        triangle.lineTo(area.bottomLeft());
        triangle.closeSubpath();
        shaded(triangle, true);
        break;
    }
    case PickerShape::Square: {
        QPainterPath square;
        square.addRoundedRect(area, 1.5, 1.5);
        shaded(square, false);
        break;
    }
    case PickerShape::Oklch: {
        // lightness up, and the edge of sRGB bulging toward the hue
        QPainterPath square;
        square.addRoundedRect(area, 1.5, 1.5);
        QLinearGradient light(area.topLeft(), area.bottomLeft());
        light.setColorAt(0, Qt::white);
        light.setColorAt(0.45, hue);
        light.setColorAt(1, Qt::black);
        painter.fillPath(square, light);
        QPainterPath past;
        past.moveTo(area.topLeft());
        past.quadTo(QPointF(area.right() + area.width() * 0.2, area.center().y() - area.height() * 0.1), area.bottomLeft());
        past.lineTo(area.bottomRight());
        past.lineTo(area.topRight());
        past.closeSubpath();
        painter.fillPath(past.intersected(square), QColor(20, 22, 28, 170));
        painter.strokePath(square, edge);
        break;
    }
    }
    painter.end();
    return QIcon(QPixmap::fromImage(image));
}

namespace {

/// How a typed color is written: as a code, or as the numbers of a model
enum class ColorFormat { Hex, Rgb, RgbFloat, Oklch, Hsv };
/// A color as typed: a code, or a model's numbers
struct TypedColor {
    ColorFormat format {ColorFormat::Hex};
    QVector<qreal> parts;
    QColor code;
};

/**
 * Reads a color in any of the ways it is written: 00F2FC, #0ef, rgb(0, 242, 252), rgb(0 0.95 0.99), 0 242 252,
 * oklch(0.86 0.15 196), hsv(184, 100%, 99%), hsl(…). Bare numbers are red, green and blue.
 */
std::optional<TypedColor> readColor(const QString &text)
{
    const QString typed = text.trimmed().toLower();
    static const QRegularExpression code(QStringLiteral("^#?([0-9a-f]{3}|[0-9a-f]{6})$"));
    QRegularExpressionMatch match = code.match(typed);
    if (match.hasMatch()) {
        QString digits = match.captured(1);
        if (digits.size() == 3) digits = QString(digits[0]) + digits[0] + digits[1] + digits[1] + digits[2] + digits[2];
        return TypedColor{ColorFormat::Hex, {}, QColor(QLatin1Char('#') + digits)};
    }
    ColorFormat format = ColorFormat::Rgb;
    QString body = typed;
    bool hsl = false;
    static const QRegularExpression call(QStringLiteral("^([a-z]+)\\s*\\((.*)\\)$"));
    match = call.match(typed);
    if (match.hasMatch()) {
        const QString name = match.captured(1);
        body = match.captured(2);
        if (name == QLatin1String("rgb") || name == QLatin1String("rgba")) format = ColorFormat::Rgb;
        else if (name == QLatin1String("oklch")) format = ColorFormat::Oklch;
        else if (name == QLatin1String("hsv") || name == QLatin1String("hsb")) format = ColorFormat::Hsv;
        else if (name == QLatin1String("hsl") || name == QLatin1String("hsla")) hsl = true;
        else return std::nullopt;
    }
    const QStringList pieces = body.split(QRegularExpression(QStringLiteral("[\\s,;/]+")), Qt::SkipEmptyParts);
    if (pieces.size() < 3) return std::nullopt;
    QVector<qreal> values;
    QVector<bool> percent;
    bool fractions = true;
    for (int i = 0; i < 3; i++) {
        QString piece = pieces[i];
        percent << piece.endsWith(QLatin1Char('%'));
        piece.remove(QLatin1Char('%')).remove(QStringLiteral("°")).remove(QStringLiteral("deg"));
        bool ok = false;
        const qreal value = piece.toDouble(&ok);
        if (!ok) return std::nullopt;
        values << value;
        if (value > 1.0 || percent.last()) fractions = false;
    }
    if (hsl) {
        auto share = [&](int i) { return qBound(0.0, percent[i] || values[i] > 1.0 ? values[i] / 100.0 : values[i], 1.0); };
        const QColor rgb = QColor::fromHslF(std::fmod(std::fmod(values[0], 360.0) + 360.0, 360.0) / 360.0, share(1), share(2));
        return TypedColor{ColorFormat::Rgb, {qreal(rgb.red()), qreal(rgb.green()), qreal(rgb.blue())}, QColor()};
    }
    switch (format) {
    case ColorFormat::Rgb: {
        // 0 to 1 when every part is at most 1 and one has a point (rgb(1 1 1) counts to 255, rgb(1. 1. 1.) is white)
        const bool floats = fractions && body.contains(QLatin1Char('.'));
        for (int i = 0; i < 3; i++) {
            if (percent[i]) values[i] = values[i] / 100.0 * (floats ? 1.0 : 255.0);
            values[i] = qBound(0.0, values[i], floats ? 1.0 : 255.0);
        }
        return TypedColor{floats ? ColorFormat::RgbFloat : ColorFormat::Rgb, values, QColor()};
    }
    case ColorFormat::Oklch:
        // as CSS has it: lightness 100% is 1, chroma 100% is 0.4
        if (percent[0]) values[0] /= 100.0;
        if (percent[1]) values[1] *= 0.4 / 100.0;
        return TypedColor{ColorFormat::Oklch, {qBound(0.0, values[0], 1.0), qBound(0.0, values[1], 0.4), values[2]}, QColor()};
    case ColorFormat::Hsv:
        values[0] = std::fmod(std::fmod(values[0], 360.0) + 360.0, 360.0);
        for (int i = 1; i < 3; i++) {
            if (!percent[i] && values[i] <= 1.0 && pieces[i].contains(QLatin1Char('.'))) values[i] *= 100.0;
            values[i] = qBound(0.0, values[i], 100.0);
        }
        return TypedColor{ColorFormat::Hsv, values, QColor()};
    default:
        return std::nullopt;
    }
}

/// A button that opens on a click and, dragged, carries what \c dragged gives (a gradient)
class DragButton : public QToolButton
{
public:
    using QToolButton::QToolButton;
    std::function<KoAbstractGradientSP()> dragged;

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        m_pressed = event->pos();
        QToolButton::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if ((event->buttons() & Qt::LeftButton) && dragged
            && (event->pos() - m_pressed).manhattanLength() >= QApplication::startDragDistance()) {
            setDown(false);
            KisStudioGradientDrag::start(this, dragged());
            return;
        }
        QToolButton::mouseMoveEvent(event);
    }

private:
    QPoint m_pressed;
};

} // namespace

/// The hex code field: dimmed unless it has focus
class HexField : public QLineEdit
{
public:
    /// The color written as each format copies it, in ColorFormat order
    std::function<QStringList()> written;
    /// Where it is given its room by what it lies on, not by its text
    bool fitted {true};

    explicit HexField(QWidget *parent) : QLineEdit(parent)
    {
        fade();
        fit();
    }

protected:
    /// Copy, with nothing selected, copies the color in the format copied last (hex at first); Copy as, in any
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        QMenu *menu = createStandardContextMenu();
        const QStringList formats = written ? written() : QStringList();
        QAction *copy = nullptr;
        // Qt's own Copy, by its name, which some Qt versions follow with a tab and the shortcut
        const QString copyName = QCoreApplication::translate("QLineEdit", "&Copy");
        Q_FOREACH (QAction *action, menu->actions()) {
            const QString text = action->text();
            if (action->objectName() == QLatin1String("edit-copy") || text == copyName || text.startsWith(copyName + QLatin1Char('\t'))) {
                copy = action;
            }
        }
        if (copy && !hasSelectedText() && !formats.isEmpty()) {
            const QString chosen = formats.value(copyFormat(formats.size()));
            auto *color = new QAction(i18nc("@action:inmenu %1 is a color as written, like #00F2FC", "Copy %1", chosen), menu);
            connect(color, &QAction::triggered, this, [chosen]() { QApplication::clipboard()->setText(chosen); });
            QMenu *as = new QMenu(i18nc("@title:menu copying the color in another format", "Copy as"), menu);
            for (int i = 0; i < formats.size(); i++) {
                const QString text = formats[i];
                as->addAction(text, this, [i, text]() {
                    QApplication::clipboard()->setText(text);
                    KisConfig(false).writeEntry("StudioColorCopyFormat", i);
                });
            }
            menu->insertAction(copy, color);
            menu->insertMenu(copy, as);
            menu->removeAction(copy);
        }
        menu->exec(event->globalPos());
        delete menu;
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        // Ctrl+C with nothing selected: the color, as Copy has it
        const QStringList formats = written && event->matches(QKeySequence::Copy) && !hasSelectedText() ? written() : QStringList();
        if (!formats.isEmpty()) {
            QApplication::clipboard()->setText(formats.value(copyFormat(formats.size())));
            event->accept();
            return;
        }
        // Esc puts back what was there; either way the keys go back to the canvas, or B and E would be typed here
        if (event->key() == Qt::Key_Escape) {
            setText(m_before);
            setModified(false);
            KisStudioTools::focusCanvas(this);
            event->accept();
            return;
        }
        QLineEdit::keyPressEvent(event);
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) KisStudioTools::focusCanvas(this);
    }

    void focusInEvent(QFocusEvent *event) override
    {
        m_before = text();
        QLineEdit::focusInEvent(event);
        fade();
    }

    void focusOutEvent(QFocusEvent *event) override
    {
        QLineEdit::focusOutEvent(event);
        fade();
    }

    void changeEvent(QEvent *event) override
    {
        QLineEdit::changeEvent(event);
        if (event->type() == QEvent::PaletteChange && !m_fading) fade();
        if (event->type() == QEvent::FontChange) fit();
    }

private:
    /// As wide as a hex code in its font
    void fit()
    {
        if (!fitted) return;
        setFixedWidth(qMax(64, fontMetrics().horizontalAdvance(QStringLiteral("DDDDDD")) + 2 * KisModernStyle::space2));
    }

    void fade()
    {
        m_fading = true;
        QPalette palette = this->palette();
        QColor ink = QApplication::palette(this).color(QPalette::Text);
        ink.setAlphaF(hasFocus() ? 1.0 : 0.5);
        palette.setColor(QPalette::Text, ink);
        setPalette(palette);
        m_fading = false;
    }

    static int copyFormat(int count)
    {
        return qBound(0, KisConfig(true).readEntry("StudioColorCopyFormat", 0), count - 1);
    }

    bool m_fading {false};
private:
    /// The text when the field took the keys, put back by Esc
    QString m_before;
};

/**
 * The color now and the one before, side by side under the picker as one bar: a small difference shows best where two
 * colors touch. Before them the transparent one: on, it takes the current color's place. A press on the one before swaps them; either is dragged onto the canvas. Under the pointer it also has the color written out (a double click types another), the eyedropper and what else the panel can show.
 */
class NowBar : public QWidget
{
public:
    std::function<void()> swap;
    /// The transparent color, on or off
    std::function<void()> clear;
    std::function<void()> sample;
    std::function<void(const QPoint &globalPos)> menu;
    /// Back to the color from a pattern or a gradient
    std::function<void()> color;

    NowBar(HexField *hex, QWidget *parent) : QWidget(parent), m_hex(hex)
    {
        setFixedHeight(22);
        setMouseTracking(true);
        KisPopupCloser::markDragSource(this);
        hex->setParent(this);
        hex->fitted = false;
        hex->setMinimumWidth(0);
        hex->setMaximumWidth(QWIDGETSIZE_MAX);
        hex->hide();
        hex->installEventFilter(this);
    }

    void setColors(const QColor &now, const QColor &before)
    {
        m_now = now;
        m_before = before;
        update();
    }

    void setClear(bool on)
    {
        m_clear = on;
        update();
    }

    /// The pattern or the gradient in the color's place; null: the color
    void setPaint(KoResourceSP paint)
    {
        m_paint = paint;
        update();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_hex && event->type() == QEvent::FocusOut
            && static_cast<QFocusEvent *>(event)->reason() != Qt::PopupFocusReason) {
            // once what was typed is taken
            QMetaObject::invokeMethod(m_hex, "hide", Qt::QueuedConnection);
        }
        return QWidget::eventFilter(watched, event);
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            const QPoint pos = static_cast<QHelpEvent *>(event)->pos();
            const Part part = partAt(pos);
            const QString tip = part == Clear ? i18nc("@info:tooltip the transparent color, which erases", "Transparent")
                : part == Sample ? i18nc("@info:tooltip", "Sample a color")
                : part == Before ? i18nc("@info:tooltip the color painted with before the current one", "Last color")
                                 : QString();
            if (tip.isEmpty()) QToolTip::hideText();
            else QToolTip::showText(static_cast<QHelpEvent *>(event)->globalPos(), tip, this);
            return true;
        }
        return QWidget::event(event);
    }

    void resizeEvent(QResizeEvent *) override { m_hex->setGeometry(partRect(Now)); }

    void enterEvent(QEvent *) override { update(); }

    void leaveEvent(QEvent *) override
    {
        m_hover = None;
        update();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QPainterPath whole = KisModernStyle::squircle(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), KisModernStyle::tileRadius);
        painter.save();
        painter.setClipRect(partRect(Clear));
        painter.fillPath(whole, KisStudioClear::brush(this));
        painter.setClipRect(partRect(Now));
        painter.fillPath(whole, m_hex->isVisible() ? QBrush(palette().color(QPalette::Window)) : m_clear ? KisStudioClear::brush(this) : QBrush(m_now));
        if (hasPaint()) {
            QPainterPath half;
            half.addRect(partRect(Now));
            KisStudioPaint::paint(painter, half.intersected(whole), m_paint);
        }
        painter.setClipRect(partRect(Before));
        painter.fillPath(whole, m_before);
        painter.restore();
        QColor border = palette().color(QPalette::WindowText);
        border.setAlphaF(0.18);
        painter.strokePath(whole, QPen(border, 1));
        if (!underMouse()) return;
        if (!m_hex->isVisible() && !m_clear && !m_paint) {
            painter.setPen(inkOn(m_now, 0.75));
            painter.drawText(partRect(Now), Qt::AlignCenter, m_now.name().mid(1).toUpper());
        }
        const QRect sampleRect = partRect(Sample);
        const qreal dpr = devicePixelRatioF();
        QPixmap dropper = KisIconUtils::loadIcon(QStringLiteral("studio_sampler")).pixmap(QSize(16, 16) * dpr);
        {
            QPainter tint(&dropper);
            tint.setCompositionMode(QPainter::CompositionMode_SourceIn);
            tint.fillRect(QRect(QPoint(), dropper.size()), inkOn(m_before, m_hover == Sample ? 1.0 : 0.65));
        }
        painter.drawPixmap(QRectF(sampleRect.center() - QPoint(7, 7), QSizeF(16, 16)), dropper, QRectF(dropper.rect()));
        painter.setPen(Qt::NoPen);
        painter.setBrush(inkOn(m_before, m_hover == More ? 1.0 : 0.65));
        const QPointF middle = QRectF(partRect(More)).center();
        for (int i = -1; i <= 1; i++) painter.drawEllipse(middle + QPointF(i * 5, 0), 1.4, 1.4);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        m_pressed = event->button() == Qt::LeftButton ? partAt(event->pos()) : None;
        m_pressAt = event->pos();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const Part part = partAt(event->pos());
        if (part != m_hover) {
            m_hover = part;
            update();
        }
        if (m_pressed == None || (event->pos() - m_pressAt).manhattanLength() < KisModernStyle::dragDistance(event)) return;
        const Part dragged = m_pressed;
        m_pressed = None;
        // the transparent color is painted with, not dropped
        if (dragged == Clear || (dragged == Now && m_clear)) return;
        if (dragged == Now && m_paint) KisStudioPaint::startDrag(this, m_paint);
        else KisColorDrop::startDrag(this, dragged == Now ? m_now : m_before);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const Part part = m_pressed;
        m_pressed = None;
        if (part == None || part != partAt(event->pos())) return;
        if (part == Before && swap) swap();
        else if ((part == Clear || (part == Now && m_clear)) && clear) clear();
        else if (part == Now && m_paint && color) color();
        else if (part == Sample && sample) sample();
        else if (part == More && menu) menu(mapToGlobal(QPoint(partRect(More).left(), height())));
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || partAt(event->pos()) != Now || m_clear) {
            // a quick second press on the one before goes back again
            mousePressEvent(event);
            return;
        }
        m_pressed = None;
        m_hex->show();
        m_hex->raise();
        m_hex->setFocus(Qt::MouseFocusReason);
        m_hex->selectAll();
        update();
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        if (menu) menu(event->globalPos());
    }

private:
    enum Part { None, Clear, Now, Before, Sample, More };

    QRect partRect(Part part) const
    {
        const int first = height();
        const int half = first + (width() - first) / 2;
        const int button = height() + KisModernStyle::hairline;
        switch (part) {
        case Clear: return QRect(0, 0, first, height());
        case Now: return QRect(first, 0, half - first, height());
        case Before: return QRect(half, 0, width() - half, height());
        case Sample: return QRect(width() - 2 * button - KisModernStyle::hairline, 0, button, height());
        case More: return QRect(width() - button - KisModernStyle::hairline, 0, button, height());
        case None: break;
        }
        return QRect();
    }

    Part partAt(const QPoint &pos) const
    {
        for (Part part : {More, Sample, Clear, Now, Before}) {
            if (partRect(part).contains(pos)) return part;
        }
        return None;
    }

    bool hasPaint() const { return m_paint && !m_clear && !m_hex->isVisible(); }

    /// Black or white, whichever reads on \p color
    static QColor inkOn(const QColor &color, qreal alpha)
    {
        QColor ink = oklchFromRgb(color).l > 0.62 ? Qt::black : Qt::white;
        ink.setAlphaF(alpha);
        return ink;
    }

    HexField *m_hex;
    QColor m_now;
    QColor m_before;
    bool m_clear {false};
    KoResourceSP m_paint;
    Part m_hover {None};
    Part m_pressed {None};
    QPoint m_pressAt;
};

/**
 * How many stops brighter than white the color is painted, for images that can hold it (floating point):
 * a sun and the number. +1 is twice as bright as white, +2 four times. Dragged, typed, reset by a right click.
 */
/// The color's opacity as a strip from clear to solid over checks: drag or turn the wheel; right click makes it solid
class AlphaTrack : public QWidget
{
public:
    explicit AlphaTrack(QWidget *parent) : QWidget(parent)
    {
        setFixedHeight(14);
        setCursor(Qt::PointingHandCursor);
        setToolTip(i18nc("@info:tooltip the current color's opacity", "Opacity"));
    }

    std::function<void(qreal)> changed;

    void show(const QColor &color, qreal alpha)
    {
        m_color = color;
        m_alpha = alpha;
        update();
    }

protected:
    void set(qreal alpha)
    {
        m_alpha = qBound(0.0, alpha, 1.0);
        update();
        if (changed) changed(m_alpha);
    }
    qreal alphaAt(const QPoint &pos) const { return qreal(pos.x() - 4) / qMax(1, width() - 8); }
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) set(alphaAt(event->pos()));
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (event->buttons() & Qt::LeftButton) set(alphaAt(event->pos()));
    }
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->accept();
        set(1.0);
    }
    void wheelEvent(QWheelEvent *event) override
    {
        event->accept();
        if (event->angleDelta().y()) set(m_alpha + (event->angleDelta().y() > 0 ? 0.05 : -0.05));
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF track = QRectF(rect()).adjusted(0.5, 2.5, -0.5, -2.5);
        const QPainterPath shape = KisModernStyle::squircle(track, track.height() / 2);
        painter.save();
        painter.setClipPath(shape);
        const qreal cell = track.height() / 2;
        for (int i = 0; i * cell < track.width(); i++) {
            for (int j = 0; j < 2; j++) {
                painter.fillRect(QRectF(track.left() + i * cell, track.top() + j * cell, cell, cell), (i + j) % 2 ? QColor(200, 200, 200) : QColor(255, 255, 255));
            }
        }
        QColor clear = m_color;
        clear.setAlphaF(0.0);
        QColor solid = m_color;
        solid.setAlphaF(1.0);
        QLinearGradient ramp(track.topLeft(), track.topRight());
        ramp.setColorAt(0, clear);
        ramp.setColorAt(1, solid);
        painter.fillRect(track, ramp);
        painter.restore();
        // the value: a ring on the strip
        const qreal x = 4 + m_alpha * (width() - 8);
        painter.setPen(QPen(palette().color(QPalette::WindowText), 1.5));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(QPointF(x, height() / 2.0), height() / 2.0 - 1.5, height() / 2.0 - 1.5);
    }

private:
    QColor m_color {Qt::black};
    qreal m_alpha {1.0};
};

class IntensityChip : public QWidget
{
public:
    std::function<void(qreal stops)> changed;

    explicit IntensityChip(QWidget *parent)
        : QWidget(parent)
    {
        setMouseTracking(true);
        setAttribute(Qt::WA_Hover);
        setFixedSize(qMax(30, fontMetrics().horizontalAdvance(QStringLiteral("+10.0")) + KisModernStyle::space1), 22);
        setCursor(Qt::SizeHorCursor);
    }

    void setStops(qreal stops)
    {
        m_stops = stops;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QColor ink = palette().color(QPalette::WindowText);
        // one tile: how far past white fills it, and the number takes the sun's place
        const QPainterPath tile = KisModernStyle::squircle(QRectF(rect()), KisModernStyle::cornerRadius);
        QColor fill = ink;
        fill.setAlphaF(underMouse() ? 0.12 : 0.06);
        painter.fillPath(tile, fill);
        if (m_stops > 0.0) {
            QPainterPath part;
            part.addRect(0, 0, width() * m_stops / maxStops, height());
            fill.setAlphaF(0.16);
            painter.fillPath(tile.intersected(part), fill);
            painter.setPen(ink);
            if (!m_editing) painter.drawText(rect(), Qt::AlignCenter, text());
            return;
        }
        if (m_editing) return;
        const QColor shown = underMouse() ? ink : KisModernStyle::secondaryInk(ink);
        const QPointF sun = QRectF(rect()).center();
        painter.setPen(Qt::NoPen);
        painter.setBrush(shown);
        painter.drawEllipse(sun, 2.8, 2.8);
        painter.setPen(QPen(shown, 1.3, Qt::SolidLine, Qt::RoundCap));
        for (int i = 0; i < 8; i++) {
            const qreal a = i * M_PI / 4.0;
            const QPointF ray(std::cos(a), std::sin(a));
            painter.drawLine(sun + ray * 4.6, sun + ray * 6.4);
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        m_pressed = true;
        m_moved = false;
        m_pressX = event->pos().x();
        m_pressStops = m_stops;
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_pressed) return;
        if (!m_moved && qAbs(event->pos().x() - m_pressX) <= KisModernStyle::dragDistance(event)) return;
        if (!m_moved) {
            // from here, without a jump by the distance it took to start
            m_pressX = event->pos().x();
        }
        m_moved = true;
        // a stop doubles the light: one for each doubling's drag; Shift: finer
        const qreal fine = event->modifiers() & Qt::ShiftModifier ? KisValueSteps::fine : 1.0;
        set(m_pressStops + (event->pos().x() - m_pressX) * fine / KisValueSteps::pixelsPerDoubling);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) m_pressed = false;
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        m_editing = true;
        QLineEdit *editor = KisStudioInlineEdit::open(this, rect(), QString::number(m_stops, 'f', 1), Qt::AlignCenter, font(),
                                                      [this](const QString &typed) {
            bool ok = false;
            const qreal stops = QLocale().toDouble(QString(typed).remove(QLatin1Char('+')).trimmed(), &ok);
            if (!ok) return;
            set(stops);
        });
        connect(editor, &QObject::destroyed, this, [this]() {
            m_editing = false;
            update();
        });
        update();
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->accept();
        if (qFuzzyIsNull(m_stops)) return;
        set(0.0);
    }

    void wheelEvent(QWheelEvent *event) override
    {
        event->accept();
        const int steps = KisModernStyle::wheelSteps(event, this);
        if (steps) set(m_stops + steps / KisValueSteps::notchesPerDoubling);
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::Enter || event->type() == QEvent::Leave) update();
        if (event->type() == QEvent::ToolTip) {
            QStringList gestures = KisStudioTips::valueGestures();
            gestures << KisStudioTips::scrollStep();
            const QString tip = KisStudioTips::tip(i18nc("@info:tooltip", "Intensity: light past white, each +1 doubles it"), gestures);
            QToolTip::showText(static_cast<QHelpEvent *>(event)->globalPos(), KisStudioTips::html(tip), this);
            return true;
        }
        return QWidget::event(event);
    }

private:
    QString text() const
    {
        return m_stops > 0.0 ? QLatin1Char('+') + QLocale().toString(m_stops, 'f', 1) : QStringLiteral("0");
    }

    void set(qreal stops)
    {
        stops = qBound(0.0, std::round(stops * 10.0) / 10.0, maxStops);
        if (qFuzzyCompare(stops + 1.0, m_stops + 1.0)) return;
        m_stops = stops;
        update();
        if (changed) changed(stops);
    }

    static constexpr qreal maxStops = 10.0;
    qreal m_stops {0.0};
    qreal m_pressStops {0.0};
    int m_pressX {0};
    bool m_pressed {false};
    bool m_moved {false};
    bool m_editing {false};
};

/// The linear space with sRGB's primaries that intensity is applied in: what is past white stays past it there
const KoColorSpace *linearSpace()
{
    KoColorSpaceRegistry *registry = KoColorSpaceRegistry::instance();
    return registry->colorSpace(RGBAColorModelID.id(), Float32BitsColorDepthID.id(), registry->p709G10Profile());
}

struct KisStudioColorPanel::Private
{
    QPointer<KoCanvasBase> canvas;
    /// The image that keeps the colors painted with (saved in its .kra)
    QPointer<KisDocument> document;
    QList<QMetaObject::Connection> canvasConnections;

    ColorPicker *picker {nullptr};
    NowBar *nowBar {nullptr};
    KisStudioGradientStrip *gradient {nullptr};
    /// The strip's own edit going to the canvas, not to be shown back to it
    bool applyingGradient {false};
    HexField *hex {nullptr};
    IntensityChip *intensityChip {nullptr};
    /// Stops brighter than white the color is painted, in images that can hold it
    qreal intensity {0.0};
    QMap<HueLayout, QAction *> layoutActions;
    QMap<PickerShape, QAction *> shapeActions;
    QAction *keepAction {nullptr};

    HueLayout layout {HueLayout::Ring};
    PickerShape shape {PickerShape::Oklch};
    /// Turning the hue in an HSV shape keeps how light the color looks
    bool keepLightness {true};
    Oklch color;
    /// The chroma last chosen; changing lightness or hue keeps as much of it as fits in sRGB
    qreal heldChroma {0.0};
    qreal hsvHue {0.0}, hsvS {0.0}, hsvV {0.0}; ///< 0..1
    /// The lightness and saturation last chosen in an HSV shape, which turning the hue keeps as it can
    qreal heldLightness {0.0}, heldSaturation {0.0};
    /// The color shown, in 8 bits
    QColor current;
    /// A mask is painted on, which has only grays
    bool gray {false};
    /// The color at full precision, as the canvas has it
    KoColor currentColor;
    /// The one painted with before it: Krita's background color, which the Studio keeps so (KisStudioToolRail)
    std::optional<KoColor> previous;

    /// Set while the panel sets the color itself, so that its echo isn't taken for an outside change
    bool applying {false};
    AlphaTrack *alphaTrack {nullptr};
    qreal alpha {1.0};

    void applyColor(const KoColor &picked)
    {
        // the opacity on the alpha track stays as hues and shades are picked
        KoColor color = picked;
        if (alphaTrack && alphaTrack->isVisible()) color.setOpacity(alpha);
        currentColor = color;
        if (!canvas || !canvas->resourceManager()) return;
        applying = true;
        canvas->resourceManager()->setForegroundColor(color);
        applying = false;
    }

    /// Updates both the OKLCH and the HSV coordinates from a color set elsewhere
    void readCoordinates(const QColor &rgb)
    {
        const Oklch picked = oklchFromRgb(rgb);
        color.l = picked.l;
        color.c = picked.c;
        heldChroma = picked.c;
        // grays have no hue: keep the current one
        if (picked.c > 0.012) color.h = picked.h;
        qreal h, s, v;
        rgb.getHsvF(&h, &s, &v);
        if (h >= 0.0 && s > 0.01) hsvHue = h;
        hsvS = s;
        hsvV = v;
        heldLightness = picked.l;
        heldSaturation = s;
    }

    /**
     * At a new hue, the value that keeps the color as light as the one last chosen, at the saturation last chosen.
     * Where even full value is too dark for that (a light yellow turned to blue), less saturation instead, which
     * comes back when the hue turns back.
     */
    void holdLightness()
    {
        keptLightness(hsvHue, heldLightness, heldSaturation, hsvS, hsvV);
    }

    void refresh()
    {
        picker->setStyle(layout, shape);
        if (shape == PickerShape::Oklch) picker->setOklch(color, current);
        else picker->setHsv(hsvHue, hsvS, hsvV, current);
        nowBar->setColors(current, previous ? previous->toQColor() : current);
        hex->setText(current.name().mid(1).toUpper());
    }

    /// The color as copied in each format (ColorFormat order), as CSS writes them where it can, each picker's coordinates kept
    QStringList written() const
    {
        const auto number = [](qreal value, int decimals) { return QString::number(value, 'f', decimals); };
        Oklch lch = color;
        if (shape != PickerShape::Oklch) {
            lch = oklchFromRgb(current);
            if (lch.c <= 0.012) lch.h = color.h;
        }
        qreal h, sat, val;
        current.getHsvF(&h, &sat, &val);
        if (shape != PickerShape::Oklch) {
            h = hsvHue;
            sat = hsvS;
            val = hsvV;
        } else if (h < 0.0) {
            h = hsvHue;
        }
        return {
            QLatin1Char('#') + current.name().mid(1).toUpper(),
            QStringLiteral("rgb(%1, %2, %3)").arg(current.red()).arg(current.green()).arg(current.blue()),
            QStringLiteral("rgb(%1, %2, %3)").arg(number(current.redF(), 3), number(current.greenF(), 3), number(current.blueF(), 3)),
            QStringLiteral("oklch(%1 %2 %3)").arg(number(lch.l, 3), number(lch.c, 3), number(lch.h, 0)),
            QStringLiteral("hsv(%1, %2%, %3%)").arg(number(h * 360.0, 0), number(sat * 100.0, 0), number(val * 100.0, 0)),
        };
    }

    /// A color typed in the hex field, in any format
    void pickWritten(const TypedColor &written)
    {
        const QVector<qreal> &parts = written.parts;
        QColor rgb;
        Oklch lch;
        switch (written.format) {
        case ColorFormat::Hex: rgb = written.code; break;
        case ColorFormat::Rgb: rgb = QColor(qRound(parts[0]), qRound(parts[1]), qRound(parts[2])); break;
        case ColorFormat::RgbFloat: rgb = QColor::fromRgbF(parts[0], parts[1], parts[2]); break;
        case ColorFormat::Oklch:
            lch = {parts[0], parts[1], std::fmod(std::fmod(parts[2], 360.0) + 360.0, 360.0)};
            // past what the screen shows: as vivid as it goes at this lightness and hue
            lch.c = qMin(lch.c, maxChroma(lch.l, lch.h));
            rgb = rgbFromOklch(lch);
            break;
        case ColorFormat::Hsv: rgb = QColor::fromHsvF(parts[0] / 360.0, parts[1] / 100.0, parts[2] / 100.0); break;
        }
        if (!rgb.isValid()) {
            // what was typed says no color: the field shows the one there is
            hex->setText(current.name().mid(1).toUpper());
            return;
        }
        setBase(rgb);
        // the model it was written in keeps its numbers, a gray's hue too
        if (written.format == ColorFormat::Oklch) {
            color = lch;
            // the chroma asked for is held, as the ring holds it, where the screen can't show it all
            heldChroma = parts[1];
        } else if (written.format == ColorFormat::Hsv) {
            hsvHue = parts[0] / 360.0;
            hsvS = parts[1] / 100.0;
            hsvV = parts[2] / 100.0;
        }
        refresh();
    }

    /// Shows a color set elsewhere. Taken by value, as it may be \c previous itself.
    void showColor(KoColor color)
    {
        // a color past white is shown as the color it is at white, and how many stops past
        QColor rgb;
        const qreal stops = intensityOf(color, rgb);
        if (rgb != current || !qFuzzyCompare(stops + 1.0, intensity + 1.0)) {
            current = rgb;
            intensity = stops;
            intensityChip->setStops(stops);
            readCoordinates(rgb);
            refresh();
        }
        currentColor = color;
    }

    /// The image's colors are floating point: they can be past white
    bool holdsBrighterThanWhite() const
    {
        auto *kisCanvas = dynamic_cast<KisCanvas2 *>(canvas.data());
        KisImageSP image = kisCanvas ? KisImageSP(kisCanvas->image()) : KisImageSP();
        if (!image) return false;
        const QString depth = image->colorSpace()->colorDepthId().id();
        return depth == Float16BitsColorDepthID.id() || depth == Float32BitsColorDepthID.id() || depth == Float64BitsColorDepthID.id();
    }

    bool showsIntensity() const
    {
        return holdsBrighterThanWhite() && KisSettingsRegistry::instance()->value(QStringLiteral("StudioColorIntensity")).toBool();
    }

    void updateIntensityShown()
    {
        intensityChip->setVisible(showsIntensity());
    }

    /// \p base made the intensity's stops brighter, where the image can hold it
    KoColor brightened(const KoColor &base) const
    {
        if (intensity <= 0.0 || !showsIntensity()) return base;
        KoColor light = base.convertedTo(linearSpace());
        float *pixel = reinterpret_cast<float *>(light.data());
        const float factor = float(std::exp2(intensity));
        for (int i = 0; i < 3; i++) pixel[i] *= factor;
        return light;
    }

    /// How many stops past white \p color is (0 if it isn't), and in \p base the color it is at white
    static qreal intensityOf(const KoColor &color, QColor &base)
    {
        base = color.toQColor();
        if (!color.colorSpace() || !color.colorSpace()->colorDepthId().id().startsWith(QLatin1Char('F'))) return 0.0;
        KoColor light = color.convertedTo(linearSpace());
        float *pixel = reinterpret_cast<float *>(light.data());
        const float brightest = qMax(pixel[0], qMax(pixel[1], pixel[2]));
        if (brightest <= 1.0001f) return 0.0;
        for (int i = 0; i < 3; i++) pixel[i] /= brightest;
        base = light.toQColor();
        return std::round(std::log2(brightest) * 10.0) / 10.0;
    }

    /// \p rgb as the layer takes it: a mask in gray
    QColor asPainted(const QColor &rgb) const { return gray ? KisStudioMaskColors::grayOf(rgb) : QColor::fromRgb(rgb.rgb()); }

    /// A new color at white, keeping the intensity
    void setBase(const QColor &rgb)
    {
        current = asPainted(rgb);
        readCoordinates(current);
        refresh();
        applyColor(brightened(koColorFromRgb(current)));
    }

    /// Shows the color and sends it to the canvas
    void setColor(const KoColor &color)
    {
        showColor(color);
        applyColor(currentColor);
    }

    /// Applies a color from a picker
    void pickColor(const QColor &rgb)
    {
        // keep the picked coordinates instead of deriving them from the color, so that the marker
        // follows the pointer even where the color doesn't change (e.g. along black)
        current = asPainted(rgb);
        refresh();
        applyColor(brightened(koColorFromRgb(current)));
    }

    void setStyle(HueLayout pickedLayout, PickerShape pickedShape)
    {
        layout = pickedLayout;
        shape = pickedShape;
        // each choice pictured as it would look with the other
        for (auto it = layoutActions.cbegin(); it != layoutActions.cend(); ++it) {
            it.value()->setIcon(pickerIcon(it.key(), shape));
            it.value()->setChecked(it.key() == layout);
        }
        for (auto it = shapeActions.cbegin(); it != shapeActions.cend(); ++it) {
            it.value()->setIcon(pickerIcon(layout, it.key()));
            it.value()->setChecked(it.key() == shape);
        }
        // OKLCH keeps lightness by itself
        keepAction->setVisible(shape != PickerShape::Oklch);
        // derive the new model's coordinates from the current color
        if (current.isValid()) readCoordinates(current);
        refresh();
    }
};

namespace {
/// The config values of each HueLayout and PickerShape, in enum order
const QStringList layoutNames = {QStringLiteral("ring"), QStringLiteral("strip")};
const QStringList shapeNames = {QStringLiteral("triangle"), QStringLiteral("square"), QStringLiteral("oklch")};

/// Holds the row of colors and the palette, and says when what shows in it changed
class PaletteSlot : public QWidget
{
public:
    std::function<void()> changed;

    using QWidget::QWidget;

protected:
    bool event(QEvent *event) override
    {
        const bool taken = QWidget::event(event);
        if (event->type() == QEvent::LayoutRequest && changed) changed();
        return taken;
    }
};
}

KisStudioColorPanel::KisStudioColorPanel()
    : d(new Private)
{
    setWindowTitle(i18nc("@title:window", "Color"));

    auto *contents = new QWidget(this);
    auto *layout = new QVBoxLayout(contents);
    // the picker is as wide as the panel, its knobs' room is its margin
    layout->setContentsMargins(KisModernStyle::space1, KisModernStyle::space1, KisModernStyle::space1, KisModernStyle::space2);
    layout->setSpacing(KisModernStyle::space1);

    d->picker = new ColorPicker(contents);
    d->picker->squared = true;
    layout->addWidget(d->picker, 1);

    auto *row = new QHBoxLayout();
    row->setSpacing(KisModernStyle::space2);
    // as wide as the shape and its hues
    row->setContentsMargins(ColorPicker::knobRoom, 0, ColorPicker::knobRoom, 0);
    d->hex = new HexField(contents);
    d->hex->setFrame(false);
    d->hex->setAlignment(Qt::AlignCenter);
    d->hex->written = [this]() { return d->written(); };
    d->nowBar = new NowBar(d->hex, contents);
    row->addWidget(d->nowBar, 1);
    auto *styles = new QMenu(contents);
    QMenu *copyMenu = styles->addMenu(i18nc("@title:menu copying the color in another format", "Copy as"));
    styles->addSeparator();
    // Krita hides menu icons, but these are what tells the pickers apart
    auto addChoice = [styles](QActionGroup *group, const QString &text) {
        QAction *action = styles->addAction(text);
        action->setIconVisibleInMenu(true);
        action->setCheckable(true);
        group->addAction(action);
        return action;
    };
    auto *layouts = new QActionGroup(styles);
    const QList<QPair<HueLayout, QString>> layoutChoices = {
        {HueLayout::Ring, i18nc("@item:inmenu color picker: hues around a ring", "Ring")},
        {HueLayout::Strip, i18nc("@item:inmenu color picker: hues down a strip beside the square", "Strip")},
    };
    for (const auto &choice : layoutChoices) {
        const HueLayout picked = choice.first;
        d->layoutActions.insert(picked, addChoice(layouts, choice.second));
        connect(d->layoutActions.value(picked), &QAction::triggered, this, [this, picked]() {
            // through the registry, so Ctrl+Z takes it back (valueChanged below shows it)
            KisSettingsRegistry::instance()->setValue(QStringLiteral("StudioColorHues"), layoutNames[int(picked)]);
            d->setStyle(picked, d->shape);
        });
    }
    styles->addSeparator();
    auto *shapes = new QActionGroup(styles);
    const QList<QPair<PickerShape, QString>> shapeChoices = {
        {PickerShape::Triangle, i18nc("@item:inmenu color picker: HSV triangle", "Triangle")},
        {PickerShape::Square, i18nc("@item:inmenu color picker: HSV square", "Square")},
        {PickerShape::Oklch, i18nc("@item:inmenu color picker: OKLCH lightness by chroma", "OKLCH")},
    };
    for (const auto &choice : shapeChoices) {
        const PickerShape picked = choice.first;
        d->shapeActions.insert(picked, addChoice(shapes, choice.second));
        connect(d->shapeActions.value(picked), &QAction::triggered, this, [this, picked]() {
            KisSettingsRegistry::instance()->setValue(QStringLiteral("StudioColorShape"), shapeNames[int(picked)]);
            d->setStyle(d->layout, picked);
        });
    }
    styles->addSeparator();
    d->keepAction = styles->addAction(i18nc("@item:inmenu color picker", "Keep lightness when the hue turns"));
    d->keepAction->setCheckable(true);
    connect(d->keepAction, &QAction::toggled, this, [this](bool on) {
        d->keepLightness = on;
        KisConfig(false).writeEntry("StudioColorKeepLightness", on);
    });
    auto openMenu = [this, styles, copyMenu](const QPoint &globalPos) {
        copyMenu->clear();
        Q_FOREACH (const QString &text, d->written()) {
            copyMenu->addAction(text, copyMenu, [text]() { QApplication::clipboard()->setText(text); });
        }
        styles->popup(globalPos);
    };
    d->nowBar->menu = openMenu;
    d->picker->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(d->picker, &QWidget::customContextMenuRequested, this, [this, openMenu](const QPoint &pos) { openMenu(d->picker->mapToGlobal(pos)); });
    // the eyedropper: the color sampler tool, whose action carries its key; Alt on the canvas samples too
    d->nowBar->sample = []() {
        KisMainWindow *window = KisPart::instance()->currentMainwindow();
        QAction *action = window ? window->actionCollection()->action(QStringLiteral("KritaSelected/KisToolColorSampler")) : nullptr;
        if (action) action->trigger();
    };
    d->intensityChip = new IntensityChip(contents);
    d->intensityChip->hide();
    d->intensityChip->changed = [this](qreal stops) {
        d->intensity = stops;
        d->applyColor(d->brightened(koColorFromRgb(d->current)));
    };
    row->addWidget(d->intensityChip);
    connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, this, [this](const QString &id) {
        if (id == QLatin1String("StudioColorIntensity")) d->updateIntensityShown();
    });
    layout->addLayout(row);

    // the gradient, out where the colors are, edited in place
    d->gradient = new KisStudioGradientStrip(contents);
    d->gradient->setToolTip(i18nc("@info:tooltip the gradient strip", "Gradient\nClick: add a color\nDrag a stop off: remove it\nDouble-click a stop: current color"));
    d->gradient->currentColor = [this]() { return d->canvas ? d->canvas->resourceManager()->foregroundColor() : KoColor(); };
    d->gradient->changed = [this](KoStopGradientSP gradient) {
        auto *kisCanvas = dynamic_cast<KisCanvas2 *>(d->canvas.data());
        if (!kisCanvas || !kisCanvas->viewManager()) return;
        d->applyingGradient = true;
        kisCanvas->viewManager()->canvasResourceProvider()->slotGradientActivated(gradient);
        d->applyingGradient = false;
    };
    {
        // the saved gradients, beside the strip they go into
        auto *gradientLine = new QWidget(contents);
        auto *gradientRow = new QHBoxLayout(gradientLine);
        gradientRow->setContentsMargins(0, 0, 0, 0);
        gradientRow->setSpacing(KisModernStyle::space1);
        auto *saved = new DragButton(gradientLine);
        saved->dragged = [this]() -> KoAbstractGradientSP { return d->gradient->gradient(); };
        saved->setAutoRaise(true);
        saved->setFocusPolicy(Qt::NoFocus);
        saved->setIconSize(QSize(18, 18));
        saved->setIcon(KisIconUtils::loadIcon(QStringLiteral("krita_tool_gradient")));
        saved->setToolTip(i18nc("@info:tooltip", "Gradients"));
        connect(saved, &QToolButton::clicked, this, [this, saved]() {
            auto *kisCanvas = dynamic_cast<KisCanvas2 *>(d->canvas.data());
            if (!kisCanvas || !kisCanvas->viewManager()) return;
            QPointer<KisCanvasResourceProvider> provider = kisCanvas->viewManager()->canvasResourceProvider();
            auto *popup = new KisStudioPopup(saved->window());
            popup->setAttribute(Qt::WA_DeleteOnClose);
            auto *popupLayout = new QVBoxLayout(popup);
            popup->fitLayout(popupLayout, KisModernStyle::space2);
            auto *chooser = new KisGradientChooser(popup);
            chooser->setCanvasResourcesInterface(d->canvas->resourceManager()->canvasResourcesInterface());
            chooser->setEditOptionsVisible(false);
            chooser->setNameLabelVisible(false);
            connect(chooser, &KisGradientChooser::resourceSelected, popup, [provider](KoResourceSP resource) {
                if (provider) provider->slotGradientActivated(resource);
            });
            popupLayout->addWidget(chooser);
            popup->resize(popup->sizeHint().expandedTo(QSize(300, 320) + QSize(2, 2) * popup->shadowMargin()));
            popup->popupBeside(saved, Qt::LeftEdge);
        });
        gradientRow->addWidget(saved);
        gradientRow->addWidget(d->gradient, 1);
        layout->addWidget(gradientLine);
        const bool shown = KisConfig(true).readEntry<bool>("StudioColorGradient", false);
        gradientLine->setVisible(shown);
        QAction *gradientAction = styles->addAction(i18nc("@item:inmenu color picker, the gradient strip", "Gradient"));
        gradientAction->setCheckable(true);
        gradientAction->setChecked(shown);
        connect(gradientAction, &QAction::toggled, gradientLine, [gradientLine](bool on) {
            gradientLine->setVisible(on);
            KisConfig(false).writeEntry("StudioColorGradient", on);
        });
    }

    {
        // the color's opacity, for fills and drops (brushes have their own); shown when chosen, as the gradient is
        d->alphaTrack = new AlphaTrack(contents);
        d->alphaTrack->changed = [this](qreal alpha) {
            d->alpha = alpha;
            if (!d->canvas || !d->canvas->resourceManager()) return;
            KoColor color = d->canvas->resourceManager()->foregroundColor();
            color.setOpacity(alpha);
            d->applying = true;
            d->canvas->resourceManager()->setForegroundColor(color);
            d->applying = false;
        };
        layout->addWidget(d->alphaTrack);
        const bool shown = KisConfig(true).readEntry<bool>("StudioColorAlpha", false);
        d->alphaTrack->setVisible(shown);
        QAction *alphaAction = styles->addAction(i18nc("@item:inmenu color picker, the opacity strip", "Opacity"));
        alphaAction->setCheckable(true);
        alphaAction->setChecked(shown);
        connect(alphaAction, &QAction::toggled, d->alphaTrack, [this](bool on) {
            d->alphaTrack->setVisible(on);
            KisConfig(false).writeEntry("StudioColorAlpha", on);
            // hidden, colors are solid again
            if (!on && d->alpha < 1.0 && d->alphaTrack->changed) d->alphaTrack->changed(1.0);
        });
    }

    {
        // the colors painted with and the palette, put here by the Studio (KisStudioPanelPages); they share the height with
        // the picker while a palette shows
        auto *paletteSlot = new PaletteSlot(contents);
        paletteSlot->setObjectName(QStringLiteral("studioPaletteSlot"));
        auto *slotLayout = new QVBoxLayout(paletteSlot);
        // as wide as the bar above
        slotLayout->setContentsMargins(ColorPicker::knobRoom, KisModernStyle::space1, ColorPicker::knobRoom, 0);
        paletteSlot->changed = [layout, paletteSlot]() {
            const int share = paletteSlot->layout()->expandingDirections() & Qt::Vertical ? 1 : 0;
            // half of the height at most, and no more than all its swatches take
            QLayoutItem *held = paletteSlot->layout()->itemAt(0);
            const int full = share && held && held->widget() ? held->widget()->property("fullHeight").toInt() : 0;
            paletteSlot->setMaximumHeight(full > 0 ? full + paletteSlot->layout()->contentsMargins().top() : QWIDGETSIZE_MAX);
            if (layout->stretch(layout->indexOf(paletteSlot)) != share) layout->setStretchFactor(paletteSlot, share);
        };
        layout->addWidget(paletteSlot);
    }

    setWidget(contents);

    // a picked chroma is held while lightness or hue change (see heldChroma)
    auto pickChroma = [this](qreal chroma) {
        d->color.c = qMin(chroma, maxChroma(d->color.l, d->color.h));
        d->heldChroma = d->color.c;
        d->pickColor(rgbFromOklch(d->color));
    };
    auto pickHue = [this](qreal hue) {
        d->color.h = hue;
        d->color.c = qMin(d->heldChroma, maxChroma(d->color.l, d->color.h));
        d->pickColor(rgbFromOklch(d->color));
    };
    d->picker->huePicked = [this, pickHue](qreal hue) {
        if (d->shape == PickerShape::Oklch) {
            pickHue(oklchHueOfHsv(360.0 * hue));
            return;
        }
        d->hsvHue = hue;
        if (d->keepLightness) d->holdLightness();
        d->pickColor(QColor::fromHsvF(d->hsvHue, d->hsvS, d->hsvV));
    };
    d->picker->planePicked = [this, pickChroma](qreal chroma, qreal lightness) {
        d->color.l = lightness;
        // beyond the gamut edge means "as saturated as possible here"
        pickChroma(chroma);
    };
    d->picker->svPicked = [this](qreal s, qreal v) {
        d->hsvS = s;
        d->hsvV = v;
        const QColor rgb = QColor::fromHsvF(d->hsvHue, d->hsvS, d->hsvV);
        d->heldSaturation = s;
        d->heldLightness = oklchFromRgb(rgb).l;
        d->pickColor(rgb);
    };
    d->nowBar->swap = [this]() {
        if (!d->previous || !d->canvas || !d->canvas->resourceManager()) return;
        const KoColor left = d->currentColor;
        d->setColor(*d->previous);
        d->canvas->resourceManager()->setBackgroundColor(left);
    };
    connect(d->hex, &QLineEdit::editingFinished, this, [this]() {
        // focus leaving the field is not an edit
        if (!d->hex->isModified()) return;
        d->hex->setModified(false);
        const std::optional<TypedColor> typed = readColor(d->hex->text());
        if (typed) d->pickWritten(*typed);
        else d->hex->setText(d->current.name().mid(1).toUpper());
    });

    // the last chosen picker; before its two choices, one of three pickers (OKLCH, sliders, HSV), or an OKLCH/HSV switch
    KisConfig config(true);
    const QString old = config.readEntry<QString>("StudioColorStyle", config.readEntry<bool>("StudioColorHsv", false) ? QStringLiteral("hsv") : QString());
    const int savedLayout = layoutNames.indexOf(config.readEntry<QString>("StudioColorHues", old == QLatin1String("pill") ? QStringLiteral("strip") : QString()));
    const int savedShape = shapeNames.indexOf(config.readEntry<QString>("StudioColorShape", old == QLatin1String("hsv") ? QStringLiteral("triangle") : QString()));
    d->keepLightness = config.readEntry<bool>("StudioColorKeepLightness", true);
    {
        QSignalBlocker blocker(d->keepAction);
        d->keepAction->setChecked(d->keepLightness);
    }
    d->showColor(KoColor(Qt::black, KoColorSpaceRegistry::instance()->rgb8()));
    d->setStyle(savedLayout >= 0 ? HueLayout(savedLayout) : HueLayout::Strip, savedShape >= 0 ? PickerShape(savedShape) : PickerShape::Oklch);
    // an undo or redo of the style
    connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, this, [this](const QString &id) {
        if (id != QLatin1String("StudioColorHues") && id != QLatin1String("StudioColorShape")) return;
        const int layout = layoutNames.indexOf(KisSettingsRegistry::instance()->value(QStringLiteral("StudioColorHues")).toString());
        const int shape = shapeNames.indexOf(KisSettingsRegistry::instance()->value(QStringLiteral("StudioColorShape")).toString());
        const HueLayout wantedLayout = layout >= 0 ? HueLayout(layout) : HueLayout::Strip;
        const PickerShape wantedShape = shape >= 0 ? PickerShape(shape) : PickerShape::Oklch;
        if (wantedLayout != d->layout || wantedShape != d->shape) d->setStyle(wantedLayout, wantedShape);
    });
}

KisStudioColorPanel::~KisStudioColorPanel() = default;

struct KisStudioColorWheel::Private {
    ColorPicker *picker {nullptr};
    PickerShape shape {PickerShape::Oklch};
    QColor rgb {Qt::white};
    Oklch color;
    qreal hsvHue {0};
    qreal hsvS {0};
    qreal hsvV {1};
    /// A picked chroma is held while the hue changes, as on the color panel
    qreal heldChroma {0};
    /// Turning the hue in an HSV shape keeps how light the color looks, as on the color panel
    bool keepLightness {true};
    qreal heldLightness {0};
    qreal heldSaturation {0};

    void show()
    {
        if (shape == PickerShape::Oklch) picker->setOklch(color, rgb);
        else picker->setHsv(hsvHue, hsvS, hsvV, rgb);
    }
};

KisStudioColorWheel::KisStudioColorWheel(QWidget *parent)
    : QWidget(parent)
    , d(new Private)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    d->picker = new ColorPicker(this);
    layout->addWidget(d->picker);
    // as the color panel shows it
    KisConfig config(true);
    const int savedLayout = layoutNames.indexOf(config.readEntry<QString>("StudioColorHues", QString()));
    const int savedShape = shapeNames.indexOf(config.readEntry<QString>("StudioColorShape", QString()));
    d->shape = savedShape >= 0 ? PickerShape(savedShape) : PickerShape::Oklch;
    d->picker->setStyle(savedLayout >= 0 ? HueLayout(savedLayout) : HueLayout::Strip, d->shape);
    d->keepLightness = config.readEntry<bool>("StudioColorKeepLightness", true);
    auto pick = [this](const QColor &rgb) {
        d->rgb = QColor::fromRgb(rgb.rgb());
        d->show();
        Q_EMIT colorPicked(d->rgb);
    };
    d->picker->huePicked = [this, pick](qreal hue) {
        if (d->shape == PickerShape::Oklch) {
            d->color.h = oklchHueOfHsv(360.0 * hue);
            d->color.c = qMin(d->heldChroma, maxChroma(d->color.l, d->color.h));
            pick(rgbFromOklch(d->color));
            return;
        }
        d->hsvHue = hue;
        if (d->keepLightness) keptLightness(d->hsvHue, d->heldLightness, d->heldSaturation, d->hsvS, d->hsvV);
        pick(QColor::fromHsvF(d->hsvHue, d->hsvS, d->hsvV));
    };
    d->picker->planePicked = [this, pick](qreal chroma, qreal lightness) {
        d->color.l = lightness;
        d->color.c = qMin(chroma, maxChroma(d->color.l, d->color.h));
        d->heldChroma = d->color.c;
        pick(rgbFromOklch(d->color));
    };
    d->picker->svPicked = [this, pick](qreal s, qreal v) {
        d->hsvS = s;
        d->hsvV = v;
        const QColor rgb = QColor::fromHsvF(d->hsvHue, d->hsvS, d->hsvV);
        d->heldSaturation = s;
        d->heldLightness = oklchFromRgb(rgb).l;
        pick(rgb);
    };
    setColor(Qt::white);
}

KisStudioColorWheel::~KisStudioColorWheel() = default;

void KisStudioColorWheel::setColor(const QColor &color)
{
    if (!color.isValid()) return;
    d->rgb = QColor::fromRgb(color.rgb());
    qreal hue = -1, s = 0, v = 0;
    d->rgb.getHsvF(&hue, &s, &v);
    // a gray has no hue of its own: the one shown stays
    if (hue >= 0) d->hsvHue = hue;
    d->hsvS = s;
    d->hsvV = v;
    const Oklch oklch = oklchFromRgb(d->rgb);
    d->heldLightness = oklch.l;
    d->heldSaturation = s;
    d->color.l = oklch.l;
    d->color.c = oklch.c;
    if (oklch.c > 0.012) d->color.h = oklch.h;
    d->heldChroma = d->color.c;
    d->show();
}

QColor KisStudioColorWheel::color() const
{
    return d->rgb;
}

int KisStudioColorWheel::heightFor(int width) const
{
    return d->picker->heightFor(width);
}

QLineEdit *KisStudioColorWheel::textField(QWidget *parent, std::function<QColor()> color)
{
    auto *field = new HexField(parent);
    field->setFrame(false);
    // clicked into, never given the keys by a window opening around it
    field->setFocusPolicy(Qt::ClickFocus);
    field->setToolTip(i18nc("@info:tooltip", "Type a hex code, or rgb(…), oklch(…), hsv(…)"));
    field->written = [color]() {
        const QColor current = color();
        const Oklch lch = oklchFromRgb(current);
        qreal h, sat, val;
        current.getHsvF(&h, &sat, &val);
        const auto number = [](qreal value, int decimals) { return QString::number(value, 'f', decimals); };
        return QStringList{
            QLatin1Char('#') + current.name().mid(1).toUpper(),
            QStringLiteral("rgb(%1, %2, %3)").arg(current.red()).arg(current.green()).arg(current.blue()),
            QStringLiteral("rgb(%1, %2, %3)").arg(number(current.redF(), 3), number(current.greenF(), 3), number(current.blueF(), 3)),
            QStringLiteral("oklch(%1 %2 %3)").arg(number(lch.l, 3), number(lch.c, 3), number(lch.h, 0)),
            QStringLiteral("hsv(%1, %2%, %3%)").arg(number(qMax(0.0, h) * 360.0, 0), number(sat * 100.0, 0), number(val * 100.0, 0)),
        };
    };
    return field;
}

QColor KisStudioColorWheel::colorOfText(const QString &text)
{
    const std::optional<TypedColor> typed = readColor(text);
    if (!typed) return QColor();
    const QVector<qreal> &parts = typed->parts;
    switch (typed->format) {
    case ColorFormat::Hex: return typed->code;
    case ColorFormat::Rgb: return QColor(qRound(parts[0]), qRound(parts[1]), qRound(parts[2]));
    case ColorFormat::RgbFloat: return QColor::fromRgbF(parts[0], parts[1], parts[2]);
    case ColorFormat::Oklch: {
        Oklch lch {parts[0], parts[1], std::fmod(std::fmod(parts[2], 360.0) + 360.0, 360.0)};
        // past what the screen shows: as vivid as it goes at this lightness and hue
        lch.c = qMin(lch.c, maxChroma(lch.l, lch.h));
        return rgbFromOklch(lch);
    }
    case ColorFormat::Hsv: return QColor::fromHsvF(parts[0] / 360.0, parts[1] / 100.0, parts[2] / 100.0);
    }
    return QColor();
}

QString KisStudioColorPanel::id()
{
    return QStringLiteral("StudioColor");
}

void KisStudioColorPanel::registerFactory()
{
    if (!KoDockRegistry::instance()->contains(id())) {
        KoDockRegistry::instance()->add(new KisStudioColorPanelFactory);
    }
}

void KisStudioColorPanel::setCanvas(KoCanvasBase *canvas)
{
    unsetCanvas();
    d->canvas = canvas;
    setEnabled(canvas);
    if (!canvas || !canvas->resourceManager()) {
        return;
    }

    d->canvasConnections << connect(canvas->resourceManager(), &KoCanvasResourceProvider::canvasResourceChanged, this,
                                    [this](int key, const QVariant &value) {
                                        if (key == KoCanvasResource::ForegroundColor && !d->applying) {
                                            d->showColor(value.value<KoColor>());
                                        }
                                        if (key == KoCanvasResource::BackgroundColor) {
                                            d->previous = value.value<KoColor>();
                                            d->refresh();
                                        }
                                        if (key == KoCanvasResource::ForegroundColor && d->alphaTrack) {
                                            const KoColor color = value.value<KoColor>();
                                            d->alpha = color.opacityF();
                                            d->alphaTrack->show(color.toQColor(), d->alpha);
                                        }
                                    });
    d->previous = canvas->resourceManager()->backgroundColor();
    d->showColor(canvas->resourceManager()->foregroundColor());
    d->refresh();

    auto *kisCanvas = dynamic_cast<KisCanvas2 *>(canvas);
    KisMainWindow *mainWindow = kisCanvas && kisCanvas->viewManager() ? kisCanvas->viewManager()->mainWindow() : nullptr;
    d->nowBar->setClear(KisStudioClear::isOn(mainWindow));
    // a brush that can't paint with it paints with the color, so that is what shows
    QPointer<KoCanvasResourceProvider> resources = canvas->resourceManager();
    auto showPaint = [this, resources, mainWindow = QPointer<KisMainWindow>(mainWindow)]() {
        if (!resources) return;
        const auto preset = resources->resource(KoCanvasResource::CurrentPaintOpPreset).value<KisPaintOpPresetSP>();
        const bool brush = KisStudioTools::activeToolId(mainWindow) == QLatin1String("KritaShape/KisToolBrush");
        d->nowBar->setPaint(brush && !KisStudioPaint::takenBy(preset) ? KoResourceSP() : KisStudioPaint::current(resources));
    };
    showPaint();
    d->nowBar->color = [resources]() { KisStudioPaint::setKind(resources, KisStudioPaint::Color); };
    d->canvasConnections << connect(canvas->resourceManager(), &KoCanvasResourceProvider::canvasResourceChanged, d->nowBar, [showPaint](int key, const QVariant &) {
        if (key == KisStudioPaint::resourceKey || key == KoCanvasResource::CurrentPattern || key == KoCanvasResource::CurrentGradient
            || key == KoCanvasResource::CurrentPaintOpPreset) {
            showPaint();
        }
    });
    if (KoToolManager *tools = KisStudioTools::manager(mainWindow)) {
        d->canvasConnections << connect(tools, &KoToolManager::changedTool, d->nowBar, [showPaint]() { showPaint(); });
    }
    if (QAction *clear = KisStudioClear::action(mainWindow)) {
        d->canvasConnections << connect(clear, &QAction::toggled, d->nowBar, [this](bool on) { d->nowBar->setClear(on); });
        d->nowBar->clear = [mainWindow = QPointer<KisMainWindow>(mainWindow)]() { KisStudioClear::toggle(mainWindow); };
    }
    if (KisStudioMaskColors *mask = KisStudioMaskColors::of(mainWindow)) {
        auto showGray = [this](bool on) {
            d->gray = on;
            d->picker->setGray(on);
            // the colors painted with and the palette, still while they can't be used
            QWidget *colors = findChild<QWidget *>(QStringLiteral("studioPaletteSlot"));
            if (!colors) return;
            colors->setEnabled(!on);
            QGraphicsOpacityEffect *dim = nullptr;
            if (on) {
                dim = new QGraphicsOpacityEffect(colors);
                dim->setOpacity(stillOpacity);
            }
            colors->setGraphicsEffect(dim);
        };
        showGray(mask->isOn());
        d->canvasConnections << connect(mask, &KisStudioMaskColors::changed, this, showGray);
    }
    d->updateIntensityShown();
    if (kisCanvas && kisCanvas->image()) {
        d->canvasConnections << connect(kisCanvas->image().data(), &KisImage::sigColorSpaceChanged, this, [this]() { d->updateIntensityShown(); });
    }
    // the colors painted in this image, newest first: Krita keeps them with the image
    d->document = kisCanvas && kisCanvas->imageView() ? kisCanvas->imageView()->document() : nullptr;
    KisUniqueColorSet *history = d->document ? d->document->colorHistoryModel() : nullptr;
    if (history && kisCanvas->viewManager()) {
        KisCanvasResourceProvider *provider = kisCanvas->viewManager()->canvasResourceProvider();
        // the gradient in use, its colors that follow the current ones as they are now
        auto showGradient = [this, canvas](KoAbstractGradientSP gradient) {
            if (d->applyingGradient || !gradient || !canvas->resourceManager()) return;
            d->gradient->setGradient(gradient->cloneAndBakeVariableColors(canvas->resourceManager()->canvasResourcesInterface()));
        };
        showGradient(provider->currentGradient());
        d->canvasConnections << connect(provider, &KisCanvasResourceProvider::sigGradientChanged, this, showGradient);
        d->canvasConnections << connect(provider, &KisCanvasResourceProvider::sigFGColorPainted, this, [this, provider](const KoColor &color) {
            // erasing doesn't use the color
            if (!d->document || provider->eraserMode() || provider->currentCompositeOp() == COMPOSITE_ERASE) return;
            d->document->colorHistoryModel()->addColor(color);
        });
    }
}

void KisStudioColorPanel::unsetCanvas()
{
    Q_FOREACH (const QMetaObject::Connection &connection, d->canvasConnections) {
        disconnect(connection);
    }
    d->canvasConnections.clear();
    d->canvas = nullptr;
    d->document = nullptr;
    d->updateIntensityShown();
    setEnabled(false);
}

QString KisStudioColorPanelFactory::id() const
{
    return KisStudioColorPanel::id();
}

QDockWidget *KisStudioColorPanelFactory::createDockWidget()
{
    auto *panel = new KisStudioColorPanel();
    panel->setObjectName(id());
    return panel;
}
