/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOSETTINGSPICTURES_P_H
#define KISSTUDIOSETTINGSPICTURES_P_H

/**
 * The pictures Settings is made of, included by KisStudioSettings.cpp alone. Two parts do for all of it:
 * PickTiles, a choice as pictures (with a value dragged across the picked one), and PictureField, a picture of
 * every value there is with a dot on the one in use.
 */

#include <cmath>
#include <functional>
#include <memory>

#include <QContextMenuEvent>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QHelpEvent>
#include <QImage>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScreen>
#include <QToolTip>
#include <QVariantAnimation>
#include <QWidget>
#include <qpa/qplatformscreen.h>

#include <KisLanczos.h>
#include <klocalizedstring.h>

#include "KisColorMath.h"
#include "KisModernStyle.h"
#include "KisSettingsRegistry.h"
#include "KisStudioTheme.h"
#include "widgets/KisStudioInlineEdit.h"
#include "widgets/KisStudioPicker.h"

namespace {

/// Nonzero while a card's drag or menu goes on; rebuilding then would delete the card under it
int cardsBusy = 0;

struct Busy {
    Busy() { cardsBusy++; }
    ~Busy() { cardsBusy--; }
    Busy(const Busy &) = delete;
    Busy &operator=(const Busy &) = delete;
};

QColor ink(const QWidget *widget, qreal alpha)
{
    QColor color = widget->palette().color(QPalette::WindowText);
    color.setAlphaF(alpha);
    return color;
}

/// The heights pictures come in: one of several across, and one alone
constexpr int smallPicture = 58;
constexpr int largePicture = 104;

/// A quiet outline around a picture; the picked one's is drawn by PickRing
void outlinePicture(QPainter &painter, const QWidget *widget, const QRectF &picture, bool hovered)
{
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(ink(widget, hovered ? 0.35 : 0.12), 1));
    painter.drawPath(KisModernStyle::squircle(picture.adjusted(0.5, 0.5, -0.5, -0.5), KisModernStyle::tileRadius));
}

/// The ring around the picked picture, which glides to the next one picked
class PickRing
{
public:
    explicit PickRing(QWidget *widget)
        : m_widget(widget)
    {
        m_glide.setDuration(KisModernStyle::changeDuration);
        m_glide.setEasingCurve(KisModernStyle::motionCurve());
        QObject::connect(&m_glide, &QVariantAnimation::valueChanged, widget, [this](const QVariant &value) {
            m_shown = value.toRectF();
            m_widget->update();
        });
    }

    /// Puts it around \p picture, gliding there if it was around another
    void set(const QRectF &picture, bool glide)
    {
        if (picture == m_target) return;
        const bool glides = glide && !m_target.isEmpty() && !picture.isEmpty() && m_widget->isVisible();
        m_target = picture;
        m_glide.stop();
        if (!glides) {
            m_shown = picture;
            m_widget->update();
            return;
        }
        m_glide.setStartValue(m_shown);
        m_glide.setEndValue(picture);
        m_glide.start();
    }

    void paint(QPainter &painter) const
    {
        if (m_shown.isEmpty()) return;
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(m_widget->palette().color(QPalette::Link), 2));
        painter.drawPath(KisModernStyle::squircle(m_shown.adjusted(1, 1, -1, -1), KisModernStyle::tileRadius));
    }

private:
    QWidget *m_widget;
    QRectF m_target;
    QRectF m_shown;
    QVariantAnimation m_glide;
};

/**
 * A choice as pictures across the card. The picked one may have a value, dragged sideways on the picture itself:
 * a right click resets it, a double click types it.
 */
class PickTiles : public QWidget
{
public:
    struct Tile {
        QString name; ///< its tooltip
        std::function<void(QPainter &, const QRectF &)> paint;
        QString value; ///< the number setting dragged on it; empty: none
        qreal scale {1};
        QString suffix;
        qreal step {1}; ///< of the shown number
        bool onRelease {false};
    };
    std::function<void(int)> picked;

    PickTiles(const QVector<Tile> &tiles, int height, QWidget *parent, int columns = 0)
        : QWidget(parent)
        , m_tiles(tiles)
        , m_height(height)
        , m_columns(columns > 0 ? columns : tiles.size())
        , m_ring(this)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(tiles.size() > 1 ? Qt::StrongFocus : Qt::NoFocus);
        setMouseTracking(true);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        const int rows = (tiles.size() + m_columns - 1) / qMax(1, m_columns);
        setFixedHeight(rows * height + (rows - 1) * KisModernStyle::space2);
        if (tiles.size() == 1) m_current = 0;
        for (const Tile &tile : tiles) {
            if (!tile.value.isEmpty()) setProperty("studioSetting", tile.value);
        }
    }

    void setCurrent(int index)
    {
        if (index != m_current) {
            m_current = index;
            placeRing(true);
        }
        update();
    }

    /// Keeps \p corner in the lower right corner of picture \p index
    void setCorner(int index, QWidget *corner)
    {
        m_corner = corner;
        m_cornerOf = index;
        corner->setParent(this);
        placeCorner();
    }

    /// The value of the picture being painted, also one not written yet
    qreal shownValue(int index) const
    {
        const Tile &tile = m_tiles[index];
        return m_dragging && index == m_pressed ? m_value : KisSettingsRegistry::instance()->value(tile.value).toDouble() * tile.scale;
    }

protected:
    QRectF pictureOf(int i) const
    {
        if (i < 0 || i >= m_tiles.size()) return QRectF();
        const qreal gap = KisModernStyle::space2;
        const qreal w = (width() - gap * (m_columns - 1)) / m_columns;
        return QRectF(QRectF((i % m_columns) * (w + gap), (i / m_columns) * (m_height + gap), w, m_height).toRect());
    }

    void placeRing(bool glide) { m_ring.set(m_tiles.size() > 1 ? pictureOf(m_current) : QRectF(), glide); }

    void placeCorner()
    {
        if (!m_corner) return;
        const QSize size = m_corner->sizeHint();
        const QRect picture = pictureOf(m_cornerOf).toRect();
        m_corner->setGeometry(QRect(picture.bottomRight() - QPoint(size.width() + 5, size.height() + 5), size));
    }

    void resizeEvent(QResizeEvent *) override
    {
        placeRing(false);
        placeCorner();
    }

    bool hasValue(int i) const { return i >= 0 && !m_tiles[i].value.isEmpty(); }

    void range(int i, qreal *low, qreal *high) const
    {
        const auto *setting = KisSettingsRegistry::instance()->setting(m_tiles[i].value);
        *low = setting ? setting->min * m_tiles[i].scale : 0;
        *high = setting ? setting->max * m_tiles[i].scale : 1;
    }

    QRect numberRect(int i) const
    {
        const QRect picture = pictureOf(i).toRect();
        const int w = fontMetrics().horizontalAdvance(QStringLiteral("000") + m_tiles[i].suffix) + 2 * KisModernStyle::space2;
        const int h = fontMetrics().height() + 2;
        return QRect(picture.right() - w - 5, picture.top() + 6, w, h);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        for (int i = 0; i < m_tiles.size(); i++) {
            const QRectF picture = pictureOf(i);
            painter.save();
            painter.setClipPath(KisModernStyle::squircle(picture, KisModernStyle::tileRadius));
            if (m_tiles[i].paint) m_tiles[i].paint(painter, picture);
            if (i == m_current && hasValue(i)) paintValue(painter, i, picture);
            painter.restore();
            outlinePicture(painter, this, picture, i == m_hovered);
        }
        m_ring.paint(painter);
    }

    /// A line as long as the value is large, and the number while the picture is under the pointer
    void paintValue(QPainter &painter, int i, const QRectF &picture)
    {
        qreal low, high;
        range(i, &low, &high);
        const qreal part = qBound(0.0, (shownValue(i) - low) / qMax(1e-6, high - low), 1.0);
        const QRectF track(picture.left() + 10, picture.bottom() - 11, picture.width() - 20, 3);
        // light over a shade, so it reads on any picture
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 70));
        painter.drawRoundedRect(track.adjusted(-1, -1, 1, 1), 2.5, 2.5);
        painter.setBrush(QColor(255, 255, 255, 70));
        painter.drawRoundedRect(track, 1.5, 1.5);
        painter.setBrush(QColor(255, 255, 255, 235));
        painter.drawRoundedRect(QRectF(track.left(), track.top(), qMax(3.0, track.width() * part), track.height()), 1.5, 1.5);
        if ((i != m_hovered && !m_dragging) || m_editing) return;
        const QRectF number = numberRect(i);
        painter.setBrush(QColor(0, 0, 0, 120));
        painter.drawPath(KisModernStyle::squircle(number, KisModernStyle::cornerRadius));
        painter.setPen(QColor(255, 255, 255, 240));
        painter.drawText(number, Qt::AlignCenter, QString::number(qRound(shownValue(i))) + m_tiles[i].suffix);
    }

    int at(const QPoint &pos) const
    {
        for (int i = 0; i < m_tiles.size(); i++) {
            if (pictureOf(i).contains(pos)) return i;
        }
        return -1;
    }

    void write(int i, qreal value)
    {
        KisSettingsRegistry *registry = KisSettingsRegistry::instance();
        const auto *setting = registry->setting(m_tiles[i].value);
        if (!setting) return;
        const qreal stored = value / m_tiles[i].scale;
        registry->setValue(m_tiles[i].value, setting->fallback.userType() == QMetaType::Int ? QVariant(qRound(stored)) : QVariant(stored));
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        const int i = at(event->pos());
        if (i < 0) return;
        if (i != m_current) choose(i);
        m_pressed = i;
        m_pressPos = event->pos();
        m_lastX = event->pos().x();
        if (hasValue(i)) m_raw = m_value = shownValue(i);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_pressed < 0 || !(event->buttons() & Qt::LeftButton)) {
            const int hovered = at(event->pos());
            if (hovered != m_hovered) {
                m_hovered = hovered;
                update();
            }
            return;
        }
        if (!hasValue(m_pressed)) return;
        if (!m_dragging) {
            if (qAbs(event->pos().x() - m_pressPos.x()) < 3) return;
            m_dragging = true;
            m_busy.reset(new Busy);
        }
        qreal low, high;
        range(m_pressed, &low, &high);
        const qreal speed = (event->modifiers() & Qt::ShiftModifier) ? 0.2 : 1.0;
        m_raw = qBound(low, m_raw + (event->pos().x() - m_lastX) * speed * (high - low) / qMax(1.0, pictureOf(m_pressed).width() - 20), high);
        m_lastX = event->pos().x();
        const qreal step = m_tiles[m_pressed].step;
        m_value = qBound(low, std::round(m_raw / step) * step, high);
        if (!m_tiles[m_pressed].onRelease) write(m_pressed, m_value);
        update();
    }

    void mouseReleaseEvent(QMouseEvent *) override
    {
        const int i = m_pressed;
        const bool dragged = m_dragging;
        m_pressed = -1;
        m_dragging = false;
        if (dragged && m_tiles[i].onRelease) write(i, m_value);
        m_busy.reset();
        update();
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        const int i = at(event->pos());
        if (event->button() != Qt::LeftButton || !hasValue(i) || i != m_current) return;
        m_editing = true;
        update();
        QLineEdit *edit = KisStudioInlineEdit::open(this, numberRect(i), QString::number(qRound(shownValue(i))), Qt::AlignCenter, font(),
                                                    [this, i](const QString &typed) {
                                                        bool ok = false;
                                                        const qreal value = QLocale().toDouble(typed.trimmed(), &ok);
                                                        qreal low, high;
                                                        range(i, &low, &high);
                                                        if (ok) write(i, qBound(low, value, high));
                                                    });
        QPointer<PickTiles> self(this);
        QObject::connect(edit, &QObject::destroyed, this, [self]() {
            if (!self) return;
            self->m_editing = false;
            self->update();
        });
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        const int i = at(mapFromGlobal(event->globalPos()));
        if (!hasValue(i) || i != m_current) {
            event->ignore(); // the card's menu
            return;
        }
        KisSettingsRegistry::instance()->reset(m_tiles[i].value);
    }

    void leaveEvent(QEvent *) override
    {
        m_hovered = -1;
        update();
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            auto *help = static_cast<QHelpEvent *>(event);
            const int i = at(help->pos());
            if (i >= 0 && !m_tiles[i].name.isEmpty()) QToolTip::showText(help->globalPos(), m_tiles[i].name, this, pictureOf(i).toRect());
            else QToolTip::hideText();
            return true;
        }
        return QWidget::event(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        const int at = qMax(0, m_current);
        const int last = m_tiles.size() - 1;
        switch (event->key()) {
        case Qt::Key_Left: choose(qMax(0, at - 1)); break;
        case Qt::Key_Right: choose(qMin(last, at + 1)); break;
        case Qt::Key_Up: choose(at - m_columns >= 0 ? at - m_columns : at); break;
        case Qt::Key_Down: choose(at + m_columns <= last ? at + m_columns : at); break;
        default: QWidget::keyPressEvent(event); return;
        }
    }

    void choose(int i)
    {
        if (i == m_current) return;
        setCurrent(i);
        if (picked) picked(i);
    }

private:
    QVector<Tile> m_tiles;
    int m_height;
    int m_columns;
    int m_current {-1};
    int m_hovered {-1};
    int m_pressed {-1};
    QPoint m_pressPos;
    int m_lastX {0};
    qreal m_raw {0};
    qreal m_value {0};
    bool m_dragging {false};
    bool m_editing {false};
    std::unique_ptr<Busy> m_busy;
    PickRing m_ring;
    QPointer<QWidget> m_corner;
    int m_cornerOf {-1};
};

/**
 * A picture of all the values there are, with a dot (or two) on the ones in use. Pressing takes the nearest dot there
 * and it follows the pointer; a right click on one puts it back. Dots glide to a value that comes from elsewhere.
 */
class PictureField : public QWidget
{
public:
    struct Dot {
        QString name;
        std::function<QPointF()> where; ///< its place, 0 to 1 across and up
        std::function<void(const QPointF &)> move;
        std::function<void()> reset;
        std::function<QColor()> fill; ///< invalid: a hollow dot, for a value that is off
        qreal radius {8};
        bool upright {false}; ///< moves up and down only
    };
    /// Draws the picture; made again when \c key() says something else
    std::function<QImage(const QSize &)> picture;
    std::function<QString()> key;
    std::function<void(bool)> dragging;

    PictureField(const QVector<Dot> &dots, int height, QWidget *parent)
        : QWidget(parent)
        , m_dots(dots)
    {
        setFixedHeight(height);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMouseTracking(true);
        setCursor(Qt::CrossCursor);
        m_glide.setDuration(KisModernStyle::changeDuration);
        m_glide.setEasingCurve(KisModernStyle::motionCurve());
        m_glide.setStartValue(0.0);
        m_glide.setEndValue(1.0);
        connect(&m_glide, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
            for (int i = 0; i < m_shown.size(); i++) m_shown[i] = m_from[i] + (m_to[i] - m_from[i]) * value.toReal();
            update();
        });
        for (const Dot &dot : dots) m_shown << dot.where();
        m_to = m_from = m_shown;
    }

    ~PictureField() override
    {
        if (m_held >= 0 && dragging) dragging(false);
    }

    /// Reads the values again
    void refresh()
    {
        bool moved = false;
        for (int i = 0; i < m_dots.size(); i++) {
            // the one held is where the pointer is, not where its value rounds to
            const QPointF now = i == m_held ? m_shown[i] : m_dots[i].where();
            if (now != m_to[i]) moved = true;
            m_to[i] = now;
        }
        if (moved && m_held < 0 && isVisible()) {
            m_from = m_shown;
            m_glide.stop();
            m_glide.start();
        } else if (moved) {
            m_shown = m_to;
        }
        update();
    }

protected:
    QPointF pointOf(const QPointF &place) const
    {
        const qreal edge = margin();
        return QPointF(edge + place.x() * (width() - 2 * edge), height() - edge - place.y() * (height() - 2 * edge));
    }

    QPointF placeOf(const QPointF &pos) const
    {
        const qreal edge = margin();
        return QPointF(qBound(0.0, (pos.x() - edge) / qMax(1.0, width() - 2 * edge), 1.0),
                       qBound(0.0, (height() - edge - pos.y()) / qMax(1.0, height() - 2 * edge), 1.0));
    }

    /// Dots stay whole at the edges
    qreal margin() const { return 11; }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF box(rect());
        const QString now = QStringLiteral("%1x%2 ").arg(width()).arg(height()) + (key ? key() : QString());
        if (now != m_key || m_image.isNull()) {
            m_key = now;
            m_image = picture(size());
        }
        painter.save();
        painter.setClipPath(KisModernStyle::squircle(box, KisModernStyle::tileRadius));
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(box, m_image);
        painter.restore();
        outlinePicture(painter, this, box, false);
        for (int i = 0; i < m_dots.size(); i++) {
            const QPointF at = pointOf(m_shown[i]);
            const qreal radius = m_dots[i].radius + (i == m_held ? 2 : i == m_hovered ? 1 : 0);
            const QColor fill = m_dots[i].fill();
            painter.setPen(QPen(QColor(0, 0, 0, 90), 4));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(at, radius, radius);
            painter.setPen(QPen(Qt::white, 2));
            painter.setBrush(fill.isValid() ? QBrush(fill) : QBrush(Qt::NoBrush));
            painter.drawEllipse(at, radius, radius);
        }
    }

    /// The dot nearest to \p pos, with the smaller one first where they lie together
    int nearest(const QPointF &pos, qreal within) const
    {
        int best = -1;
        qreal least = within;
        for (int i = 0; i < m_dots.size(); i++) {
            const QPointF way = pos - pointOf(m_shown[i]);
            const qreal distance = std::hypot(way.x(), way.y()) + m_dots[i].radius * 0.5;
            if (distance < least) {
                least = distance;
                best = i;
            }
        }
        return best;
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        m_held = nearest(event->localPos(), 1e6);
        if (m_held < 0) return;
        m_glide.stop();
        m_busy.reset(new Busy);
        if (dragging) dragging(true);
        // a dot pressed off its middle keeps under the pointer as it was taken
        const QPointF off = pointOf(m_shown[m_held]) - event->localPos();
        const bool onDot = std::hypot(off.x(), off.y()) <= m_dots[m_held].radius + 4;
        m_grab = onDot ? off : QPointF();
        m_last = event->localPos();
        if (!onDot) moveTo(event->localPos());
        update();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_held < 0) {
            const int hovered = nearest(event->localPos(), 16);
            if (hovered != m_hovered) {
                m_hovered = hovered;
                update();
            }
            return;
        }
        if (event->modifiers() & Qt::ShiftModifier) {
            // finer: the dot falls behind the pointer
            m_grab -= (event->localPos() - m_last) * 0.8;
        }
        m_last = event->localPos();
        moveTo(event->localPos());
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) letGo();
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        const int i = nearest(mapFromGlobal(event->globalPos()), 1e6);
        if (i >= 0 && m_held < 0) m_dots[i].reset();
    }

    void leaveEvent(QEvent *) override
    {
        m_hovered = -1;
        update();
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            auto *help = static_cast<QHelpEvent *>(event);
            const int i = nearest(help->pos(), m_dots.size() > 1 ? 16 : 1e6);
            if (i >= 0) QToolTip::showText(help->globalPos(), m_dots[i].name, this);
            else QToolTip::hideText();
            return true;
        }
        return QWidget::event(event);
    }

private:
    void moveTo(const QPointF &pos)
    {
        QPointF place = placeOf(pos + m_grab);
        if (m_dots[m_held].upright) place.setX(0.5);
        m_shown[m_held] = m_to[m_held] = place;
        m_dots[m_held].move(m_shown[m_held]);
        update();
    }

    void letGo()
    {
        if (m_held < 0) return;
        m_held = -1;
        m_busy.reset();
        if (dragging) dragging(false);
        update();
    }

    QVector<Dot> m_dots;
    QVector<QPointF> m_from, m_to, m_shown;
    QVariantAnimation m_glide;
    QImage m_image;
    QString m_key;
    int m_held {-1};
    int m_hovered {-1};
    QPointF m_grab;
    QPointF m_last;
    std::unique_ptr<Busy> m_busy;
};

// ---------------------------------------------------------------------------
// The theme's colors

qreal hueOf(const QColor &color, qreal fallback)
{
    const KisColorMath::Oklab lab = KisColorMath::oklabOf(color);
    if (std::hypot(lab.a, lab.b) < 0.005) return fallback;
    const qreal turn = std::atan2(lab.b, lab.a) / (2 * M_PI);
    return turn < 0 ? turn + 1 : turn;
}

/// The color of \p lightness and \p chroma at \p hue (0 to 1 around)
QColor oklch(qreal lightness, qreal chroma, qreal hue)
{
    return KisColorMath::colorOf({lightness, chroma * std::cos(hue * 2 * M_PI), chroma * std::sin(hue * 2 * M_PI)});
}

/// The most chroma sRGB has at \p hue and \p lightness
qreal mostChroma(qreal lightness, qreal hue)
{
    qreal low = 0, high = 0.37;
    for (int i = 0; i < 12; i++) {
        const qreal middle = (low + high) / 2;
        qreal r, g, b;
        KisColorMath::linearFromOklab({lightness, middle * std::cos(hue * 2 * M_PI), middle * std::sin(hue * 2 * M_PI)}, r, g, b);
        const bool inside = qMin(r, qMin(g, b)) >= -1e-4 && qMax(r, qMax(g, b)) <= 1.0001;
        (inside ? low : high) = middle;
    }
    return low;
}

/// The lightness an accent of \p hue is most vivid at, among those that stand out from the panels
qreal accentLightness(qreal hue, bool dark)
{
    qreal best = 0.6, most = 0;
    for (qreal l = dark ? 0.58 : 0.45; l <= (dark ? 0.8 : 0.68); l += 0.02) {
        const qreal chroma = mostChroma(l, hue);
        if (chroma > most) {
            most = chroma;
            best = l;
        }
    }
    return best;
}

QColor accentAt(const QPointF &place, bool dark)
{
    const qreal lightness = accentLightness(place.x(), dark);
    return oklch(lightness, mostChroma(lightness, place.x()) * 0.95 * place.y(), place.x());
}

/// Hue across, strength up: a large dot for the panels' color, a small one for the accent, which is off at the bottom
PictureField *themeColorField(QWidget *parent)
{
    using R = KisSettingsRegistry;
    const QString tintId = QStringLiteral("[StudioTheme] Tint");
    const QString amountId = QStringLiteral("[StudioTheme] TintAmount");
    const QString accentId = QStringLiteral("[StudioTheme] Accent");
    const QString useId = QStringLiteral("[StudioTheme] UseAccent");
    auto params = []() { return KisStudioTheme::current(); };

    PictureField::Dot tint;
    tint.name = i18nc("@info:tooltip a theme's color", "Panels");
    tint.radius = 9;
    tint.where = [params]() {
        const KisStudioTheme::Params p = params();
        return QPointF(hueOf(p.tint, 0.2), p.tintAmount);
    };
    tint.move = [tintId, amountId](const QPointF &place) {
        R::instance()->setValues({{tintId, oklch(0.6, 0.12, place.x())}, {amountId, place.y()}});
    };
    tint.reset = [tintId, amountId]() {
        const KisStudioTheme::Params p = KisStudioTheme::restingParams();
        R::instance()->setValues({{tintId, p.tint}, {amountId, p.tintAmount}});
    };
    tint.fill = [params]() { return KisStudioTheme::look(params()).window; };

    PictureField::Dot accent;
    accent.name = i18nc("@info:tooltip a theme's color", "Accent");
    accent.radius = 6;
    accent.where = [accentId]() {
        const KisStudioTheme::Params p = KisStudioTheme::current();
        const QColor stored = R::instance()->value(accentId).value<QColor>();
        const qreal hue = hueOf(stored, 0.75);
        if (!p.accent.isValid()) return QPointF(hue, 0);
        const KisColorMath::Oklab lab = KisColorMath::oklabOf(stored);
        return QPointF(hue, qBound(0.0, std::hypot(lab.a, lab.b) / qMax(0.01, mostChroma(lab.l, hue) * 0.95), 1.0));
    };
    accent.move = [accentId, useId](const QPointF &place) {
        const bool on = place.y() > 0.03;
        // off, it keeps the hue it would come back with
        const QPointF kept(place.x(), on ? place.y() : 0.8);
        R::instance()->setValues({{useId, on}, {accentId, accentAt(kept, KisStudioTheme::current().lightness < 0.5)}});
    };
    accent.reset = [accentId, useId]() {
        const QColor color = KisStudioTheme::restingParams().accent;
        if (color.isValid()) R::instance()->setValues({{useId, true}, {accentId, color}});
        else R::instance()->setValue(useId, false);
    };
    accent.fill = [params]() { return params().accent; };

    auto *field = new PictureField({tint, accent}, largePicture, parent);
    field->setProperty("studioSetting", amountId);
    field->key = [params]() { return QString::number(params().lightness < 0.5); };
    field->picture = [params](const QSize &size) {
        // one chroma for every hue: the most each has differs, and would draw ridges
        const bool dark = params().lightness < 0.5;
        const qreal lightness = dark ? 0.6 : 0.8;
        const qreal most = dark ? 0.14 : 0.11;
        QImage image(size.width() / 2, size.height() / 2, QImage::Format_RGB32);
        for (int x = 0; x < image.width(); x++) {
            const qreal hue = qBound(0.0, (x * 2 - 11.0) / qMax(1, size.width() - 22), 1.0);
            for (int y = 0; y < image.height(); y++) {
                const qreal up = qBound(0.0, (size.height() - 11.0 - y * 2) / qMax(1, size.height() - 22), 1.0);
                image.setPixel(x, y, oklch(lightness, most * up, hue).rgb());
            }
        }
        return image;
    };
    field->dragging = [](bool on) { KisStudioTheme::setDragging(on); };
    return field;
}

/// How light the theme is, from black at the bottom to white, in its own tint
PictureField *themeLightness(QWidget *parent)
{
    using R = KisSettingsRegistry;
    const QString id = QStringLiteral("[StudioTheme] Lightness");
    PictureField::Dot dot;
    dot.name = i18nc("@info:tooltip a theme's", "Lightness");
    dot.radius = 9;
    dot.upright = true;
    dot.where = []() { return QPointF(0.5, KisStudioTheme::current().lightness); };
    dot.move = [id](const QPointF &place) { R::instance()->setValue(id, qMax(0.05, place.y())); };
    dot.reset = [id]() { R::instance()->setValue(id, KisStudioTheme::restingParams().lightness); };
    dot.fill = []() { return KisStudioTheme::look(KisStudioTheme::current()).window; };
    auto *strip = new PictureField({dot}, largePicture, parent);
    strip->setProperty("studioSetting", id);
    strip->setFixedWidth(28);
    // the type said: a sum of strings left as it is points at strings that are gone
    strip->key = []() -> QString {
        const KisStudioTheme::Params p = KisStudioTheme::current();
        return p.tint.name() + QString::number(p.tintAmount);
    };
    strip->picture = [](const QSize &size) {
        KisStudioTheme::Params p = KisStudioTheme::current();
        QImage image(1, size.height(), QImage::Format_RGB32);
        for (int y = 0; y < image.height(); y++) {
            p.lightness = qBound(0.05, (size.height() - 11.0 - y) / qMax(1, size.height() - 22), 1.0);
            image.setPixel(0, y, KisStudioTheme::look(p).window.rgb());
        }
        return image;
    };
    strip->dragging = [](bool on) { KisStudioTheme::setDragging(on); };
    return strip;
}

// ---------------------------------------------------------------------------
// The glass

/**
 * The picture behind every glass there is: more blurred to the right, more solid upwards, solid at the top (glass off).
 * \p behind is what is on the canvas.
 */
PictureField *glassField(const QImage &behind, QWidget *parent)
{
    using R = KisSettingsRegistry;
    const QString onId = QStringLiteral("StudioGlass");
    const QString blurId = QStringLiteral("StudioGlassBlur");
    const QString opacityId = QStringLiteral("StudioGlassOpacity");
    const auto *blur = R::instance()->setting(blurId);
    const qreal most = blur ? blur->max : 4;

    PictureField::Dot dot;
    dot.name = i18nc("@info:tooltip the panels' glass", "Blurred and solid");
    dot.radius = 9;
    dot.where = [onId, blurId, opacityId, most]() {
        const bool on = R::instance()->value(onId).toBool();
        return QPointF(R::instance()->value(blurId).toDouble() / most, on ? R::instance()->value(opacityId).toDouble() : 1.0);
    };
    dot.move = [onId, blurId, opacityId, most](const QPointF &place) {
        const bool on = place.y() < 0.985;
        QVector<QPair<QString, QVariant>> values {{blurId, place.x() * most}};
        if (on) values << qMakePair(opacityId, QVariant(place.y()));
        values << qMakePair(onId, QVariant(on));
        R::instance()->setValues(values);
    };
    dot.reset = [onId, blurId, opacityId]() {
        const R *r = R::instance();
        R::instance()->setValues({{onId, r->defaultValue(onId)}, {blurId, r->defaultValue(blurId)}, {opacityId, r->defaultValue(opacityId)}});
    };
    dot.fill = [parent]() { return parent->palette().color(QPalette::Window); };

    auto *field = new PictureField({dot}, largePicture, parent);
    field->setProperty("studioSetting", opacityId);
    field->key = [parent]() { return parent->palette().color(QPalette::Window).name(); };
    // blurred ever wider, each made once for the size the field has
    auto levels = std::make_shared<QVector<QImage>>();
    field->picture = [behind, levels, parent](const QSize &size) {
        const QSize half(qMax(8, size.width() / 2), qMax(8, size.height() / 2));
        if (levels->isEmpty() || levels->first().size() != half) {
            levels->clear();
            const QImage covering = KisLanczos::scaled(behind, half, Qt::KeepAspectRatioByExpanding);
            const QImage sharp = covering.copy((covering.width() - half.width()) / 2, (covering.height() - half.height()) / 2, half.width(), half.height())
                                     .convertToFormat(QImage::Format_RGB32);
            *levels << sharp;
            for (const int by : {2, 4, 8, 14, 22}) {
                const QSize small(qMax(2, half.width() / by), qMax(2, half.height() / by));
                *levels << KisLanczos::scaled(KisLanczos::scaled(sharp, small), half).convertToFormat(QImage::Format_RGB32);
            }
        }
        const QColor solid = parent->palette().color(QPalette::Window);
        QImage image(half, QImage::Format_RGB32);
        const int last = levels->size() - 1;
        for (int y = 0; y < half.height(); y++) {
            const qreal up = qBound(0.0, (size.height() - 11.0 - y * 2) / qMax(1, size.height() - 22), 1.0);
            const QRgb *rows[6];
            for (int i = 0; i <= last; i++) rows[i] = reinterpret_cast<const QRgb *>(levels->at(i).constScanLine(y));
            auto *out = reinterpret_cast<QRgb *>(image.scanLine(y));
            for (int x = 0; x < half.width(); x++) {
                const qreal level = qBound(0.0, (x * 2 - 11.0) / qMax(1, size.width() - 22), 1.0) * last;
                const int below = qMin(int(level), last - 1);
                const qreal t = level - below;
                auto mixed = [&](int a, int b, int c) { return qRound((a + (b - a) * t) * (1 - up) + c * up); };
                const QRgb one = rows[below][x], two = rows[below + 1][x];
                out[x] = qRgb(mixed(qRed(one), qRed(two), solid.red()), mixed(qGreen(one), qGreen(two), solid.green()),
                              mixed(qBlue(one), qBlue(two), solid.blue()));
            }
        }
        return image;
    };
    return field;
}

#ifdef Q_OS_WIN
/**
 * The screens as they stand, and on them the area the tablet covers: a click on a screen gives the tablet that screen,
 * its edges and corners are dragged, the area itself moves, a right click leaves it to the tablet again.
 */
class TabletAreaPicture : public QWidget
{
public:
    explicit TabletAreaPicture(QWidget *parent)
        : QWidget(parent)
    {
        setFixedHeight(largePicture + 2 * KisModernStyle::space2);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMouseTracking(true);
        setProperty("studioSetting", modeId());
        if (qGuiApp->primaryScreen()) {
            Q_FOREACH (QPlatformScreen *screen, qGuiApp->primaryScreen()->handle()->virtualSiblings()) m_screens << screen->geometry();
        }
        Q_FOREACH (const QRect &screen, m_screens) m_all |= screen;
        refresh();
    }

    void refresh()
    {
        if (m_drag) return;
        m_mode = KisSettingsRegistry::instance()->value(modeId()).toString();
        m_area = m_mode == QLatin1String("custom") ? QRect(read("X"), read("Y"), read("Width"), read("Height")) & m_all : m_all;
        if (m_area.isEmpty()) m_area = m_all;
        update();
    }

protected:
    static QString modeId() { return QStringLiteral("kritadisplayrc wintabResolutionMode"); }
    static QString edgeId(const char *edge) { return QStringLiteral("kritadisplayrc wintabCustomResolution") + QLatin1String(edge); }
    static int read(const char *edge) { return KisSettingsRegistry::instance()->value(edgeId(edge)).toInt(); }

    qreal scale() const
    {
        const qreal room = 2 * KisModernStyle::space2;
        return qMin((width() - room) / qMax(1, m_all.width()), (height() - room) / qMax(1, m_all.height()));
    }

    QRectF shown(const QRect &r) const
    {
        const qreal s = scale();
        const QPointF origin((width() - m_all.width() * s) / 2, (height() - m_all.height() * s) / 2);
        return QRectF(origin + QPointF(r.topLeft() - m_all.topLeft()) * s, QSizeF(r.size()) * s);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.fillPath(KisModernStyle::squircle(QRectF(rect()), KisModernStyle::tileRadius), ink(this, 0.05));
        for (int i = 0; i < m_screens.size(); i++) {
            const QRectF screen = shown(m_screens[i]).adjusted(1, 1, -1, -1);
            painter.fillPath(KisModernStyle::squircle(screen, KisModernStyle::cornerRadius), ink(this, i == m_hovered && !m_drag ? 0.2 : 0.12));
        }
        // the tablet knows its own area, which can't be read
        if (m_mode == QLatin1String("wintab") && !m_drag) return;
        const QRectF area = shown(m_area).adjusted(1, 1, -1, -1);
        const QPainterPath shape = KisModernStyle::squircle(area, KisModernStyle::cornerRadius);
        QColor accent = palette().color(QPalette::Link);
        painter.setPen(QPen(accent, 2));
        accent.setAlphaF(0.18);
        painter.setBrush(accent);
        painter.drawPath(shape);
    }

    /// The edges of the area under \p pos
    Qt::Edges edgesAt(const QPoint &pos) const
    {
        const QRectF area = shown(m_area);
        const qreal reach = 6;
        if (!area.adjusted(-reach, -reach, reach, reach).contains(pos)) return Qt::Edges();
        Qt::Edges edges;
        if (qAbs(pos.x() - area.left()) <= reach) edges |= Qt::LeftEdge;
        else if (qAbs(pos.x() - area.right()) <= reach) edges |= Qt::RightEdge;
        if (qAbs(pos.y() - area.top()) <= reach) edges |= Qt::TopEdge;
        else if (qAbs(pos.y() - area.bottom()) <= reach) edges |= Qt::BottomEdge;
        return edges;
    }

    int screenAt(const QPoint &pos) const
    {
        for (int i = 0; i < m_screens.size(); i++) {
            if (shown(m_screens[i]).contains(pos)) return i;
        }
        return -1;
    }

    void showCursor(const QPoint &pos)
    {
        const Qt::Edges edges = edgesAt(pos);
        const bool across = edges & (Qt::LeftEdge | Qt::RightEdge), along = edges & (Qt::TopEdge | Qt::BottomEdge);
        if (across && along) {
            const bool falling = (edges & Qt::LeftEdge && edges & Qt::TopEdge) || (edges & Qt::RightEdge && edges & Qt::BottomEdge);
            setCursor(falling ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
        } else {
            setCursor(across ? Qt::SizeHorCursor : along ? Qt::SizeVerCursor : Qt::PointingHandCursor);
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        m_pressed = true;
        m_pressPos = event->pos();
        m_edges = edgesAt(event->pos());
        m_from = m_area;
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_pressed) {
            const int hovered = screenAt(event->pos());
            if (hovered != m_hovered) {
                m_hovered = hovered;
                update();
            }
            showCursor(event->pos());
            return;
        }
        const QPointF moved = QPointF(event->pos() - m_pressPos) / qMax(1e-6, scale());
        if (!m_drag) {
            if ((event->pos() - m_pressPos).manhattanLength() < 4) return;
            m_drag = true;
            m_busy.reset(new Busy);
        }
        // no smaller than a tenth of the screens
        const QSize least = m_all.size() / 10;
        QRect area = m_from;
        if (!m_edges) {
            area.translate(moved.toPoint());
            area.moveLeft(qBound(m_all.left(), area.left(), m_all.right() + 1 - area.width()));
            area.moveTop(qBound(m_all.top(), area.top(), m_all.bottom() + 1 - area.height()));
        }
        if (m_edges & Qt::LeftEdge) area.setLeft(edge(m_from.left() + moved.x(), m_all.left(), m_from.right() - least.width(), true));
        if (m_edges & Qt::RightEdge) area.setRight(edge(m_from.right() + moved.x(), m_from.left() + least.width(), m_all.right(), true));
        if (m_edges & Qt::TopEdge) area.setTop(edge(m_from.top() + moved.y(), m_all.top(), m_from.bottom() - least.height(), false));
        if (m_edges & Qt::BottomEdge) area.setBottom(edge(m_from.bottom() + moved.y(), m_from.top() + least.height(), m_all.bottom(), false));
        m_area = area;
        update();
    }

    /// An edge within its limits, on a screen's edge when that near it
    int edge(qreal at, int low, int high, bool across) const
    {
        const qreal near = 4 / qMax(1e-6, scale());
        int best = qRound(at);
        Q_FOREACH (const QRect &screen, m_screens) {
            const bool first = m_edges & (across ? Qt::LeftEdge : Qt::TopEdge);
            const int own = across ? (first ? screen.left() : screen.right()) : (first ? screen.top() : screen.bottom());
            if (qAbs(own - at) < near) best = own;
        }
        return qBound(low, best, high);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || !m_pressed) return;
        const bool dragged = m_drag;
        m_pressed = false;
        m_drag = false;
        m_busy.reset();
        if (!dragged) {
            const int screen = screenAt(event->pos());
            if (screen < 0) return;
            m_area = m_screens[screen];
        }
        KisSettingsRegistry::instance()->setValues({{edgeId("X"), m_area.x()}, {edgeId("Y"), m_area.y()}, {edgeId("Width"), m_area.width()},
                                                    {edgeId("Height"), m_area.height()}, {modeId(), QStringLiteral("custom")}});
        showCursor(event->pos());
    }

    void contextMenuEvent(QContextMenuEvent *) override { KisSettingsRegistry::instance()->reset(modeId()); }

    void leaveEvent(QEvent *) override
    {
        m_hovered = -1;
        update();
    }

private:
    QVector<QRect> m_screens; ///< in the screens' own pixels, as the tablet's area is kept
    QRect m_all;
    QRect m_area;
    QRect m_from;
    QString m_mode;
    int m_hovered {-1};
    bool m_pressed {false};
    bool m_drag {false};
    QPoint m_pressPos;
    Qt::Edges m_edges;
    std::unique_ptr<Busy> m_busy;
};
#endif

} // namespace

#endif // KISSTUDIOSETTINGSPICTURES_P_H
