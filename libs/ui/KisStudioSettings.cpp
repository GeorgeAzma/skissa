/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioLayout.h"
#include "KisStudioSettings.h"

#include "widgets/KisStudioColorField.h"

#include <KisTouchMode.h>

#include "KisStudioBarButtons.h"
#include "KisStudioControls.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QFontComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPointer>
#include <QProcess>
#include <memory>
#include <QPushButton>
#include <QSharedPointer>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QHelpEvent>
#include <QToolTip>
#include <QVBoxLayout>
#include <QVariantAnimation>

#include <KConfig>
#include <KConfigGroup>
#include <KSharedConfig>
#include <kfts_fuzzy_match.h>
#include <klocalizedstring.h>

#include <KoColor.h>
#include <KoColorSpaceRegistry.h>
#include <KoColorSpaceEngine.h>
#include <KoConfigAuthorPage.h>
#include <KoFileDialog.h>
#include <KoResourcePaths.h>

#include "KisMainWindow.h"
#include "KisPenRecorder.h"
#include <kactioncollection.h>
#include "KisPart.h"
#include "KisStudioFind.h"
#include "KisModernStyle.h"
#include "KisSettingsRegistry.h"
#include "KisSettingsTransfer.h"
#include "KisSkissaUpdater.h"
#include "KisStudioGlass.h"
#include "KisStudioGround.h"
#include "KisStudioMotion.h"
#include "KisStudioTheme.h"
#include "KisStudioTips.h"
#include "widgets/KisStudioPicker.h"
#include "widgets/KisStudioValueRow.h"
#include "KisViewManager.h"
#include "KisView.h"
#include "kis_canvas2.h"
#include "dialogs/KisKeysPage.h"
#include "KisPlatformPluginInterfaceFactory.h"
#include "kis_config.h"
#include "kis_config_notifier.h"
#include "kis_cubic_curve.h"
#include "kis_icon_utils.h"
#include "kis_image_config.h"
#include <kis_global.h>
#include "kis_node_view_color_scheme.h"
#include "KisLayerColorNames.h"
#include "widgets/kis_curve_widget.h"

#ifdef Q_OS_WIN
#endif
#include "KisStudioPenPreview.h"
#include "KisStudioSettingsPictures_p.h"

#include <cmath>
#include <type_traits>
#include <KisLanczos.h>

namespace {

using R = KisSettingsRegistry;
using Setting = KisSettingsRegistry::Setting;
using Kind = KisSettingsRegistry::Kind;

const QString searchId = QStringLiteral("search");
const QString changedId = QStringLiteral("changed");
const QString aloneId = QStringLiteral("alone");
const QString keysSection = QStringLiteral("keys");

/// Whether a dialog or popup opened by a card (a color dialog, a color field's picker) is up; rebuilding would close it
bool cardDialogOpen()
{
    Q_FOREACH (QWidget *top, QApplication::topLevelWidgets()) {
        if (!top->isVisible() || (!qobject_cast<QDialog *>(top) && !top->inherits("KisStudioPopup"))) continue;
        for (QWidget *w = top->parentWidget(); w; w = w->parentWidget()) {
            if (w->objectName() == QLatin1String("studioSettingsCard")) return true;
        }
    }
    return false;
}

constexpr int railWidth = 150;
constexpr int bodyWidth = 470;
constexpr int controlWidth = 220;

QLabel *titleLabel(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    QFont font = label->font();
    font.setWeight(QFont::DemiBold);
    label->setFont(font);
    return label;
}

/// Text in another ink than the theme's own
enum class Ink { Quiet, Link };

/// Gives \p label its ink in the theme of now; followTheme() does it again when the theme changes
void setInk(QLabel *label, Ink ink)
{
    label->setProperty("studioInk", int(ink));
    QPalette palette = label->palette();
    const QPalette now = qApp->palette();
    palette.setColor(QPalette::WindowText,
                     ink == Ink::Link ? now.color(QPalette::Link) : KisModernStyle::secondaryInk(now.color(QPalette::WindowText)));
    label->setPalette(palette);
}

void followTheme(QWidget *page)
{
    Q_FOREACH (QLabel *label, page->findChildren<QLabel *>()) {
        const QVariant ink = label->property("studioInk");
        if (ink.isValid()) setInk(label, Ink(ink.toInt()));
    }
    Q_FOREACH (QAbstractButton *button, page->findChildren<QAbstractButton *>()) KisIconUtils::updateIcon(button);
}

QLabel *dimLabel(const QString &text, QWidget *parent)
{
    auto *label = new QLabel(text, parent);
    setInk(label, Ink::Quiet);
    label->setWordWrap(true);
    return label;
}

/// Shows a short message in the Settings panel, or on the canvas when \p from isn't inside it
void say(QWidget *from, const QString &text)
{
    for (QWidget *w = from; w; w = w->parentWidget()) {
        if (auto *settings = qobject_cast<KisStudioSettings *>(w)) {
            settings->say(text);
            return;
        }
    }
    KisMainWindow *window = from ? qobject_cast<KisMainWindow *>(from->window()) : nullptr;
    if (!window && from && from->window()) window = qobject_cast<KisMainWindow *>(from->window()->parentWidget());
    if (window && window->viewManager()) window->viewManager()->showFloatingMessage(text, QIcon());
}

// ---------------------------------------------------------------------------
// Controls

/// An on/off switch: a pill with a sliding knob
class Switch : public QAbstractButton
{
public:
    explicit Switch(QWidget *parent)
        : QAbstractButton(parent)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        m_slide.setDuration(KisModernStyle::changeDuration);
        m_slide.setEasingCurve(KisModernStyle::motionCurve());
        connect(&m_slide, &QVariantAnimation::valueChanged, this, [this]() { update(); });
        connect(this, &QAbstractButton::toggled, this, [this](bool on) {
            m_slide.stop();
            m_slide.setStartValue(m_position);
            m_slide.setEndValue(on ? 1.0 : 0.0);
            m_slide.start();
        });
    }

    /// Sets the state without animating or emitting toggled()
    void show(bool on)
    {
        if (on == isChecked()) return;
        const QSignalBlocker blocker(this);
        setChecked(on);
        m_slide.stop();
        m_position = on ? 1.0 : 0.0;
        update();
    }

    QSize sizeHint() const override { return QSize(34, 20); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (m_slide.state() == QAbstractAnimation::Running) m_position = m_slide.currentValue().toReal();
        else m_position = isChecked() ? 1.0 : 0.0;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF track = QRectF(0, 0, 34, 20).translated((width() - 34) / 2.0, (height() - 20) / 2.0);
        QColor fill = KisModernStyle::mix(ink(this, underMouse() ? 0.3 : 0.22), ink(this, 1.0), m_position);
        if (!isEnabled()) fill.setAlphaF(fill.alphaF() * 0.4);
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawPath(KisModernStyle::squircle(track, track.height() / 2));
        // The knob is light on the faint track and dark on the bright one
        QColor dark = palette().color(QPalette::Window);
        dark.setAlpha(255);
        QColor knob = KisModernStyle::mix(ink(this, 1.0), dark, m_position);
        if (!isEnabled()) knob.setAlphaF(0.5);
        painter.setBrush(knob);
        painter.drawEllipse(QPointF(track.left() + 10 + 14 * m_position, track.center().y()), 7, 7);
        if (hasFocus()) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(palette().color(QPalette::Highlight), 1.5));
            painter.drawPath(KisModernStyle::squircle(track.adjusted(-2, -2, 2, 2), track.height() / 2 + 2));
        }
    }

    void enterEvent(QEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }

private:
    QVariantAnimation m_slide;
    qreal m_position {0};
};

/// A row of mutually exclusive choices
class Segmented : public QWidget
{
public:
    std::function<void(int)> picked;

    Segmented(const QStringList &texts, QWidget *parent)
        : QWidget(parent)
        , m_texts(texts)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setAttribute(Qt::WA_Hover);
        setMouseTracking(true);
    }

    static int widthFor(const QStringList &texts, const QFontMetrics &metrics)
    {
        int width = 4;
        Q_FOREACH (const QString &text, texts) width += metrics.horizontalAdvance(text) + 20;
        return width;
    }

    void setCurrent(int index)
    {
        if (index == m_current) return;
        m_current = index;
        update();
    }

    /// What each choice is, shown over it
    void setTips(const QStringList &tips) { m_tips = tips; }

    QSize sizeHint() const override { return QSize(widthFor(m_texts, fontMetrics()), 26); }

protected:
    QRectF part(int i) const
    {
        const qreal total = widthFor(m_texts, fontMetrics()) - 4;
        const qreal scale = (width() - 4) / qMax<qreal>(1, total);
        qreal x = 2;
        for (int j = 0; j < i; j++) x += (fontMetrics().horizontalAdvance(m_texts[j]) + 20) * scale;
        return QRectF(x, 2, (fontMetrics().horizontalAdvance(m_texts[i]) + 20) * scale, height() - 4);
    }

    int at(const QPoint &pos) const
    {
        for (int i = 0; i < m_texts.size(); i++) {
            if (part(i).contains(pos)) return i;
        }
        return -1;
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF frame = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setPen(QPen(ink(this, 0.14), 1));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(KisModernStyle::squircle(frame, KisModernStyle::cornerRadius + 2));
        for (int i = 0; i < m_texts.size(); i++) {
            const QRectF r = part(i);
            if (i == m_current || i == m_hovered) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(ink(this, i == m_current ? 0.16 : 0.06));
                painter.drawPath(KisModernStyle::squircle(r, KisModernStyle::cornerRadius));
            }
            painter.setPen(i == m_current ? palette().color(QPalette::WindowText) : KisModernStyle::secondaryInk(palette().color(QPalette::WindowText)));
            painter.drawText(r, Qt::AlignCenter, m_texts[i]);
        }
        if (hasFocus() && m_current >= 0) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(palette().color(QPalette::Highlight), 1.5));
            const QRectF r = part(m_current);
            painter.drawPath(KisModernStyle::squircle(r, KisModernStyle::cornerRadius));
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int hovered = at(event->pos());
        if (hovered != m_hovered) {
            m_hovered = hovered;
            update();
        }
    }

    void leaveEvent(QEvent *) override
    {
        m_hovered = -1;
        update();
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip && !m_tips.isEmpty()) {
            auto *help = static_cast<QHelpEvent *>(event);
            const int i = at(help->pos());
            const QString tip = i >= 0 ? m_tips.value(i) : QString();
            if (tip.isEmpty()) QToolTip::hideText();
            else QToolTip::showText(help->globalPos(), KisStudioTips::html(tip), this, part(i).toAlignedRect());
            return true;
        }
        return QWidget::event(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        choose(at(event->pos()));
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Left) choose(qMax(0, m_current - 1));
        else if (event->key() == Qt::Key_Right) choose(qMin(m_texts.size() - 1, m_current + 1));
        else QWidget::keyPressEvent(event);
    }

private:
    void choose(int index)
    {
        if (index < 0 || index == m_current) return;
        m_current = index;
        update();
        if (picked) picked(index);
    }

    QStringList m_texts;
    QStringList m_tips;
    int m_current {-1};
    int m_hovered {-1};
};

/// A name shown as a chip in the accent, such as the layer in the layer names' example
class NameChip : public QLabel
{
public:
    NameChip(const QString &text, QWidget *parent)
        : QLabel(text, parent)
    {
        setAlignment(Qt::AlignCenter);
        setContentsMargins(KisModernStyle::space2, KisModernStyle::hairline, KisModernStyle::space2, KisModernStyle::hairline);
        QPalette pal = palette();
        pal.setColor(QPalette::WindowText, pal.color(QPalette::HighlightedText));
        setPalette(pal);
    }

protected:
    void paintEvent(QPaintEvent *event) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.fillPath(KisModernStyle::squircle(QRectF(rect()), KisModernStyle::cornerRadius + 1), palette().color(QPalette::Highlight));
        painter.end();
        QLabel::paintEvent(event);
    }
};

// ---------------------------------------------------------------------------
// Cards

/// Draws a cursor choice's shape into a 20 px square at the painter's origin
void paintChoice(QPainter &painter, bool outline, int value, const QColor &ink, qreal width = 1.5)
{
    QPen pen(ink, width);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);
    const QPointF c(10, 10);
    if (outline) {
        switch (value) {
        case OUTLINE_CIRCLE:
            painter.drawEllipse(c, 7, 7);
            break;
        case OUTLINE_FULL: {
            // a brush tip's own shape
            QPainterPath tip;
            tip.moveTo(4, 12);
            tip.cubicTo(3, 5, 12, 2, 16, 6);
            tip.cubicTo(19, 10, 15, 17, 9, 16);
            tip.cubicTo(6, 16, 4.5, 14.5, 4, 12);
            painter.drawPath(tip);
            break;
        }
        case OUTLINE_TILT:
            painter.drawEllipse(c, 8, 4.5);
            painter.drawLine(c, QPointF(17, 3));
            break;
        default:
            break;
        }
        return;
    }
    switch (value) {
    case CURSOR_STYLE_POINTER: {
        QPolygonF arrow({QPointF(6, 3), QPointF(6, 16), QPointF(9.5, 12.5), QPointF(12, 17.5), QPointF(14, 16.5), QPointF(11.5, 11.5), QPointF(16, 11.5)});
        painter.drawPolygon(arrow);
        break;
    }
    case CURSOR_STYLE_SMALL_ROUND:
        painter.drawEllipse(c, 2.5, 2.5);
        break;
    case CURSOR_STYLE_CROSSHAIR:
        painter.drawLine(QPointF(10, 3), QPointF(10, 7.5));
        painter.drawLine(QPointF(10, 12.5), QPointF(10, 17));
        painter.drawLine(QPointF(3, 10), QPointF(7.5, 10));
        painter.drawLine(QPointF(12.5, 10), QPointF(17, 10));
        break;
    case CURSOR_STYLE_TRIANGLE_RIGHTHANDED:
        painter.drawPolygon(QPolygonF({QPointF(5, 5), QPointF(15, 9), QPointF(9, 15)}));
        break;
    case CURSOR_STYLE_TRIANGLE_LEFTHANDED:
        painter.drawPolygon(QPolygonF({QPointF(15, 5), QPointF(5, 9), QPointF(11, 15)}));
        break;
    case CURSOR_STYLE_BLACK_PIXEL:
    case CURSOR_STYLE_WHITE_PIXEL:
        painter.setPen(Qt::NoPen);
        painter.setBrush(value == CURSOR_STYLE_BLACK_PIXEL ? QColor(Qt::black) : QColor(Qt::white));
        painter.drawRect(QRectF(8.5, 8.5, 3, 3));
        painter.setPen(QPen(ink, width / 2));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(QRectF(8.5, 8.5, 3, 3));
        break;
    case CURSOR_STYLE_TOOLICON:
        painter.drawLine(QPointF(5, 15), QPointF(15, 5));
        painter.drawEllipse(QPointF(5, 15), 1.5, 1.5);
        break;
    case CURSOR_STYLE_ERASER:
        painter.drawPath(KisModernStyle::squircle(QRectF(5, 7, 10, 6), 2));
        break;
    default:
        break;
    }
}

/// A choice drawn as what it gives, for the cursors' shapes; a null icon where words are clearer
QIcon choicePicture(const QString &id, int value, const QColor &ink, qreal ratio)
{
    const bool pointer = id == QLatin1String("newCursorStyle") || id == QLatin1String("eraserCursorStyle");
    const bool outline = id == QLatin1String("newOutlineStyle") || id == QLatin1String("eraserOutlineStyle");
    const bool sampler = id == QLatin1String("colorSamplerPreviewStyle");
    if (!pointer && !outline && !sampler) return QIcon();
    const QSize size(20, 20);
    QPixmap picture(size * ratio);
    picture.setDevicePixelRatio(ratio);
    picture.fill(Qt::transparent);
    QPainter painter(&picture);
    painter.setRenderHint(QPainter::Antialiasing, true);
    if (sampler) {
        // the place sampled, and where its color shows: around it, or beside it on one side
        QColor sampled = ink;
        sampled.setAlphaF(0.5);
        const QPointF at = value == 2 ? QPointF(15, 10) : value == 3 ? QPointF(5, 10) : value == 4 ? QPointF(10, 16) : QPointF(10, 10);
        if (value == 1) {
            painter.setPen(QPen(sampled, 3.5));
            painter.drawEllipse(at, 7, 7);
        } else if (value > 1) {
            const QPointF middle = value == 2 ? QPointF(6, 10) : value == 3 ? QPointF(14, 10) : QPointF(10, 6.5);
            painter.fillPath(KisModernStyle::squircle(QRectF(middle - QPointF(4.5, 4.5), QSizeF(9, 9)), KisModernStyle::hairline), sampled);
        }
        painter.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(at - QPointF(2.5, 0), at + QPointF(2.5, 0));
        painter.drawLine(at - QPointF(0, 2.5), at + QPointF(0, 2.5));
        return QIcon(picture);
    }
    paintChoice(painter, outline, value, ink);
    return QIcon(picture);
}

/// A choice too rare or too close to another to be offered; whoever has it keeps it, and Krita's files may bring it
bool isRareChoice(const QString &id, int value)
{
    if (id == QLatin1String("newCursorStyle") || id == QLatin1String("eraserCursorStyle")) {
        return value == CURSOR_STYLE_TOOLICON || value == CURSOR_STYLE_TRIANGLE_RIGHTHANDED || value == CURSOR_STYLE_TRIANGLE_LEFTHANDED
            || value == CURSOR_STYLE_BLACK_PIXEL || value == CURSOR_STYLE_WHITE_PIXEL;
    }
    // smooth: as the best one, a little softer
    return id == QLatin1String("OpenGLFilterMode") && value == 2;
}

/// The cursor as it rests over a stroke on the canvas: its outline, its pointer and the outline's color
class CursorPreview : public QWidget
{
public:
    CursorPreview(QWidget *parent, bool eraser)
        : QWidget(parent)
        , m_eraser(eraser)
    {
        setFixedHeight(64);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        const QString prefix = eraser ? QStringLiteral("eraser") : QStringLiteral("new");
        m_pointerId = prefix + QStringLiteral("CursorStyle");
        m_outlineId = prefix + QStringLiteral("OutlineStyle");
        m_colorId = eraser ? QStringLiteral("eraserCursorMaincColor") : QStringLiteral("cursorMaincColor");
        connect(R::instance(), &R::valueChanged, this, [this](const QString &id) {
            if (id.isEmpty() || id == m_pointerId || id == m_outlineId || id == m_colorId) update();
        });
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QColor ink = palette().color(QPalette::WindowText);
        QColor ground = ink;
        ground.setAlphaF(0.05);
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.fillPath(KisModernStyle::squircle(box, KisModernStyle::tileRadius), ground);

        // a wavy stroke that ends under the cursor; the eraser's cursor sits in the gap it erased
        const qreal mid = height() / 2.0;
        const QPointF at(width() * 0.62, mid);
        const qreal left = KisModernStyle::space3 + 6;
        const qreal right = m_eraser ? width() - KisModernStyle::space3 - 6 : at.x();
        QVector<QPointF> points;
        QVector<qreal> widths;
        const int steps = 48;
        for (int i = 0; i <= steps; i++) {
            const qreal t = qreal(i) / steps;
            const qreal x = left + (right - left) * t;
            const qreal fade = m_eraser ? 1.0 : qBound(0.0, (at.x() - x) / 24.0, 1.0);
            points << QPointF(x, mid + std::sin(t * M_PI * 2.2) * 9 * fade);
            widths << 2 + 8 * std::sin(qMin(1.0, t * 1.4) * M_PI_2);
        }
        QColor stroke = ink;
        stroke.setAlphaF(0.55);
        QPainterPath path = KisStudioPenPreview::ribbon(points, widths);
        if (m_eraser) {
            QPainterPath gap;
            gap.addEllipse(at, 15, 15);
            path = path.subtracted(gap);
        }
        painter.fillPath(path, stroke);

        R *r = R::instance();
        const int outline = r->value(m_outlineId).toInt();
        const QColor color = r->value(m_colorId).value<QColor>();
        if (outline != OUTLINE_NONE) {
            painter.save();
            painter.translate(at - QPointF(20, 20));
            painter.scale(2, 2);
            paintChoice(painter, true, outline, color, 0.6);
            painter.restore();
        }
        // the pointer with a halo, as it stands out on any image
        const int pointer = r->value(m_pointerId).toInt();
        painter.save();
        // where each shape's hot spot is in its square
        const QPointF hotSpot = pointer == CURSOR_STYLE_POINTER ? QPointF(6, 3) : pointer == CURSOR_STYLE_TOOLICON ? QPointF(5, 15) : QPointF(10, 10);
        painter.translate(at - hotSpot);
        paintChoice(painter, false, pointer, palette().color(QPalette::Window), 3.5);
        paintChoice(painter, false, pointer, ink, 1.5);
        painter.restore();
    }

private:
    bool m_eraser;
    QString m_pointerId;
    QString m_outlineId;
    QString m_colorId;
};

/// A strip that shows what a few look settings make, drawn again when one of them changes
class LookSwatch : public QWidget
{
public:
    LookSwatch(QWidget *parent, const QStringList &ids, std::function<void(QPainter &, const QRectF &, const QColor &ink)> paint)
        : QWidget(parent)
        , m_paint(paint)
    {
        setFixedHeight(44);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(R::instance(), &R::valueChanged, this, [this, ids](const QString &id) {
            if (id.isEmpty() || ids.contains(id)) update();
        });
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setClipPath(KisModernStyle::squircle(box, KisModernStyle::tileRadius));
        m_paint(painter, box, palette().color(QPalette::WindowText));
    }

private:
    std::function<void(QPainter &, const QRectF &, const QColor &)> m_paint;
};

/// How a number setting is shown: the stored value times \p scale (e.g. 1/60 shows seconds as minutes)
struct Number {
    Number(const QString &label = QString(), qreal scale = 1, int decimals = 0, const QString &suffix = QString(), qreal step = 1)
        : label(label), scale(scale), decimals(decimals), suffix(suffix), step(step)
    {
    }
    QString label;
    qreal scale;
    int decimals;
    QString suffix;
    qreal step;
    /// An optional narrower range than the setting's, in shown units
    qreal low {NAN};
    qreal high {NAN};
    /// The bar goes by ratios (sizes, counts that grow by ratios)
    bool byRatio {false};
    /// Write only when the slider is released, for settings that are costly to change (e.g. clearing undo, restarting threads)
    bool onRelease {false};
};

/// Calls back when the pointer enters or leaves \p watched
class HoverWatch : public QObject
{
public:
    HoverWatch(QWidget *watched, std::function<void()> changed)
        : QObject(watched)
        , m_changed(changed)
    {
        watched->setAttribute(Qt::WA_Hover);
        watched->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        // a moment later: a Leave also comes while the watched widget's children are being deleted, and the
        // call is dropped if this goes with them
        if (event->type() == QEvent::Enter || event->type() == QEvent::Leave) QTimer::singleShot(0, this, m_changed);
        return false;
    }

private:
    std::function<void()> m_changed;
};

/// Builds a card's rows, each kept in sync with its setting in both directions
struct Builder {
    QWidget *card {nullptr};
    QVBoxLayout *layout {nullptr};
    QLabel *title {nullptr};
    /// The title's row
    QHBoxLayout *header {nullptr};
    KisMainWindow *window {nullptr};
    QVector<std::function<void()>> refresh;
    /// Built for the Changed view: rows at their defaults are left out, the others get a reset
    bool changedOnly {false};
    /// The rows and the setting each shows
    QVector<QPair<QWidget *, QString>> rows;
    /// What the Changed view and a section's page leave out; showWhen keeps these hidden
    std::shared_ptr<QSet<QWidget *>> left {std::make_shared<QSet<QWidget *>>()};
    /// Where the rare rows start
    int moreFrom {-1};
    /// Where text starts in a card, the same in every row: as far in as a value row's name
    static constexpr int textInset = KisModernStyle::space3;
    /// The property of a picture that keeps to the text's edges
    static constexpr const char *pictureProperty = "studioCardPicture";

    /// Pictures added as they are keep to the text's edges too
    void alignPictures()
    {
        for (int i = 0; i < layout->count(); i++) {
            QWidget *widget = layout->itemAt(i)->widget();
            if (!widget || !widget->property(pictureProperty).toBool()) continue;
            auto *holder = new QWidget(card);
            auto *line = new QHBoxLayout(holder);
            line->setContentsMargins(textInset, KisModernStyle::hairline, textInset, KisModernStyle::hairline);
            layout->insertWidget(i, holder);
            line->addWidget(widget);
        }
    }

    /// Adds \p widget, a picture or a control of its own shape, across the card
    void picture(QWidget *widget)
    {
        widget->setProperty(pictureProperty, true);
        layout->addWidget(widget);
    }

    /// The rows after this one are rare: they are found by searching (or in the Changed view), not on the page
    void more() { moreFrom = layout->count(); }

    void leaveOutRare()
    {
        for (int i = moreFrom; moreFrom >= 0 && i < layout->count(); i++) {
            QWidget *widget = layout->itemAt(i)->widget();
            if (!widget) continue;
            *left << widget;
            widget->hide();
        }
    }

    R *registry() const { return R::instance(); }

    /// Runs \p show now and whenever a setting changes
    void follow(const std::function<void()> &show)
    {
        show();
        refresh << show;
    }

    Switch *boundSwitch(const QString &id)
    {
        auto *control = new Switch(card);
        QObject::connect(control, &QAbstractButton::toggled, card, [id](bool on) { R::instance()->setValue(id, on); });
        follow([control, id]() { control->show(R::instance()->value(id).toBool()); });
        return control;
    }

    QString labelOf(const QString &id) const
    {
        const Setting *s = registry()->setting(id);
        return s ? s->label : id;
    }

    static QString notesOf(const Setting &setting)
    {
        QStringList notes;
        if (!setting.help.isEmpty()) notes << setting.help;
        if (setting.flags & R::NewViews) notes << KisStudioTips::note(i18nc("@info:tooltip", "For images opened from now on"));
        if (setting.flags & R::Machine) notes << KisStudioTips::note(i18nc("@info:tooltip", "Not included when you export settings"));
        return notes.join(QLatin1Char('\n'));
    }

    QWidget *row(const QString &label, QWidget *control, const QString &id = QString(), bool controlBelow = false)
    {
        auto *row = new QWidget(card);
        auto *text = new QLabel(label, row);
        text->setWordWrap(true);
        auto *box = controlBelow ? static_cast<QBoxLayout *>(new QVBoxLayout(row)) : static_cast<QBoxLayout *>(new QHBoxLayout(row));
        box->setContentsMargins(textInset, 0, textInset, 0);
        box->setSpacing(controlBelow ? 4 : 10);
        // The label's line, with a restart mark for settings that need one
        auto *line = controlBelow ? new QHBoxLayout() : static_cast<QHBoxLayout *>(box);
        if (controlBelow) {
            line->setSpacing(KisModernStyle::space3);
            box->addLayout(line);
        }
        line->addWidget(text, 1);
        if (const Setting *s = id.isEmpty() ? nullptr : registry()->setting(id)) {
            const QString notes = notesOf(*s);
            if (!notes.isEmpty()) row->setToolTip(notes);
            if (s->flags & R::Restart) line->insertWidget(1, restartMark(id, row));
            if (changedOnly && !registry()->isDefault(id)) line->addWidget(resetButton(id, row));
            if (KisStudioControls::canPinSetting(id) && !controlBelow) line->addWidget(pinButton(id, row));
        }
        rows << qMakePair(row, id);
        if (controlBelow) box->addWidget(control);
        else box->addWidget(control, 0, Qt::AlignRight | Qt::AlignVCenter);
        row->setMinimumHeight(controlBelow ? 0 : 30);
        layout->addWidget(row);
        return row;
    }

    /// Takes \p id back to its default; gone once it is there
    QToolButton *resetButton(const QString &id, QWidget *row)
    {
        auto *reset = new QToolButton(row);
        reset->setAutoRaise(true);
        reset->setFixedSize(24, 24);
        reset->setIcon(KisIconUtils::loadIcon(QStringLiteral("studio_undo")));
        reset->setToolTip(i18nc("@info:tooltip", "Reset"));
        QObject::connect(reset, &QToolButton::clicked, card, [id]() { R::instance()->reset(id); });
        follow([reset, id]() { reset->setVisible(!R::instance()->isDefault(id)); });
        return reset;
    }

    /// In the Changed view, hides what is at its default, unless nothing the card shows is changed row by row
    void leaveOutDefaults()
    {
        QSet<QWidget *> kept;
        for (const auto &row : rows) {
            if (!row.second.isEmpty() && !registry()->isDefault(row.second)) kept << row.first;
        }
        if (kept.isEmpty()) return;
        for (int i = 0; i < layout->count(); i++) {
            QWidget *widget = layout->itemAt(i)->widget();
            if (!widget || kept.contains(widget)) continue;
            *left << widget;
            widget->hide();
        }
    }

    /// A pin, under the pointer or while pinned: puts \p id on the top bar, or takes it off
    QToolButton *pinButton(const QString &id, QWidget *row)
    {
        auto *pin = new QToolButton(row);
        pin->setAutoRaise(true);
        pin->setCheckable(true);
        pin->setFixedSize(24, 24);

        const QString key = KisStudioControls::settingKey(id);
        KisMainWindow *mainWindow = window;
        const QIcon icon = KisIconUtils::loadIcon(QStringLiteral("studio_pin"));
        auto show = [pin, row, key, mainWindow, icon]() {
            const bool pinned = KisStudioBarButtons::has(mainWindow, key);
            QSignalBlocker blocker(pin);
            pin->setChecked(pinned);
            // fingers can't hover: the pin always shows in touch mode
            pin->setIcon(pinned || row->underMouse() || KisTouchMode::isActive() ? icon : QIcon());
            pin->setToolTip(pinned ? i18nc("@info:tooltip", "Unpin from the top bar") : i18nc("@info:tooltip", "Pin to the top bar"));
        };
        follow(show);
        new HoverWatch(row, show);
        if (KisStudioBarButtons *bar = KisStudioBarButtons::of(mainWindow)) {
            QObject::connect(bar, &KisStudioBarButtons::sigItemsChanged, pin, show);
        }
        QObject::connect(pin, &QToolButton::clicked, pin, [mainWindow, key, show]() {
            KisStudioBarButtons::toggle(mainWindow, key);
            show();
        });
        return pin;
    }

    /// A faint mark that \p id applies after a restart, lit while a change of it is pending
    QLabel *restartMark(const QString &id, QWidget *parent)
    {
        auto *mark = new QLabel(parent);
        mark->setPixmap(KisIconUtils::loadIcon(QStringLiteral("studio_refresh")).pixmap(12, 12));
        follow([mark, id]() {
            const bool waiting = R::instance()->waitingForRestart().contains(id);
            mark->setEnabled(waiting);
            mark->setToolTip(waiting ? i18nc("@info:tooltip", "Restart to apply") : i18nc("@info:tooltip", "Applies after a restart"));
        });
        return mark;
    }

    QWidget *toggle(const QString &id, const QString &label = QString())
    {
        return row(label.isEmpty() ? labelOf(id) : label, boundSwitch(id), id);
    }

    QWidget *number(const QString &id, const Number &look = Number())
    {
        const Setting *s = registry()->setting(id);
        if (!s) return nullptr;
        const qreal low = std::isnan(look.low) ? qMin(s->min * look.scale, s->max * look.scale) : look.low;
        const qreal high = std::isnan(look.high) ? qMax(s->min * look.scale, s->max * look.scale) : look.high;
        auto *control = new KisStudioValueRow(look.label.isEmpty() ? s->label : look.label, card);
        KisStudioValueRow::Range range;
        range.minimum = low;
        range.maximum = high;
        range.decimals = look.decimals;
        range.suffix = look.suffix;
        range.size = look.byRatio && low >= 0;
        control->setRange(range);
        const QVariant fallback = registry()->defaultValue(id);
        if (fallback.isValid()) control->setDefaultValue(fallback.toDouble() * look.scale);
        const qreal scale = look.scale;
        follow([control, id, scale]() { control->setValue(R::instance()->value(id).toDouble() * scale); });
        onChange(control, look.onRelease, [id, scale](qreal value) {
            const Setting *s = R::instance()->setting(id);
            const qreal stored = value / scale;
            R::instance()->setValue(id, s && s->fallback.userType() == QMetaType::Int ? QVariant(qRound(stored)) : QVariant(stored));
        });
        return valueRow(control, id);
    }

    /// Calls \p write with each new value of \p control, or only the one it is let go at
    void onChange(KisStudioValueRow *control, bool onRelease, const std::function<void(qreal)> &write)
    {
        if (!onRelease) {
            QObject::connect(control, &KisStudioValueRow::valueChanged, card, write);
            return;
        }
        auto *rest = new QTimer(control);
        rest->setSingleShot(true);
        rest->setInterval(150);
        QObject::connect(control, &KisStudioValueRow::valueChanged, rest, QOverload<>::of(&QTimer::start));
        QObject::connect(rest, &QTimer::timeout, control, [control, rest, write]() {
            if (QGuiApplication::mouseButtons() & Qt::LeftButton) rest->start();
            else write(control->value());
        });
    }

    /// A number across the card: its name, its value and the bar are one row
    QWidget *valueRow(KisStudioValueRow *control, const QString &id)
    {
        auto *row = new QWidget(card);
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(0, 0, 0, 0);
        line->setSpacing(KisModernStyle::space2);
        control->setClickSetsValue(true);
        line->addWidget(control, 1);
        const Setting *s = registry()->setting(id);
        if (!s) return row;
        const QString notes = notesOf(*s);
        if (!notes.isEmpty()) row->setToolTip(notes);
        if (s->flags & R::Restart) line->addWidget(restartMark(id, row));
        if (changedOnly && !registry()->isDefault(id)) line->addWidget(resetButton(id, row));
        if (KisStudioControls::canPinSetting(id)) {
            const QString key = KisStudioControls::settingKey(id);
            KisMainWindow *mainWindow = window;
            auto show = [control, mainWindow, key]() { control->setPinnable(true, KisStudioBarButtons::has(mainWindow, key)); };
            follow(show);
            if (KisStudioBarButtons *bar = KisStudioBarButtons::of(mainWindow)) {
                QObject::connect(bar, &KisStudioBarButtons::sigItemsChanged, control, show);
            }
            QObject::connect(control, &KisStudioValueRow::pinClicked, control, [mainWindow, key]() { KisStudioBarButtons::toggle(mainWindow, key); });
        }
        rows << qMakePair(row, id);
        layout->addWidget(row);
        return row;
    }

    /// A segmented control when there are few short choices, otherwise a combo box
    QWidget *choice(const QString &id, const QString &label = QString())
    {
        const Setting *s = registry()->setting(id);
        if (!s) return nullptr;
        QVector<R::Choice> choices = registry()->choices(*s);
        const QVariant now = registry()->value(id);
        choices.erase(std::remove_if(choices.begin(), choices.end(), [&](const R::Choice &c) { return c.value != now && isRareChoice(id, c.value.toInt()); }),
                      choices.end());
        QStringList texts;
        Q_FOREACH (const R::Choice &c, choices) texts << c.text;
        auto indexOf = [choices](const QVariant &value) {
            for (int i = 0; i < choices.size(); i++) {
                if (choices[i].value == value) return i;
            }
            return -1;
        };
        const QString name = label.isEmpty() ? s->label : label;
        const qreal ratio = card->devicePixelRatioF();
        const bool pictured = !choicePicture(id, choices.isEmpty() ? 0 : choices.first().value.toInt(), Qt::black, ratio).isNull();
        if (!pictured && choices.size() <= 4 && Segmented::widthFor(texts, card->fontMetrics()) <= 300) {
            auto *control = new Segmented(texts, card);
            QStringList tips;
            Q_FOREACH (const R::Choice &c, choices) tips << c.tip;
            if (!tips.join(QString()).isEmpty()) control->setTips(tips);
            control->picked = [id, choices](int i) { R::instance()->setValue(id, choices[i].value); };
            follow([control, id, indexOf]() { control->setCurrent(indexOf(R::instance()->value(id))); });
            return row(name, control, id);
        }
        auto *combo = new QComboBox(card);
        Q_FOREACH (const R::Choice &c, choices) {
            const QIcon picture = pictured ? choicePicture(id, c.value.toInt(), card->palette().color(QPalette::Text), ratio) : QIcon();
            combo->addItem(picture, c.text, c.value);
            if (!c.tip.isEmpty()) combo->setItemData(combo->count() - 1, c.tip, Qt::ToolTipRole);
        }
        combo->setMaximumWidth(controlWidth + 30);
        combo->setMinimumWidth(qMin(controlWidth, combo->sizeHint().width()));
        follow([combo, id, indexOf]() {
            const QSignalBlocker blocker(combo);
            combo->setCurrentIndex(indexOf(R::instance()->value(id)));
        });
        QObject::connect(combo, QOverload<int>::of(&QComboBox::activated), card, [combo, id](int i) {
            if (i >= 0) R::instance()->setValue(id, combo->itemData(i));
        });
        return row(name, combo, id);
    }

    QWidget *color(const QString &id, bool alpha = false, const QString &label = QString())
    {
        auto *button = new KisStudioColorField(card);
        button->setAlphaEnabled(alpha);
        button->setDefaultColor(R::instance()->defaultValue(id).value<QColor>());
        follow([button, id]() { button->setColor(R::instance()->value(id).value<QColor>()); });
        QObject::connect(button, &KisStudioColorField::colorChanged, card, [id](const QColor &c) { R::instance()->setValue(id, c); });
        return row(label.isEmpty() ? labelOf(id) : label, button, id);
    }

    /// A folder chosen with the file dialog; folders that aren't writable are refused
    QWidget *folder(const QString &id)
    {
        auto *box = new QWidget(card);
        auto *line = new QHBoxLayout(box);
        line->setContentsMargins(0, 0, 0, 0);
        auto *path = dimLabel(QString(), box);
        path->setWordWrap(false);
        path->setTextInteractionFlags(Qt::TextSelectableByMouse);
        auto *choose = new QPushButton(i18nc("@action:button choose a folder", "Choose"), box);
        line->addWidget(path, 1);
        line->addWidget(choose);
        follow([path, id]() {
            const QString value = QDir::toNativeSeparators(R::instance()->value(id).toString());
            path->setText(path->fontMetrics().elidedText(value, Qt::ElideMiddle, 300));
            path->setToolTip(value);
        });
        QWidget *parent = card;
        QObject::connect(choose, &QPushButton::clicked, card, [parent, id]() {
            KoFileDialog dialog(parent, KoFileDialog::OpenDirectory, QStringLiteral("StudioSettingsFolder"));
            dialog.setDefaultDir(R::instance()->value(id).toString());
            const QString chosen = dialog.filename();
            if (!chosen.isEmpty() && !R::instance()->setValue(id, QDir::cleanPath(chosen))) {
                say(parent, i18nc("@info", "That folder can't be written to."));
            }
        });
        return row(labelOf(id), box, id, true);
    }

    QWidget *button(const QString &text, std::function<void()> clicked)
    {
        return buttons({qMakePair(text, clicked)});
    }

    /// A row of buttons
    QWidget *buttons(const QVector<QPair<QString, std::function<void()>>> &list)
    {
        auto *holder = new QWidget(card);
        auto *line = new QHBoxLayout(holder);
        line->setContentsMargins(textInset, KisModernStyle::hairline, textInset, KisModernStyle::hairline);
        for (const auto &entry : list) {
            auto *button = new QPushButton(entry.first, holder);
            QObject::connect(button, &QPushButton::clicked, card, entry.second);
            line->addWidget(button);
        }
        line->addStretch(1);
        layout->addWidget(holder);
        return holder;
    }

    /// Adds \p text to the tooltip of the card's title
    void explain(const QString &text)
    {
        if (!title || text.isEmpty()) return;
        const QString before = title->toolTip();
        title->setToolTip(before.isEmpty() ? text : before + QStringLiteral("\n\n") + text);
    }

    /// Names the rows after it, in a card that holds a few things: quiet, as the groups' headings
    QLabel *part(const QString &text)
    {
        auto *label = new QLabel(text, card);
        QFont font = label->font();
        font.setPointSizeF(font.pointSizeF() * 0.92);
        font.setWeight(QFont::DemiBold);
        label->setFont(font);
        setInk(label, Ink::Quiet);
        // the first right under the title, the others apart from the rows above
        label->setContentsMargins(textInset, layout->count() > 1 ? KisModernStyle::space3 : KisModernStyle::space1, 0, KisModernStyle::hairline);
        layout->addWidget(label);
        return label;
    }

    /// Shows \p widget only while \p when returns true
    void showWhen(QWidget *widget, std::function<bool()> when)
    {
        if (!widget) return;
        auto left = this->left;
        follow([widget, when, left]() { widget->setVisible(when() && !left->contains(widget)); });
    }

    std::function<bool()> isOn(const QString &id) const
    {
        return [id]() { return R::instance()->value(id).toBool(); };
    }
};

struct CardDef {
    QString id;
    QString section;
    QString title;
    QStringList settings; ///< what Reset resets and what marks the card changed
    QString aliases;      ///< extra search words
    std::function<void(Builder &)> build;
    /// For a card that is a single switch: its setting, which Find can flip directly
    QString toggleId;
    /// Shown without its title in its section, as its pictures say what it is
    bool bare {false};
    /// Not in its section, only found by searching
    bool rare {false};
};

struct SectionDef {
    QString id;
    QString title;
    QString icon;
};

QVector<SectionDef> builtinSections()
{
    return {
        {QStringLiteral("appearance"), i18nc("settings section", "Appearance"), QStringLiteral("studio_effects")},
        {QStringLiteral("pen"), i18nc("settings section", "Pen"), QStringLiteral("studio_pressure")},
        {keysSection, i18nc("settings section", "Keys"), QStringLiteral("config-keyboard")},
        {QStringLiteral("tools"), i18nc("settings section", "Tools"), QStringLiteral("studio_tool_options")},
        {QStringLiteral("system"), i18nc("settings section", "System"), QStringLiteral("config-performance")},
        {QStringLiteral("help"), i18nc("settings section", "Help"), QStringLiteral("studio_help")},
    };
}

/// Cards folded into others, by their old ids, so links still find them
QString currentCardId(const QString &id)
{
    static const QHash<QString, QString> moved {
        {QStringLiteral("canvas.eraser"), QStringLiteral("canvas.cursor")},
        {QStringLiteral("appearance.tooltips"), QStringLiteral("appearance.font")},
        {QStringLiteral("canvas.sampler"), QStringLiteral("canvas.cursor")},
        {QStringLiteral("canvas.drawing"), QStringLiteral("canvas.zoom")},
        {QStringLiteral("pen.tilt"), QStringLiteral("pen.tablet")},
        {QStringLiteral("pen.kinetic"), QStringLiteral("pen.touch")},
        {QStringLiteral("color.newimages"), QStringLiteral("files.newimages")},
        {QStringLiteral("color.picker"), QStringLiteral("tools.colors")},
        {QStringLiteral("color.misc"), QStringLiteral("tools.colors")},
        {QStringLiteral("color.display"), QStringLiteral("system.screens")},
        {QStringLiteral("color.screens"), QStringLiteral("system.screens")},
        {QStringLiteral("color.proofing"), QStringLiteral("system.proofing")},
        {QStringLiteral("speed.renderer"), QStringLiteral("system.speed")},
        {QStringLiteral("speed.preview"), QStringLiteral("system.speed")},
        {QStringLiteral("speed.memory"), QStringLiteral("system.speed")},
        {QStringLiteral("speed.threads"), QStringLiteral("system.speed")},
        {QStringLiteral("speed.framerate"), QStringLiteral("system.speed")},
        {QStringLiteral("files.resources"), QStringLiteral("system.resources")},
        {QStringLiteral("files.updates"), QStringLiteral("system.updates")},
    };
    return moved.value(id, id);
}

/// The section a card's group shows in: a few large sections, each with its groups under quiet headings
QString shelfOf(const QString &group)
{
    if (group == QLatin1String("canvas")) return QStringLiteral("appearance");
    if (group == QLatin1String("files")) return QStringLiteral("system");
    return group;
}

QString sectionTitle(const QString &id)
{
    if (id == QLatin1String("canvas")) return i18nc("settings section", "Canvas");
    if (id == QLatin1String("files")) return i18nc("settings section", "Files");
    Q_FOREACH (const SectionDef &section, builtinSections()) {
        if (section.id == id) return section.title;
    }
    return QString();
}

/// A stroke waving across \p box, as wide as \p width at its fullest
QPainterPath sampleStroke(const QRectF &box, qreal width)
{
    QVector<QPointF> points;
    QVector<qreal> widths;
    const int steps = 40;
    for (int i = 0; i <= steps; i++) {
        const qreal t = qreal(i) / steps;
        points << QPointF(box.left() + box.width() * t, box.center().y() - std::sin(t * M_PI * 2) * box.height() / 2);
        widths << width * (0.15 + 0.85 * std::sin(qMin(1.0, t * 1.15 + 0.05) * M_PI));
    }
    return KisStudioPenPreview::ribbon(points, widths);
}

/// A theme as its colors at work: a stroke in the accent and two lines of its ink, on its panel
void paintScheme(QPainter &painter, const QRectF &r, const KisStudioTheme::Look &look)
{
    painter.fillRect(r, look.window);
    painter.setPen(Qt::NoPen);
    painter.setBrush(look.selection);
    painter.drawPath(sampleStroke(QRectF(r.left() + 14, r.top() + 13, r.width() - 28, 14), 9));
    for (int i = 0; i < 2; i++) {
        QColor text = look.text;
        text.setAlphaF(i ? 0.4 : 0.85);
        painter.setBrush(text);
        painter.drawRoundedRect(QRectF(r.left() + 14, r.bottom() - 19 + 7 * i, (r.width() - 28) * (i ? 0.38 : 0.62), 3), 1.5, 1.5);
    }
}

/// \p sample as the image on the canvas in \p r; with \p glow (its strength), its colors light the black around it
void paintSurround(QPainter &painter, const QRectF &r, const QImage &sample, const QColor &around, qreal glow)
{
    painter.fillRect(r, around);
    const qreal side = qMin(r.height() * 0.62, r.width() * 0.6 * sample.height() / qMax(1, sample.width()));
    const QSizeF size(side * sample.width() / qMax(1, sample.height()), side);
    const QRectF image(r.center() - QPointF(size.width(), size.height()) / 2, size);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (glow > 0) {
        QImage spill = KisLanczos::scaled(sample, 6, 4).convertToFormat(QImage::Format_ARGB32_Premultiplied);
        QImage light(48, 24, QImage::Format_ARGB32_Premultiplied);
        light.fill(Qt::transparent);
        {
            // fading outwards from the image, as light does
            QPainter p(&light);
            p.setRenderHint(QPainter::SmoothPixmapTransform, true);
            p.drawImage(QRectF(light.rect()), spill);
            p.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            QRadialGradient fade(QPointF(0.5, 0.5), 0.5);
            fade.setCoordinateMode(QGradient::ObjectBoundingMode);
            fade.setColorAt(0.3, QColor(0, 0, 0, 255));
            fade.setColorAt(1.0, QColor(0, 0, 0, 0));
            p.fillRect(light.rect(), fade);
        }
        painter.save();
        painter.setOpacity(qMin(1.0, 0.45 * glow));
        painter.drawImage(r.adjusted(-r.width() * 0.05, -r.height() * 0.15, r.width() * 0.05, r.height() * 0.15), light);
        painter.restore();
    }
    painter.drawImage(image, sample);
}

/// What is on the canvas, small; Krita's splash art while there is nothing much on it
QImage canvasPicture(KisMainWindow *window, const QSize &size)
{
    KisViewManager *view = window ? window->viewManager() : nullptr;
    KisImageSP image = view ? view->image() : nullptr;
    QImage picture;
    if (image && image->projection()) picture = image->projection()->createThumbnail(size.width(), size.height(), Qt::KeepAspectRatio);
    if (picture.isNull() || KisStudioPicker::isFlat(picture)) return KisStudioPicker::samplePicture(size);
    // as it lies on white where it is see-through
    QImage whole(picture.size(), QImage::Format_RGB32);
    whole.fill(Qt::white);
    QPainter(&whole).drawImage(0, 0, picture);
    return whole;
}

/**
 * The themes, each a picture in its own colors, the dark ones in rows above the light ones. The theme in
 * use is the one the settings below edit.
 */
class ThemePicker : public QWidget
{
    struct Item {
        QString id;
        QString name;
        KisStudioTheme::Look look;
        bool dark {true};
        int at {0}; ///< its place, row by row
    };

public:
    explicit ThemePicker(QWidget *parent)
        : QWidget(parent)
        , m_ring(this)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    /// Reads the themes again
    void refresh()
    {
        m_themes.clear();
        int place = 0;
        for (const bool dark : {true, false}) {
            Q_FOREACH (const KisStudioTheme::Theme &theme, KisStudioTheme::themes()) {
                if (KisStudioTheme::isDark(theme) != dark) continue;
                m_themes << Item{theme.id, KisStudioTheme::nameOf(theme), KisStudioTheme::look(KisStudioTheme::paramsOf(theme)), dark, place++};
            }
            // the light ones start a row of their own
            if (dark && place % columns) place += columns - place % columns;
        }
        // a scheme of Krita's in use is none of these
        m_current = R::instance()->value(QStringLiteral("[theme] Theme")).toString().startsWith(KisStudioTheme::schemeName())
            ? KisStudioTheme::currentTheme()
            : QString();
        const int rows = m_themes.isEmpty() ? 1 : m_themes.last().at / columns + 1;
        setFixedHeight(rows * smallPicture + (rows - 1) * gap);
        m_ring.set(pictureOf(currentIndex()), true);
        update();
    }

protected:
    static constexpr int columns = 4;
    static constexpr int gap = KisModernStyle::space2;

    int currentIndex() const
    {
        for (int i = 0; i < m_themes.size(); i++) {
            if (m_themes[i].id == m_current) return i;
        }
        return -1;
    }

    QRectF pictureOf(int i) const
    {
        if (i < 0) return QRectF();
        const qreal w = (width() - gap * (columns - 1)) / qreal(columns);
        const int at = m_themes[i].at;
        return QRectF(QRectF((at % columns) * (w + gap), (at / columns) * (smallPicture + gap), w, smallPicture).toRect());
    }

    void resizeEvent(QResizeEvent *) override { m_ring.set(pictureOf(currentIndex()), false); }

    /// The buttons in a hovered picture's corner: delete, and on the one in use, copy
    enum Corner { NoCorner, Delete, Copy };
    QRectF cornerOf(int i, Corner corner) const
    {
        const QRectF picture = pictureOf(i);
        const qreal size = 18;
        const qreal right = picture.right() - KisModernStyle::space1 - size;
        return QRectF(corner == Copy && canDelete() ? right - size - KisModernStyle::hairline : right, picture.top() + KisModernStyle::space1, size, size);
    }

    bool canDelete() const { return m_themes.size() > 1; }
    bool has(int i, Corner corner) const { return i >= 0 && (corner == Delete ? canDelete() : m_themes[i].id == m_current); }

    Corner cornerAt(int i, const QPoint &pos) const
    {
        for (const Corner corner : {Delete, Copy}) {
            if (has(i, corner) && cornerOf(i, corner).contains(pos)) return corner;
        }
        return NoCorner;
    }

    int at(const QPoint &pos) const
    {
        for (int i = 0; i < m_themes.size(); i++) {
            if (pictureOf(i).contains(pos)) return i;
        }
        return -1;
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        for (int i = 0; i < m_themes.size(); i++) {
            const QRectF picture = pictureOf(i);
            painter.save();
            painter.setClipPath(KisModernStyle::squircle(picture, KisModernStyle::tileRadius));
            paintScheme(painter, picture, m_themes[i].look);
            painter.restore();
            outlinePicture(painter, this, picture, i == m_hovered);
        }
        m_ring.paint(painter);
        // fingers can't hover: the one in use has its buttons then
        const int with = KisTouchMode::isActive() ? currentIndex() : m_hovered;
        for (const Corner corner : {Delete, Copy}) {
            if (!has(with, corner)) continue;
            const QRectF box = cornerOf(with, corner);
            QColor back = m_themes[with].look.window;
            back.setAlphaF(0.85);
            painter.setPen(Qt::NoPen);
            painter.setBrush(back);
            painter.drawPath(KisModernStyle::squircle(box, KisModernStyle::cornerRadius));
            QColor mark = m_themes[with].look.text;
            mark.setAlphaF(corner == m_overCorner ? 1.0 : 0.6);
            painter.setPen(QPen(mark, 1.5, Qt::SolidLine, Qt::RoundCap));
            const QPointF c = box.center();
            const qreal reach = corner == Delete ? 3.2 : 4.2;
            if (corner == Delete) {
                painter.drawLine(c - QPointF(reach, reach), c + QPointF(reach, reach));
                painter.drawLine(c + QPointF(-reach, reach), c + QPointF(reach, -reach));
            } else {
                painter.drawLine(c - QPointF(reach, 0), c + QPointF(reach, 0));
                painter.drawLine(c - QPointF(0, reach), c + QPointF(0, reach));
            }
        }
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            auto *help = static_cast<QHelpEvent *>(event);
            const int i = at(help->pos());
            const Corner corner = cornerAt(i, help->pos());
            if (i < 0) QToolTip::hideText();
            else QToolTip::showText(help->globalPos(),
                                    corner == Delete ? i18nc("@info:tooltip a theme's corner button", "Delete")
                                        : corner == Copy ? i18nc("@info:tooltip a theme's corner button", "Copy")
                                                         : m_themes[i].name,
                                    this, (corner == NoCorner ? pictureOf(i) : cornerOf(i, corner)).toAlignedRect());
            return true;
        }
        return QWidget::event(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int hovered = at(event->pos());
        const Corner corner = cornerAt(hovered, event->pos());
        if (hovered == m_hovered && corner == m_overCorner) return;
        m_hovered = hovered;
        m_overCorner = corner;
        update();
    }

    void leaveEvent(QEvent *) override
    {
        m_hovered = -1;
        m_overCorner = NoCorner;
        update();
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        const int i = at(event->pos());
        if (event->button() != Qt::LeftButton || i < 0) return;
        switch (cornerAt(i, event->pos())) {
        case Delete: {
            const QString id = m_themes[i].id;
            m_hovered = -1;
            m_overCorner = NoCorner;
            KisStudioTheme::remove(id);
            break;
        }
        case Copy: KisStudioTheme::add(); break;
        case NoCorner: choose(i); break;
        }
    }

    /// Right-click resets: a theme to how it ships; between the themes, it brings deleted ones back
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        const int i = at(mapFromGlobal(event->globalPos()));
        if (i >= 0) {
            const QString id = m_themes[i].id;
            if (KisStudioTheme::isChanged(id)) KisStudioTheme::reset(id);
        } else if (KisStudioTheme::anyDeleted()) {
            KisStudioTheme::restoreDeleted();
        }
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (m_themes.isEmpty()) return QWidget::keyPressEvent(event);
        const int now = qMax(0, currentIndex());
        auto nearest = [this, now](int by) {
            int best = now;
            for (int i = 0; i < m_themes.size(); i++) {
                if (qAbs(m_themes[i].at - m_themes[now].at - by) < qAbs(m_themes[best].at - m_themes[now].at - by)) best = i;
            }
            return best;
        };
        switch (event->key()) {
        case Qt::Key_Left: choose(qMax(0, now - 1)); break;
        case Qt::Key_Right: choose(qMin(int(m_themes.size()) - 1, now + 1)); break;
        case Qt::Key_Up: choose(nearest(-columns)); break;
        case Qt::Key_Down: choose(nearest(columns)); break;
        default: QWidget::keyPressEvent(event); return;
        }
    }

    void choose(int i)
    {
        if (m_themes[i].id != m_current) KisStudioTheme::pick(m_themes[i].id);
    }

private:
    QVector<Item> m_themes;
    QString m_current;
    int m_hovered {-1};
    Corner m_overCorner {NoCorner};
    PickRing m_ring;
};

/// The cursor at the end of a stroke, as it is over the canvas
void paintCursorOnStroke(QPainter &painter, const QRectF &r, int outline, int pointer, const QColor &outlineColor, const QPalette &palette)
{
    const QColor text = palette.color(QPalette::WindowText);
    QColor ground = text;
    ground.setAlphaF(0.05);
    painter.fillRect(r, ground);
    const QPointF at(r.left() + r.width() * 0.64, r.center().y());
    QVector<QPointF> points;
    QVector<qreal> widths;
    for (int i = 0; i <= 30; i++) {
        const qreal t = i / 30.0;
        points << QPointF(r.left() + 12 + (at.x() - r.left() - 12) * t, at.y() + std::sin(t * M_PI * 2) * 7 * (1 - t));
        widths << 1.5 + 7 * std::sin(t * M_PI_2);
    }
    QColor stroke = text;
    stroke.setAlphaF(0.4);
    painter.fillPath(KisStudioPenPreview::ribbon(points, widths), stroke);
    if (outline != OUTLINE_NONE) {
        painter.save();
        painter.translate(at - QPointF(17, 17));
        painter.scale(1.7, 1.7);
        paintChoice(painter, true, outline, outlineColor, 0.8);
        painter.restore();
    }
    painter.save();
    painter.translate(at - (pointer == CURSOR_STYLE_POINTER ? QPointF(6, 3) : pointer == CURSOR_STYLE_TOOLICON ? QPointF(5, 15) : QPointF(10, 10)));
    paintChoice(painter, false, pointer, palette.color(QPalette::Window), 3.5);
    paintChoice(painter, false, pointer, text, 1.5);
    painter.restore();
}

/// Rows of the brush list, with what each brush is shown as
void paintBrushRows(QPainter &painter, const QRectF &r, bool stroke, bool picture, bool name, const QPalette &palette)
{
    const QColor text = palette.color(QPalette::WindowText);
    auto shade = [&text](qreal alpha) {
        QColor color = text;
        color.setAlphaF(alpha);
        return color;
    };
    painter.fillRect(r, shade(0.05));
    painter.setPen(Qt::NoPen);
    auto dab = [&](const QRectF &box, int i) {
        painter.setBrush(shade(0.12));
        painter.drawPath(KisModernStyle::squircle(box, 4));
        painter.setBrush(shade(0.75));
        const qreal size = box.width() * (0.28 + 0.12 * (i % 3));
        painter.drawEllipse(box.center(), size / 2, size / (i % 2 ? 2.0 : 2.8));
    };
    if (!stroke) {
        const qreal side = 18, gap = 5;
        const qreal left = r.center().x() - (3 * side + 2 * gap) / 2, top = r.center().y() - side - gap / 2;
        for (int i = 0; i < 6; i++) dab(QRectF(left + (i % 3) * (side + gap), top + (i / 3) * (side + gap), side, side), i);
        return;
    }
    for (int i = 0; i < 2; i++) {
        QRectF row(r.left() + 10, r.top() + 8 + i * 22, r.width() - 20, 20);
        if (picture) {
            dab(QRectF(row.left(), row.top() + 1, 18, 18), i + 1);
            row.setLeft(row.left() + 23);
        }
        painter.setBrush(shade(0.7));
        painter.drawPath(sampleStroke(QRectF(row.left(), row.center().y() - 3 + (name ? 3 : 0), row.width(), 6), i ? 8 : 5));
        if (name) {
            painter.setBrush(shade(0.45));
            painter.drawRoundedRect(QRectF(row.left(), row.top() + 1, row.width() * (i ? 0.4 : 0.55), 3), 1.5, 1.5);
        }
    }
}

/// A piece of the interface as large as \p scale makes it
void paintInterface(QPainter &painter, const QRectF &r, qreal scale, const QPalette &palette, const QFont &font)
{
    const QColor text = palette.color(QPalette::WindowText);
    auto shade = [&text](qreal alpha) {
        QColor color = text;
        color.setAlphaF(alpha);
        return color;
    };
    painter.fillRect(r, shade(0.05));
    const qreal unit = 24 * scale;
    QRectF box(r.left() + 14, r.center().y() - 3 - unit / 2, unit, unit);
    painter.setPen(Qt::NoPen);
    const char *const icons[] = {"studio_find", "studio_add"};
    for (int i = 0; i < 2; i++) {
        painter.fillPath(KisModernStyle::squircle(box, KisModernStyle::cornerRadius * scale), shade(i ? 0.07 : 0.16));
        const qreal icon = 14 * scale;
        KisIconUtils::loadIcon(QLatin1String(icons[i])).paint(&painter, QRectF(box.center() - QPointF(icon, icon) / 2, QSizeF(icon, icon)).toRect());
        box.translate(unit + 5 * scale, 0);
    }
    box.setWidth(84 * scale);
    painter.fillPath(KisModernStyle::squircle(box, KisModernStyle::cornerRadius * scale), shade(0.07));
    painter.save();
    painter.setClipPath(KisModernStyle::squircle(box, KisModernStyle::cornerRadius * scale), Qt::IntersectClip);
    painter.fillRect(QRectF(box.left(), box.top(), box.width() * 0.6, box.height()), shade(0.12));
    painter.restore();
    QFont scaled = font;
    scaled.setPixelSize(qMax(6, qRound(12 * scale)));
    painter.setFont(scaled);
    painter.setPen(text);
    painter.drawText(box.adjusted(8 * scale, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, i18nc("a brush's, in an example", "Size"));
}

/// One command of a list: its icon and name across the card's width, lit under the pointer
class CommandRow : public QAbstractButton
{
public:
    CommandRow(const QIcon &icon, const QString &text, std::function<void()> run, QWidget *parent)
        : QAbstractButton(parent)
    {
        setIcon(icon);
        setText(text);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::NoFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(this, &QAbstractButton::clicked, this, [run]() { run(); });
    }

    QSize sizeHint() const override
    {
        return QSize(fontMetrics().horizontalAdvance(text()) + 16 + 3 * KisModernStyle::space2, fontMetrics().height() + 2 * KisModernStyle::space2);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QColor ink = palette().color(QPalette::WindowText);
        if (underMouse()) {
            QColor fill = ink;
            fill.setAlphaF(isDown() ? 0.12 : 0.07);
            painter.fillPath(KisModernStyle::squircle(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), KisModernStyle::tileRadius), fill);
        }
        const QRect mark(KisModernStyle::space2, (height() - 16) / 2, 16, 16);
        if (!icon().isNull()) icon().paint(&painter, mark);
        painter.setPen(ink);
        painter.drawText(QRect(mark.right() + 1 + KisModernStyle::space2, 0, width(), height()), Qt::AlignLeft | Qt::AlignVCenter, text());
    }
};

QVector<CardDef> makeCards()
{
    QVector<CardDef> cards;
    auto add = [&cards](const QString &section, const QString &id, const QString &title, const QStringList &settings, const QString &aliases,
                        std::function<void(Builder &)> build) {
        cards << CardDef{QStringLiteral("%1.%2").arg(section, id), section, title, settings, aliases, build, QString()};
    };
    /// A card that is a single switch, using its setting's tooltip
    auto addToggle = [&cards](const QString &section, const QString &id, const QString &title, const QString &setting, const QString &aliases) {
        cards << CardDef{QStringLiteral("%1.%2").arg(section, id), section, title, {setting}, aliases, std::function<void(Builder &)>(), setting};
    };

    // ---- Appearance
    add(QStringLiteral("appearance"), QStringLiteral("theme"), i18nc("settings card", "Theme"),
        {QStringLiteral("[theme] Theme"), QStringLiteral("[StudioTheme] Lightness"), QStringLiteral("[StudioTheme] Tint"),
         QStringLiteral("[StudioTheme] TintAmount"), QStringLiteral("[StudioTheme] UseAccent"), QStringLiteral("[StudioTheme] Accent")},
        QStringLiteral("dark light colors color scheme palette accent tint contrast lightness"), [](Builder &b) {
            auto *picker = new ThemePicker(b.card);
            b.follow([picker]() { picker->refresh(); });
            b.picture(picker);
            // what the theme in use is made of
            auto *colors = new QWidget(b.card);
            auto *line = new QHBoxLayout(colors);
            line->setContentsMargins(0, KisModernStyle::space1, 0, 0);
            line->setSpacing(KisModernStyle::space2);
            PictureField *field = themeColorField(colors);
            PictureField *lightness = themeLightness(colors);
            line->addWidget(field, 1);
            line->addWidget(lightness);
            b.follow([field, lightness]() {
                field->refresh();
                lightness->refresh();
            });
            b.picture(colors);
        });
    cards.last().bare = true;
    add(QStringLiteral("appearance"), QStringLiteral("glass"), i18nc("settings card", "Glass"),
        {QStringLiteral("StudioGlass"), QStringLiteral("StudioGlassBlur"), QStringLiteral("StudioGlassOpacity"), QStringLiteral("StudioGlassRimLight"),
         QStringLiteral("StudioGlassVibrancy"), QStringLiteral("StudioGlassGrain")},
        QStringLiteral("transparency blur frosted opacity tint refraction see-through panels edge bends the canvas vibrancy saturation "
                       "vivid colorful grain noise texture"), [](Builder &b) {
            PictureField *field = glassField(canvasPicture(b.window, QSize(480, 480)), b.card);
            b.follow([field]() { field->refresh(); });
            b.picture(field);
            const auto on = b.isOn(QStringLiteral("StudioGlass"));
            b.more();
            b.showWhen(b.number(QStringLiteral("StudioGlassRimLight"), {i18nc("glass", "Rim light"), 100, 0, QStringLiteral("%")}), on);
            b.showWhen(b.number(QStringLiteral("StudioGlassVibrancy"), {i18nc("glass: how vivid the colors behind look", "Vibrancy"), 100, 0, QStringLiteral("%")}), on);
            b.showWhen(b.number(QStringLiteral("StudioGlassGrain"), {i18nc("glass: the frost's grain", "Grain"), 100, 0, QStringLiteral("%")}), on);
        });
    add(QStringLiteral("appearance"), QStringLiteral("surround"), i18nc("settings card", "Around the image"),
        {QStringLiteral("canvasBorderColor"), QStringLiteral("StudioSurroundGlow"), QStringLiteral("StudioSurroundGlowBase")},
        QStringLiteral("canvas border background color ambient glow strength light"), [](Builder &b) {
            const QImage sample = canvasPicture(b.window, QSize(240, 160));
            PickTiles::Tile glow;
            glow.name = i18nc("around the image", "Glow");
            glow.paint = [sample](QPainter &p, const QRectF &r) {
                paintSurround(p, r, sample, Qt::black, R::instance()->value(QStringLiteral("StudioSurroundGlow")).toDouble());
            };
            glow.value = QStringLiteral("StudioSurroundGlow");
            glow.scale = 100;
            glow.suffix = QStringLiteral("%");
            PickTiles::Tile plain;
            plain.name = i18nc("around the image", "Color");
            plain.paint = [sample](QPainter &p, const QRectF &r) {
                paintSurround(p, r, sample, R::instance()->value(QStringLiteral("StudioSurroundColor")).value<QColor>(), 0);
            };
            auto *picker = new PickTiles({glow, plain}, largePicture, b.card);
            // Black means Glow (see KisStudioGlass::ambientSurround)
            auto current = []() { return R::instance()->value(QStringLiteral("canvasBorderColor")).value<QColor>() == QColor(Qt::black) ? 0 : 1; };
            picker->picked = [](int i) {
                const QColor now = R::instance()->value(QStringLiteral("canvasBorderColor")).value<QColor>();
                if (i == 0 && now != QColor(Qt::black)) {
                    // kept for going back, also when it was chosen before the color was kept apart
                    R::instance()->setValues({{QStringLiteral("StudioSurroundColor"), now}, {QStringLiteral("canvasBorderColor"), QColor(Qt::black)}});
                } else if (i == 1 && now == QColor(Qt::black)) {
                    R::instance()->setValue(QStringLiteral("canvasBorderColor"), R::instance()->value(QStringLiteral("StudioSurroundColor")).value<QColor>());
                }
            };
            // the color, chosen on its picture: choosing one also picks it
            auto *chip = new KisStudioColorField(b.card);
            QObject::connect(chip, &KisStudioColorField::colorChanged, b.card, [](const QColor &c) {
                // black itself would mean Glow
                R::instance()->setValue(QStringLiteral("canvasBorderColor"), c == QColor(Qt::black) ? QColor(1, 1, 1) : c);
            });
            picker->setCorner(1, chip);
            b.follow([picker, current, chip]() {
                picker->setCurrent(current());
                chip->setColor(R::instance()->value(QStringLiteral("StudioSurroundColor")).value<QColor>());
            });
            b.picture(picker);
            b.more();
            b.showWhen(b.color(QStringLiteral("StudioSurroundGlowBase"), false, i18nc("around the image: the color the glow lights", "Background")),
                       [current]() { return current() == 0; });
        });
    add(QStringLiteral("appearance"), QStringLiteral("font"), i18nc("settings card", "Interface"),
        {QStringLiteral("kritadisplayrc StudioInterfaceSize"), QStringLiteral("use_custom_system_font"), QStringLiteral("custom_system_font"), QStringLiteral("custom_font_size"),
         QStringLiteral("StudioTooltips"), QStringLiteral("StudioTooltipDelay"), QStringLiteral("StudioKeyLabels")},
        QStringLiteral("tooltips hints hover help popups bubbles delay wait slow fast keys shortcuts labels badges numbers corner text size typeface font interface size scale density bigger smaller zoom ui chrome buttons"), [](Builder &b) {
            PickTiles::Tile size;
            size.name = i18nc("@info:tooltip", "Interface size");
            size.value = QStringLiteral("kritadisplayrc StudioInterfaceSize");
            size.suffix = QStringLiteral("%");
            size.step = 5;
            size.onRelease = true;
            auto shown = std::make_shared<QPointer<PickTiles>>();
            size.paint = [shown](QPainter &p, const QRectF &r) {
                if (PickTiles *tiles = *shown) paintInterface(p, r, tiles->shownValue(0) / 100, tiles->palette(), tiles->font());
            };
            auto *tiles = new PickTiles({size}, smallPicture, b.card);
            *shown = tiles;
            b.follow([tiles]() { tiles->update(); });
            b.picture(tiles);
            b.toggle(QStringLiteral("StudioTooltips"));
            b.toggle(QStringLiteral("StudioKeyLabels"), i18nc("setting: a button's key written in its corner", "Keys on buttons"));
            b.more();
            b.toggle(QStringLiteral("use_custom_system_font"));
            auto *family = new QFontComboBox(b.card);
            family->setMaximumWidth(controlWidth + 30);
            b.follow([family]() {
                QString name = R::instance()->value(QStringLiteral("custom_system_font")).toString();
                if (name.isEmpty()) name = qApp->font().family();
                const QSignalBlocker blocker(family);
                family->setCurrentFont(QFont(name));
            });
            QObject::connect(family, &QFontComboBox::currentFontChanged, b.card,
                             [](const QFont &font) { R::instance()->setValue(QStringLiteral("custom_system_font"), font.family()); });
            QWidget *familyRow = b.row(i18nc("interface font", "Font"), family, QStringLiteral("custom_system_font"));
            Number sizeLook(i18nc("interface font", "Size"), 1, 0, i18nc("font size unit", " pt"));
            // 6 and below means the system size (see KisUiFont)
            sizeLook.low = 7;
            sizeLook.high = 24;
            // Each change relayouts the whole window
            sizeLook.onRelease = true;
            QWidget *fontSize = b.number(QStringLiteral("custom_font_size"), sizeLook);
            b.showWhen(familyRow, b.isOn(QStringLiteral("use_custom_system_font")));
            b.showWhen(fontSize, b.isOn(QStringLiteral("use_custom_system_font")));
            Number delay(i18nc("tooltips: how long the pointer rests before one shows", "Tooltip delay"), 1, 0, i18nc("milliseconds", " ms"), 50);
            b.showWhen(b.number(QStringLiteral("StudioTooltipDelay"), delay), b.isOn(QStringLiteral("StudioTooltips")));
        });
    add(QStringLiteral("appearance"), QStringLiteral("brushes"), i18nc("settings card", "Brushes"),
        {QStringLiteral("PresetStrokeThumbnails"), QStringLiteral("PresetStrokePictures"), QStringLiteral("PresetStrokeNames")},
        QStringLiteral("brush thumbnails strokes presets show pictures icons names labels minimal"), [](Builder &b) {
            struct Shown {
                QString name;
                bool stroke, picture, name_;
            };
            const QVector<Shown> ways {{i18nc("how brushes are shown", "Pictures"), false, true, true},
                                       {i18nc("how brushes are shown", "Strokes"), true, false, false},
                                       {i18nc("how brushes are shown", "Strokes and names"), true, false, true},
                                       {i18nc("how brushes are shown", "Strokes, pictures and names"), true, true, true}};
            const QString ids[] = {QStringLiteral("PresetStrokeThumbnails"), QStringLiteral("PresetStrokePictures"), QStringLiteral("PresetStrokeNames")};
            const QString strokes = ids[0], pictures = ids[1], names = ids[2];
            QVector<PickTiles::Tile> looks;
            for (const Shown &way : ways) {
                PickTiles::Tile tile;
                tile.name = way.name;
                QPointer<QWidget> card = b.card;
                tile.paint = [way, card](QPainter &p, const QRectF &r) {
                    if (card) paintBrushRows(p, r, way.stroke, way.picture, way.name_, card->palette());
                };
                looks << tile;
            }
            auto *tiles = new PickTiles(looks, smallPicture, b.card);
            tiles->picked = [ways, strokes, pictures, names](int i) {
                if (!ways[i].stroke) R::instance()->setValue(strokes, false);
                else R::instance()->setValues({{strokes, true}, {pictures, ways[i].picture}, {names, ways[i].name_}});
            };
            b.follow([tiles, ways, strokes, pictures, names]() {
                auto on = [](const QString &id) { return R::instance()->value(id).toBool(); };
                int now = on(strokes) ? -1 : 0;
                for (int i = 1; i < ways.size() && now < 0; i++) {
                    if (ways[i].picture == on(pictures) && ways[i].name_ == on(names)) now = i;
                }
                tiles->setCurrent(now);
            });
            b.picture(tiles);
        });

    // ---- Canvas
    add(QStringLiteral("canvas"), QStringLiteral("cursor"), i18nc("settings card", "Cursor"),
        {QStringLiteral("newCursorStyle"), QStringLiteral("newOutlineStyle"), QStringLiteral("ShowOutlineWhilePainting"), QStringLiteral("cursorMaincColor"),
         QStringLiteral("separateEraserCursor"), QStringLiteral("eraserCursorStyle"), QStringLiteral("eraserOutlineStyle"),
         QStringLiteral("ShowEraserOutlineWhilePainting"), QStringLiteral("eraserCursorMaincColor"), QStringLiteral("colorSamplerPreviewStyle"),
         QStringLiteral("colorSamplerPreviewCircleDiameter"), QStringLiteral("colorSamplerPreviewCircleExtraCirclesEnabled"),
         QStringLiteral("colorSamplerZoomPreviewEnabled"), QStringLiteral("colorSamplerZoomPreviewScale")},
        QStringLiteral("brush cursor pointer outline crosshair color while painting eraser cursor color sampler eyedropper picker preview ring size "
                       "magnifier magnification show the old color too"),
        [](Builder &b) {
            const QString outlineId = QStringLiteral("newOutlineStyle"), pointerId = QStringLiteral("newCursorStyle"), colorId = QStringLiteral("cursorMaincColor");
            auto now = [](const QString &id) { return R::instance()->value(id).toInt(); };
            for (const QString &id : {outlineId, pointerId}) {
                const Setting *s = R::instance()->setting(id);
                if (!s) continue;
                const bool outlines = id == outlineId;
                QVector<PickTiles::Tile> looks;
                QVector<int> values;
                QPointer<QWidget> card = b.card;
                Q_FOREACH (const R::Choice &c, R::instance()->choices(*s)) {
                    const int value = c.value.toInt();
                    if (value != now(id) && isRareChoice(id, value)) continue;
                    PickTiles::Tile tile;
                    tile.name = i18nc("@info:tooltip a cursor's part: which one it is", "%1: %2",
                                      outlines ? i18nc("brush cursor", "Outline") : i18nc("brush cursor", "Pointer"), c.text);
                    tile.paint = [value, outlines, card, now, outlineId, pointerId, colorId](QPainter &p, const QRectF &r) {
                        if (card) paintCursorOnStroke(p, r, outlines ? value : now(outlineId), outlines ? now(pointerId) : value,
                                                      R::instance()->value(colorId).value<QColor>(), card->palette());
                    };
                    looks << tile;
                    values << value;
                }
                auto *tiles = new PickTiles(looks, smallPicture, b.card);
                tiles->picked = [id, values](int i) { R::instance()->setValue(id, values[i]); };
                b.follow([tiles, id, values, now]() { tiles->setCurrent(values.indexOf(now(id))); });
                b.picture(tiles);
            }
            b.toggle(QStringLiteral("ShowOutlineWhilePainting"));

            b.more();
            b.color(QStringLiteral("cursorMaincColor"));
            b.part(i18nc("cursors", "Eraser"));
            b.toggle(QStringLiteral("separateEraserCursor"), i18nc("eraser cursor", "Its own cursor"));
            const auto on = b.isOn(QStringLiteral("separateEraserCursor"));
            b.showWhen(b.choice(QStringLiteral("eraserOutlineStyle"), i18nc("brush cursor", "Outline")), on);
            b.showWhen(b.choice(QStringLiteral("eraserCursorStyle"), i18nc("brush cursor", "Pointer")), on);
            b.showWhen(b.toggle(QStringLiteral("ShowEraserOutlineWhilePainting"), i18nc("setting", "Outline while painting")), on);
            b.showWhen(b.color(QStringLiteral("eraserCursorMaincColor"), false, i18nc("setting", "Outline color")), on);
            auto *eraserPreview = new CursorPreview(b.card, true);
            b.picture(eraserPreview);
            b.showWhen(eraserPreview, on);

            b.part(i18nc("cursors", "Color sampler"));
            b.choice(QStringLiteral("colorSamplerPreviewStyle"), i18nc("color sampler", "Preview"));
            auto ring = []() { return R::instance()->value(QStringLiteral("colorSamplerPreviewStyle")).toInt() == 1; };
            Number ringSize(i18nc("color sampler", "Ring size"), 1, 0, i18nc("unit", " px"));
            ringSize.low = 60;
            ringSize.high = 400;
            b.showWhen(b.number(QStringLiteral("colorSamplerPreviewCircleDiameter"), ringSize), ring);
            b.showWhen(b.toggle(QStringLiteral("colorSamplerPreviewCircleExtraCirclesEnabled"), i18nc("color sampler", "Show the old color too")), ring);
            b.showWhen(b.toggle(QStringLiteral("colorSamplerZoomPreviewEnabled"), i18nc("color sampler", "Magnifier")), ring);
            auto magnified = [ring]() { return ring() && R::instance()->value(QStringLiteral("colorSamplerZoomPreviewEnabled")).toBool(); };
            Number magnification(i18nc("color sampler", "Magnification"), 1, 0, QStringLiteral("x"));
            magnification.low = 2;
            magnification.high = 30;
            b.showWhen(b.number(QStringLiteral("colorSamplerZoomPreviewScale"), magnification), magnified);
        });
    add(QStringLiteral("canvas"), QStringLiteral("checkerboard"), i18nc("settings card", "Checkerboard"),
        {QStringLiteral("checkerscolor"), QStringLiteral("checkerscolor2"), QStringLiteral("checksize")},
        QStringLiteral("transparency checkers background transparent squares other squares size"), [](Builder &b) {
            b.color(QStringLiteral("checkerscolor"), false, i18nc("checkerboard", "Squares"));
            b.color(QStringLiteral("checkerscolor2"), false, i18nc("checkerboard", "Other squares"));
            Number size(i18nc("checkerboard", "Size"), 1, 0, i18nc("unit", " px"));
            size.low = 4;
            size.high = 128;
            size.byRatio = true;
            b.number(QStringLiteral("checksize"), size);
            b.picture(new LookSwatch(b.card, {QStringLiteral("checkerscolor"), QStringLiteral("checkerscolor2"), QStringLiteral("checksize")},
                                               [](QPainter &painter, const QRectF &box, const QColor &) {
                                                   R *r = R::instance();
                                                   const QColor one = r->value(QStringLiteral("checkerscolor")).value<QColor>();
                                                   const QColor two = r->value(QStringLiteral("checkerscolor2")).value<QColor>();
                                                   const int size = qMax(2, r->value(QStringLiteral("checksize")).toInt());
                                                   painter.fillRect(box, one);
                                                   for (int y = 0; y * size < box.bottom(); y++) {
                                                       for (int x = 0; x * size < box.right(); x++) {
                                                           if ((x + y) % 2) painter.fillRect(QRectF(x * size, y * size, size, size), two);
                                                       }
                                                   }
                                               }));
        });
    add(QStringLiteral("canvas"), QStringLiteral("pixelgrid"), i18nc("settings card", "Pixel grid"),
        {QStringLiteral("pixelGridColor"), QStringLiteral("pixelGridDrawingThreshold")}, QStringLiteral("grid pixels zoom color shown from zoom"), [](Builder &b) {
            b.color(QStringLiteral("pixelGridColor"), false, i18nc("pixel grid", "Color"));
            // below 100% there are no pixels to outline; past 3200% each pixel is already a big square
            Number from(i18nc("pixel grid", "Shown from zoom"), 100, 0, QStringLiteral("%"), 100);
            from.low = 100;
            from.high = 3200;
            from.byRatio = true;
            b.number(QStringLiteral("pixelGridDrawingThreshold"), from);
            b.picture(new LookSwatch(b.card, {QStringLiteral("pixelGridColor"), QStringLiteral("pixelGridDrawingThreshold")},
                                               [](QPainter &painter, const QRectF &box, const QColor &) {
                // a few pixels of a painting at the zoom the grid starts showing, eased so 100% still reads as pixels
                const qreal from = R::instance()->value(QStringLiteral("pixelGridDrawingThreshold")).toDouble();
                const qreal cell = qRound(qBound(4.0, 4 * std::pow(qMax(1.0, from), 0.6), 40.0));
                painter.setRenderHint(QPainter::Antialiasing, false);
                for (int y = 0; y * cell < box.bottom(); y++) {
                    for (int x = 0; x * cell < box.right(); x++) {
                        const qreal t = x * cell / qMax(1.0, box.width());
                        painter.fillRect(QRectF(x * cell, y * cell, cell, cell),
                                         QColor::fromHsvF(std::fmod(0.58 + 0.5 * t, 1.0), 0.45 + 0.04 * ((x * 7 + y * 3) % 5), 0.5 + 0.06 * ((x + y * 5) % 4)));
                    }
                }
                painter.setPen(QPen(R::instance()->value(QStringLiteral("pixelGridColor")).value<QColor>(), 1));
                for (qreal x = cell; x < box.right(); x += cell) painter.drawLine(QPointF(x, 0), QPointF(x, box.bottom()));
                for (qreal y = cell; y < box.bottom(); y += cell) painter.drawLine(QPointF(0, y), QPointF(box.right(), y));
            }));
        });
    add(QStringLiteral("canvas"), QStringLiteral("selection"), i18nc("settings card", "Selection"),
        {QStringLiteral("selectionOutlineOpacity"), QStringLiteral("StudioSelectionSoft"), QStringLiteral("selectionOverlayMaskColor"), QStringLiteral("selectionActionBar")},
        QStringLiteral("marching ants outline mask overlay color actions bar popup buttons floating toolbar"), [](Builder &b) {
            b.number(QStringLiteral("selectionOutlineOpacity"), {i18nc("selection", "Outline"), 100, 0, QStringLiteral("%")});
            b.toggle(QStringLiteral("StudioSelectionSoft"), i18nc("selection", "Soft edge"));
            b.picture(new LookSwatch(b.card, {QStringLiteral("selectionOutlineOpacity"), QStringLiteral("StudioSelectionSoft")},
                                               [](QPainter &painter, const QRectF &box, const QColor &ink) {
                QColor image = ink;
                image.setAlphaF(0.06);
                painter.fillRect(box, image);
                const QRectF area = box.adjusted(box.width() * 0.2, 9, -box.width() * 0.2, -9);
                const QPainterPath edge = KisModernStyle::squircle(area, KisModernStyle::tileRadius);
                const qreal opacity = R::instance()->value(QStringLiteral("selectionOutlineOpacity")).toDouble();
                if (R::instance()->value(QStringLiteral("StudioSelectionSoft")).toBool()) {
                    // as on the canvas: a still white edge with a shadow fading outside it
                    QPainterPath outside;
                    outside.setFillRule(Qt::OddEvenFill);
                    outside.addRect(box);
                    outside.addPath(edge);
                    painter.save();
                    painter.setClipPath(outside, Qt::IntersectClip);
                    painter.setOpacity(opacity);
                    const qreal widths[] = {20, 13, 8, 4.5};
                    for (const qreal width : widths) {
                        painter.setPen(QPen(QColor(0, 0, 0, 22), width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                        painter.drawPath(edge);
                    }
                    painter.restore();
                    painter.setPen(QPen(QColor(255, 255, 255, qRound(235 * opacity)), 1.25));
                    painter.drawPath(edge);
                    return;
                }
                QPen white(QColor(255, 255, 255, qRound(255 * opacity)), 1);
                QPen black(QColor(0, 0, 0, qRound(255 * opacity)), 1, Qt::CustomDashLine);
                black.setDashPattern({4, 4});
                painter.setPen(white);
                painter.drawPath(edge);
                painter.setPen(black);
                painter.drawPath(edge);
            }));
            b.color(QStringLiteral("selectionOverlayMaskColor"), true, i18nc("selection", "Mask color"));
            b.toggle(QStringLiteral("selectionActionBar"), i18nc("selection", "Actions bar"));
        });
    add(QStringLiteral("canvas"), QStringLiteral("zoom"), i18nc("settings card", "Zoom"),
        {QStringLiteral("zoomSteps"), QStringLiteral("OpenGLFilterMode")},
        QStringLiteral("zooming steps per doubling percent scaling filtering smooth pixel art nearest"), [](Builder &b) {
            b.choice(QStringLiteral("OpenGLFilterMode"), i18nc("zoom", "Zoomed image"));
            Number steps(i18nc("zoom", "Steps"));
            steps.high = 8;
            b.number(QStringLiteral("zoomSteps"), steps);
        });
    addToggle(QStringLiteral("canvas"), QStringLiteral("messages"), i18nc("settings card", "Messages on the canvas"),
              QStringLiteral("showOnCanvasMessages"), QStringLiteral("notifications floating messages popups"));
    // ---- Pen
    add(QStringLiteral("pen"), QStringLiteral("pressure"), i18nc("settings card", "Pressure"), {QStringLiteral("tabletPressureCurve")},
        QStringLiteral("pressure curve tablet stylus sensitivity"), [](Builder &b) {
            b.picture(KisStudioPenPreview::pressurePresets(b.card));
            auto *curve = new KisCurveWidget(b.card);
            curve->setMinimumHeight(150);
            curve->setMaximumSize(QWIDGETSIZE_MAX, 190);
            curve->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            b.follow([curve]() {
                const QString value = R::instance()->value(QStringLiteral("tabletPressureCurve")).toString();
                if (curve->curve().toString() == value) return;
                const QSignalBlocker blocker(curve);
                curve->setCurve(KisCubicCurve(value));
            });
            QObject::connect(curve, &KisCurveWidget::curveChanged, b.card,
                             [](const KisCubicCurve &c) { R::instance()->setValue(QStringLiteral("tabletPressureCurve"), c.toString()); });
            b.picture(curve);
            b.picture(KisStudioPenPreview::pressureStroke(b.card));
        });
    add(QStringLiteral("pen"), QStringLiteral("tablet"), i18nc("settings card", "Tablet"),
        {QStringLiteral("kritadisplayrc useWin8PointerInput"), QStringLiteral("useRightMiddleTabletButtonWorkaround"), QStringLiteral("tiltDirectionOffset"),
         QStringLiteral("kritadisplayrc wintabResolutionMode"), QStringLiteral("kritadisplayrc wintabCustomResolutionX"),
         QStringLiteral("kritadisplayrc wintabCustomResolutionY"), QStringLiteral("kritadisplayrc wintabCustomResolutionWidth"),
         QStringLiteral("kritadisplayrc wintabCustomResolutionHeight")},
        QStringLiteral("wintab windows ink pointer api driver tester test pen pad scribble buttons tilt angle direction offset area mapping screen resolution monitor"), [](Builder &b) {
            if (R::instance()->setting(QStringLiteral("kritadisplayrc useWin8PointerInput"))) {
                b.toggle(QStringLiteral("kritadisplayrc useWin8PointerInput"));
            }
            b.toggle(QStringLiteral("useRightMiddleTabletButtonWorkaround"));
            // Stored clockwise, shown counterclockwise like other angles
            b.number(QStringLiteral("tiltDirectionOffset"), {i18nc("tilt", "Tilt offset"), -1, 0, QStringLiteral("°")});
#ifdef Q_OS_WIN
            const auto wintab = []() { return !R::instance()->value(QStringLiteral("kritadisplayrc useWin8PointerInput")).toBool(); };
            b.showWhen(b.choice(QStringLiteral("kritadisplayrc wintabResolutionMode")), wintab);
            const auto custom = [wintab]() {
                return wintab() && R::instance()->value(QStringLiteral("kritadisplayrc wintabResolutionMode")).toString() == QLatin1String("custom");
            };
            Q_FOREACH (const QString &edge, QStringList({QStringLiteral("X"), QStringLiteral("Y"), QStringLiteral("Width"), QStringLiteral("Height")})) {
                Number look;
                look.label = b.labelOf(QStringLiteral("kritadisplayrc wintabCustomResolution") + edge);
                look.suffix = QStringLiteral(" px");
                b.showWhen(b.number(QStringLiteral("kritadisplayrc wintabCustomResolution") + edge, look), custom);
            }
#endif
            b.picture(KisStudioPenPreview::pad(b.card));
        });
    add(QStringLiteral("pen"), QStringLiteral("touch"), i18nc("settings card", "Touch"),
        {QStringLiteral("touchPainting"), QStringLiteral("useTouchPressureSensitivity"), QStringLiteral("longPressEnabled"),
         QStringLiteral("KineticScrollingEnabled")},
        QStringLiteral("finger touchscreen long press hold kinetic scrolling flick inertia"), [](Builder &b) {
            b.choice(QStringLiteral("touchPainting"));
            b.showWhen(b.toggle(QStringLiteral("useTouchPressureSensitivity")),
                       []() { return R::instance()->value(QStringLiteral("touchPainting")).toInt() != 2; });
            b.toggle(QStringLiteral("longPressEnabled"));
            b.toggle(QStringLiteral("KineticScrollingEnabled"));
        });

    add(QStringLiteral("pen"), QStringLiteral("mouse"), i18nc("settings card", "Mouse"), {QStringLiteral("PenOnlyPaints")},
        QStringLiteral("mouse left hand right hand pan turn rotate zoom undo view hand buttons"), [](Builder &b) {
            b.toggle(QStringLiteral("PenOnlyPaints"));
        });

    add(QStringLiteral("pen"), QStringLiteral("recording"), i18nc("settings card", "Recording"), {KisPenRecorder::settingId()},
        QStringLiteral("record pen strokes pressure tilt log file data smoothing"), [](Builder &b) {
            b.toggle(KisPenRecorder::settingId());
            auto buttons = QSharedPointer<QPointer<QWidget>>::create();
            QWidget *row = b.buttons({{i18nc("@action:button the file of recorded pen strokes, in its folder", "Show file"), []() {
                                           const QString path = QFileInfo::exists(KisPenRecorder::filePath()) ? KisPenRecorder::filePath()
                                                                                                             : KisPenRecorder::filePath() + QStringLiteral(".old");
#ifdef Q_OS_WIN
                                           QProcess::startDetached(QStringLiteral("explorer.exe"), {QStringLiteral("/select,"), QDir::toNativeSeparators(path)});
#else
                                           QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).path()));
#endif
                                       }},
                                      {i18nc("@action:button the recorded pen strokes", "Delete recording"), [buttons]() {
                                           KisPenRecorder::removeRecording();
                                           if (*buttons) (*buttons)->hide();
                                       }}});
            *buttons = row;
            b.showWhen(row, []() { return KisPenRecorder::hasRecording(); });
        });

    // ---- Tools
    add(QStringLiteral("tools"), QStringLiteral("selecting"), i18nc("settings card", "Selecting and pasting"),
        {QStringLiteral("switchSelectionCtrlAlt"), QStringLiteral("activateTransformToolAfterPaste")}, QStringLiteral("modifiers ctrl alt paste transform"),
        [](Builder &b) {
            b.toggle(QStringLiteral("switchSelectionCtrlAlt"));
            b.toggle(QStringLiteral("activateTransformToolAfterPaste"));
        });
    add(QStringLiteral("tools"), QStringLiteral("undo"), i18nc("settings card", "Undo"),
        {QStringLiteral("undoStackLimit")},
        QStringLiteral("history redo steps"), [](Builder &b) {
            Number steps(i18nc("undo", "Steps"), 1, 0, QString(), 5);
            steps.low = 10;
            steps.byRatio = true;
            steps.onRelease = true;
            b.number(QStringLiteral("undoStackLimit"), steps);
        });
    add(QStringLiteral("tools"), QStringLiteral("layers"), i18nc("settings card", "Layers"),
        {QStringLiteral("ConvertToImageColorSpaceOnImport"), KisLayerColorNames::key()},
        QStringLiteral("brush import color space color by name label rule word"), [](Builder &b) {
            b.toggle(QStringLiteral("ConvertToImageColorSpaceOnImport"));
            // a word in a layer's name gives it a color: each color's words beside it
            b.part(i18nc("settings: a layer's color label from words in its name", "Color by name"));
            auto *grid = new QGridLayout();
            grid->setHorizontalSpacing(KisModernStyle::space2);
            grid->setVerticalSpacing(KisModernStyle::space1);
            const QVector<QColor> colors = KisNodeViewColorScheme().allColorLabels();
            for (int label = 1; label < colors.size(); ++label) {
                const int row = (label - 1) / 2;
                const int column = (label - 1) % 2 * 2;
                auto *swatch = new QLabel(b.card);
                const int side = 14;
                QPixmap dot(side * swatch->devicePixelRatioF(), side * swatch->devicePixelRatioF());
                dot.setDevicePixelRatio(swatch->devicePixelRatioF());
                dot.fill(Qt::transparent);
                {
                    QPainter painter(&dot);
                    painter.setRenderHint(QPainter::Antialiasing, true);
                    painter.fillPath(KisModernStyle::squircle(QRectF(0, 0, side, side), KisModernStyle::cornerRadius), colors[label]);
                }
                swatch->setPixmap(dot);
                grid->addWidget(swatch, row, column);
                auto *edit = new QLineEdit(b.card);
                QObject::connect(edit, &QLineEdit::editingFinished, b.card, [edit, label]() {
                    KisLayerColorNames::setWords(label, edit->text());
                });
                b.follow([edit, label]() {
                    if (!edit->hasFocus()) edit->setText(KisLayerColorNames::rules().value(label));
                });
                grid->addWidget(edit, row, column + 1);
            }
            grid->setColumnStretch(1, 1);
            grid->setColumnStretch(3, 1);
            grid->setContentsMargins(Builder::textInset, 0, Builder::textInset, 0);
            b.layout->addLayout(grid);
        });
    add(QStringLiteral("tools"), QStringLiteral("layernames"), i18nc("settings card", "Layer names"),
        {KisImageConfig::layerNameKey(KisImageConfig::CopiedLayer, true), KisImageConfig::layerNameKey(KisImageConfig::CopiedLayer, false),
         KisImageConfig::layerNameKey(KisImageConfig::PastedLayer, true), KisImageConfig::layerNameKey(KisImageConfig::PastedLayer, false),
         KisImageConfig::layerNameKey(KisImageConfig::MergedLayer, true), KisImageConfig::layerNameKey(KisImageConfig::MergedLayer, false)},
        QStringLiteral("copy of duplicate pasted merged rename prefix suffix naming"), [](Builder &b) {
            b.explain(i18nc("@info:tooltip", "As in Copy of Ink"));
            // Laid out as the name will read: [before] Layer [after]
            auto *grid = new QGridLayout();
            grid->setHorizontalSpacing(6);
            grid->setVerticalSpacing(4);
            const QString kinds[] = {i18nc("layer names", "Copy"), i18nc("layer names", "Pasted"), i18nc("layer names", "Merged")};
            for (KisImageConfig::LayerNaming kind : {KisImageConfig::CopiedLayer, KisImageConfig::PastedLayer, KisImageConfig::MergedLayer}) {
                grid->addWidget(new QLabel(kinds[kind], b.card), kind, 0);
                for (bool before : {true, false}) {
                    const QString id = KisImageConfig::layerNameKey(kind, before);
                    auto *edit = new QLineEdit(b.card);
                    edit->setPlaceholderText(i18nc("layer names: no words", "none"));
                    edit->setAlignment(before ? Qt::AlignRight : Qt::AlignLeft);
                    edit->setMaximumWidth(110);
                    QObject::connect(edit, &QLineEdit::editingFinished, b.card, [edit, id]() {
                        if (!R::instance()->setValue(id, edit->text().trimmed())) edit->setText(R::instance()->value(id).toString());
                    });
                    b.follow([edit, id]() {
                        if (!edit->hasFocus()) edit->setText(R::instance()->value(id).toString());
                    });
                    grid->addWidget(edit, kind, before ? 1 : 3);
                }
                // The original name, as a chip
                auto *name = new NameChip(i18nc("a layer's name, in an example", "Layer"), b.card);
                grid->addWidget(name, kind, 2);
            }
            grid->setColumnStretch(1, 1);
            grid->setColumnStretch(3, 1);
            grid->setContentsMargins(Builder::textInset, 0, Builder::textInset, 0);
            b.layout->addLayout(grid);
        });
    addToggle(QStringLiteral("tools"), QStringLiteral("effects"), i18nc("settings card", "Effects stay editable"), QStringLiteral("StudioEffectsEditable"),
              QStringLiteral("filter mask editable effects"));
    add(QStringLiteral("tools"), QStringLiteral("animation"), i18nc("settings card", "Animation"),
        {QStringLiteral("autoPinLayers"), QStringLiteral("adaptivePlaybackRange"), QStringLiteral("autoZoomTimelineToPlaybackRange")},
        QStringLiteral("timeline playback keyframes"), [](Builder &b) {
            b.toggle(QStringLiteral("autoPinLayers"));
            b.toggle(QStringLiteral("adaptivePlaybackRange"));
            b.toggle(QStringLiteral("autoZoomTimelineToPlaybackRange"));
        });
    add(QStringLiteral("tools"), QStringLiteral("brushengine"), i18nc("settings card", "Painting"),
        {QStringLiteral("maximumBrushSize"), QStringLiteral("useDirtyPresets"), QStringLiteral("useEraserBrushSize"), QStringLiteral("useEraserBrushOpacity"),
         QStringLiteral("StrokeShapeSnap"), QStringLiteral("StrokeInsideLines")},
        QStringLiteral("brush size largest tweaks dirty presets keep eraser own size opacity shapes snap quickshape line circle rectangle hold inside lines clip edge"), [](Builder &b) {
            Number largest(QString(), 1, 0, i18nc("unit", " px"), 100);
            largest.byRatio = true;
            b.number(QStringLiteral("maximumBrushSize"), largest);
            b.toggle(QStringLiteral("useDirtyPresets"));
            b.toggle(QStringLiteral("useEraserBrushSize"));
            b.toggle(QStringLiteral("useEraserBrushOpacity"));
            b.toggle(QStringLiteral("StrokeShapeSnap"));
            b.toggle(QStringLiteral("StrokeInsideLines"));
        });
    add(QStringLiteral("tools"), QStringLiteral("colors"), i18nc("settings card", "Colors"),
        {QStringLiteral("StudioColorIntensity"), QStringLiteral("colorsettings/forcepalettecolors")},
        QStringLiteral("color panel hdr intensity stops exposure brighter than white float floating point glow palette snap"), [](Builder &b) {
            b.toggle(QStringLiteral("StudioColorIntensity"));
            b.toggle(QStringLiteral("colorsettings/forcepalettecolors"));
        });

    // ---- Files
    add(QStringLiteral("files"), QStringLiteral("autosave"), i18nc("settings card", "Autosave"),
        {QStringLiteral("AutoSaveInterval")}, QStringLiteral("auto save recovery crash interval every minutes"), [](Builder &b) {
            Number every(i18nc("autosave", "Every"), 1.0 / 60, 0, i18nc("minutes", " min"));
            every.high = 120;
            // the few minutes most people want get most of the bar
            every.byRatio = true;
            QWidget *row = b.number(QStringLiteral("AutoSaveInterval"), every);
            auto *minutes = row ? row->findChild<KisStudioValueRow *>() : nullptr;
            if (!minutes) return;
            auto off = [minutes]() { minutes->setValueText(minutes->value() <= 0 ? i18nc("autosave", "Off") : QString()); };
            QObject::connect(minutes, &KisStudioValueRow::valueChanged, minutes, off);
            b.follow(off);
        });
    add(QStringLiteral("files"), QStringLiteral("backup"), i18nc("settings card", "Previous versions"),
        {QStringLiteral("CreateBackupFile"), QStringLiteral("backupfilelocation"), QStringLiteral("numberofbackupfiles")},
        QStringLiteral("backups backup copy old version kra~"), [](Builder &b) {
            b.toggle(QStringLiteral("CreateBackupFile"), i18nc("previous versions", "Keep them"));
            const auto on = b.isOn(QStringLiteral("CreateBackupFile"));
            b.showWhen(b.choice(QStringLiteral("backupfilelocation"), i18nc("previous versions", "Kept in")), on);
            Number kept(i18nc("previous versions", "How many"));
            kept.high = 20;
            b.showWhen(b.number(QStringLiteral("numberofbackupfiles"), kept), on);
        });
    add(QStringLiteral("files"), QStringLiteral("saving"), i18nc("settings card", "Saving"),
        {QStringLiteral("defaultExportMimeType"), QStringLiteral("compressLayersInKra"), QStringLiteral("TrimKra"), QStringLiteral("ExrDefaultColorProfile")},
        QStringLiteral("kra compression zip64 export format trim exr profile"), [](Builder &b) {
            b.choice(QStringLiteral("defaultExportMimeType"));
            b.more();
            b.toggle(QStringLiteral("compressLayersInKra"));
            b.toggle(QStringLiteral("TrimKra"));
            b.choice(QStringLiteral("ExrDefaultColorProfile"), i18nc("color", "EXR files"));
        });
    add(QStringLiteral("files"), QStringLiteral("newimages"), i18nc("settings card", "New images"),
        {QStringLiteral("useDefaultColorSpace"), QStringLiteral("workingColorSpace")}, QStringLiteral("color model depth default working space new images"),
        [](Builder &b) {
            b.toggle(QStringLiteral("useDefaultColorSpace"), i18nc("new images", "Always the same color model"));
            b.showWhen(b.choice(QStringLiteral("workingColorSpace"), i18nc("new images", "Model")), b.isOn(QStringLiteral("useDefaultColorSpace")));
        });
    add(QStringLiteral("files"), QStringLiteral("pasting"), i18nc("settings card", "Pasting from other apps"),
        {QStringLiteral("pasteFormat"), QStringLiteral("pasteBehaviour")}, QStringLiteral("clipboard paste drop browser web download"), [](Builder &b) {
            b.choice(QStringLiteral("pasteFormat"), i18nc("pasting an image copied from a web page", "Images from web pages"));
            b.choice(QStringLiteral("pasteBehaviour"));
        });
    add(QStringLiteral("files"), QStringLiteral("sessions"), i18nc("settings card", "Starting"),
        {QStringLiteral("sessionOnStartup"), QStringLiteral("saveSessionOnQuit"), QStringLiteral("[File Dialogs] DontUseNativeFileDialog")},
        QStringLiteral("session startup start quit file dialogs native"), [](Builder &b) {
            b.choice(QStringLiteral("sessionOnStartup"));
            b.toggle(QStringLiteral("saveSessionOnQuit"));
            b.more();
            b.toggle(QStringLiteral("[File Dialogs] DontUseNativeFileDialog"));
        });
    add(QStringLiteral("files"), QStringLiteral("author"), i18nc("settings card", "Author"), {}, QStringLiteral("name profile contact metadata nickname"),
        [](Builder &b) {
            // The active author, on the button that changes it
            auto *who = new QPushButton(b.card);
            who->setToolTip(i18nc("@info:tooltip", "The name saved in documents"));
            auto showActive = [who]() {
                const QString active = KSharedConfig::openConfig()->group("Author").readEntry("active-profile", QString());
                who->setText(active.isEmpty() ? i18nc("author", "None") : active);
            };
            b.follow(showActive);
            b.row(i18nc("author", "Saved by"), who);
            KisMainWindow *window = b.window;
            QObject::connect(who, &QPushButton::clicked, b.card, [window, showActive]() {
                QDialog dialog(window);
                dialog.setWindowTitle(i18nc("@title:window", "Authors"));
                auto *layout = new QVBoxLayout(&dialog);
                auto *page = new KoConfigAuthorPage();
                layout->addWidget(page);
                auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
                QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
                QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
                layout->addWidget(buttons);
                if (dialog.exec() == QDialog::Accepted) {
                    page->apply();
                    // Updates the File menu's list of authors
                    KisConfigNotifier::instance()->notifyConfigChanged();
                    showActive();
                }
            });
        });

    // ---- System
    add(QStringLiteral("system"), QStringLiteral("speed"), i18nc("settings card", "Speed"),
        {QStringLiteral("kritadisplayrc OpenGLRenderer"), QStringLiteral("detectFpsLimit"), QStringLiteral("fpsLimit"), QStringLiteral("memoryHardLimitPercent")},
        QStringLiteral("performance opengl angle direct3d renderer gpu acceleration graphics drawing the canvas fps refresh hz frame rate ram memory limit"),
        [](Builder &b) {
            b.choice(QStringLiteral("kritadisplayrc OpenGLRenderer"), i18nc("speed", "Drawing the canvas"));
            // one slider for both: all the way down is the screen's own rate
            auto *rate = new KisStudioValueRow(i18nc("speed", "Frame rate"), b.card);
            KisStudioValueRow::Range range;
            range.maximum = 360;
            range.suffix = i18nc("unit", " fps");
            rate->setRange(range);
            rate->setDefaultValue(0);
            auto named = [rate]() { rate->setValueText(rate->value() == 0 ? i18nc("frame rate: as the screen's", "Screen") : QString()); };
            b.follow([rate, named]() {
                rate->setValue(R::instance()->value(QStringLiteral("detectFpsLimit")).toBool() ? 0 : R::instance()->value(QStringLiteral("fpsLimit")).toInt());
                named();
            });
            QObject::connect(rate, &KisStudioValueRow::valueChanged, rate, named);
            b.onChange(rate, true, [](qreal fps) {
                if (fps == 0) {
                    R::instance()->setValue(QStringLiteral("detectFpsLimit"), true);
                } else {
                    R::instance()->setValues({{QStringLiteral("detectFpsLimit"), false}, {QStringLiteral("fpsLimit"), qRound(fps)}});
                }
            });
            b.valueRow(rate, QStringLiteral("fpsLimit"));

            // too little and every image swaps to the disk; all of it leaves the system nothing
            Number share(QString(), 1, 0, QStringLiteral("%"));
            share.low = 10;
            share.high = 90;
            b.more();
            if (QWidget *memory = b.number(QStringLiteral("memoryHardLimitPercent"), share)) {
                const QString ram = i18nc("@info:tooltip", "This computer has %1 GB.", QLocale().toString(KisImageConfig::totalRAM() / 1024.0, 'f', 1));
                memory->setToolTip(memory->toolTip().isEmpty() ? ram : memory->toolTip() + QLatin1Char('\n') + ram);
            }
        });
    {
        // Each screen's profile (or the canvas surface options when the system manages color), and the window format
        QStringList screenSettings;
        Q_FOREACH (const Setting &s, R::instance()->settings()) {
            if (s.id.startsWith(QLatin1String("monitorProfile screen")) || s.id == QLatin1String("enableCanvasSurfaceColorSpaceManagement")
                || s.id == QLatin1String("canvasSurfaceColorSpaceManagementMode") || s.id == QLatin1String("canvasSurfaceBitDepthMode")
                || s.id == QLatin1String("kritadisplayrc rootSurfaceFormat")) {
                screenSettings << s.id;
            }
        }
        screenSettings << QStringLiteral("renderIntent") << QStringLiteral("useBlackPointCompensation");
        add(QStringLiteral("system"), QStringLiteral("screens"), i18nc("settings card", "Screens"), screenSettings,
            QStringLiteral("monitor profile screen display icc hdr calibration surface rendering intent black point lcms color management"),
            [screenSettings](Builder &b) {
                b.explain(i18nc("@info:tooltip", "Each screen's calibrated color profile"));
                const bool osManaged = KisPlatformPluginInterfaceFactory::instance()->surfaceColorManagedByOS();
                Q_FOREACH (const QString &id, screenSettings) {
                    if (id == QLatin1String("renderIntent")) {
                        b.choice(id, i18nc("display", "Intent"));
                    } else if (id == QLatin1String("canvasSurfaceColorSpaceManagementMode") || id == QLatin1String("canvasSurfaceBitDepthMode")) {
                        b.showWhen(b.choice(id), b.isOn(QStringLiteral("enableCanvasSurfaceColorSpaceManagement")));
                    } else if (R::instance()->setting(id)->kind == Kind::Toggle) {
                        b.toggle(id);
                    } else {
                        b.choice(id);
                    }
                }
                if (!osManaged) {
                    QWidget *card = b.card;
                    b.button(i18nc("@action:button", "Add profiles"), [card]() {
                        KoFileDialog dialog(card, KoFileDialog::OpenFiles, QStringLiteral("OpenDocumentICC"));
                        dialog.setCaption(i18nc("@title:window", "Add Color Profiles"));
                        dialog.setDefaultDir(QStandardPaths::writableLocation(QStandardPaths::HomeLocation));
                        dialog.setMimeTypeFilters({QStringLiteral("application/vnd.iccprofile")}, QStringLiteral("application/vnd.iccprofile"));
                        KoColorSpaceEngine *icc = KoColorSpaceEngineRegistry::instance()->get(QStringLiteral("icc"));
                        if (!icc) return;
                        const QString saveLocation = KoResourcePaths::saveLocation("icc_profiles");
                        Q_FOREACH (const QString &file, dialog.filenames()) {
                            const QString target = saveLocation + QFileInfo(file).fileName();
                            if (QFile::copy(file, target)) icc->addProfile(target);
                        }
                        // Make every card list the new profiles
                        R::instance()->refreshChoices();
                        Q_EMIT R::instance()->valueChanged(QString());
                    });
                }
            });
    }
    add(QStringLiteral("system"), QStringLiteral("proofing"), i18nc("settings card", "Soft proofing"),
        {QStringLiteral("defaultProofingProfileName"), QStringLiteral("defaultProofingConversionIntent"), QStringLiteral("defaultProofingBlackpointCompensation"),
         QStringLiteral("defaultProofingDisplayMode"), QStringLiteral("defaultProofingGamutwarning")},
        QStringLiteral("soft proofing print preview gamut warning paper cmyk printer"), [](Builder &b) {
            b.explain(i18nc("@info:tooltip", "How new images look printed (View > Soft Proofing)"));
            b.choice(QStringLiteral("defaultProofingProfileName"), i18nc("proofing", "Profile"));
            b.choice(QStringLiteral("defaultProofingConversionIntent"), i18nc("proofing", "Intent"));
            b.toggle(QStringLiteral("defaultProofingBlackpointCompensation"), i18nc("proofing", "Black point compensation"));
            b.choice(QStringLiteral("defaultProofingDisplayMode"), i18nc("proofing", "White"));
            b.color(QStringLiteral("defaultProofingGamutwarning"), false, i18nc("proofing", "Out of gamut"));
        });
    add(QStringLiteral("system"), QStringLiteral("resources"), i18nc("settings card", "Resource folder"), {QStringLiteral("ResourceDirectory")},
        QStringLiteral("resources bundles brushes location data folder"), [](Builder &b) {
            b.folder(QStringLiteral("ResourceDirectory"));
        });
    if (KisSkissaUpdater::canUpdate()) {
        addToggle(QStringLiteral("system"), QStringLiteral("updates"), i18nc("settings card", "Update automatically"), QStringLiteral("StudioUpdates"),
                  QStringLiteral("updates new version download upgrade release"));
    }

    // ---- Help: finding commands, the gestures, and Krita's help menu
    add(QStringLiteral("help"), QStringLiteral("help"), i18nc("settings card", "Help"), {},
        QStringLiteral("help commands gestures handbook manual bug report log about crash system information"), [](Builder &b) {
            QPointer<KisMainWindow> window = KisPart::instance()->currentMainwindow();
            if (!window) return;
            auto run = [window](const QString &name) {
                return [window, name]() {
                    QAction *action = window ? window->actionCollection()->action(name) : nullptr;
                    if (action && action->isEnabled()) action->trigger();
                };
            };
            // one command a line, with its picture; the help menu's groups kept apart by a little space
            auto *list = new QVBoxLayout();
            list->setSpacing(0);
            auto add = [&b, list](const QIcon &icon, const QString &text, std::function<void()> run) {
                list->addWidget(new CommandRow(icon, text, run, b.card));
            };
            add(KisIconUtils::loadIcon(QStringLiteral("studio_find")), i18nc("@action:button every command, in Find", "All commands"), [window]() {
                if (KisStudioFind *find = window ? window->studioFind() : nullptr) find->open(QStringLiteral(">"));
            });
            if (QAction *gestures = window->actionCollection()->action(QStringLiteral("studio_gestures"))) {
                add(gestures->icon(), i18nc("@action:button", "Gestures"), run(QStringLiteral("studio_gestures")));
            }
            Q_FOREACH (QAction *top, window->menuBar()->actions()) {
                if (!top->menu() || top->menu()->objectName() != QLatin1String("help")) continue;
                bool gap = true;
                Q_FOREACH (QAction *action, top->menu()->actions()) {
                    if (action->isSeparator()) {
                        gap = true;
                        continue;
                    }
                    if (!action->isVisible() || action->menu()) continue;
                    if (gap) list->addSpacing(KisModernStyle::space2);
                    gap = false;
                    QPointer<QAction> target = action;
                    add(action->icon(), action->text().remove(QLatin1Char('&')), [target]() {
                        if (target && target->isEnabled()) target->trigger();
                    });
                }
            }
            b.layout->addLayout(list);
        });

    // looks that are fine as they come: found by searching for them
    const QSet<QString> rare {QStringLiteral("canvas.checkerboard"), QStringLiteral("canvas.pixelgrid"), QStringLiteral("canvas.selection"),
                              QStringLiteral("canvas.zoom"), QStringLiteral("canvas.messages")};
    for (CardDef &card : cards) card.rare = rare.contains(card.id);

    // Drop settings this build doesn't have (e.g. another platform's)
    for (CardDef &card : cards) {
        card.settings.erase(std::remove_if(card.settings.begin(), card.settings.end(),
                                           [](const QString &id) { return !R::instance()->setting(id); }),
                            card.settings.end());
    }
    return cards;
}

const QVector<CardDef> &allCards()
{
    static const QVector<CardDef> cards = makeCards();
    return cards;
}

const CardDef *cardDef(const QString &id)
{
    const QString current = currentCardId(id);
    Q_FOREACH (const CardDef &card, allCards()) {
        if (card.id == current) return &card;
    }
    return nullptr;
}

bool cardChanged(const CardDef &card)
{
    Q_FOREACH (const QString &id, card.settings) {
        if (!R::instance()->isDefault(id)) return true;
    }
    return false;
}

/// A card's menu, with Reset first; the menu handles Reset itself
class CardMenu : public QMenu
{
public:
    CardMenu(const CardDef &def, QWidget *parent)
        : QMenu(parent)
        , m_def(def)
    {
        m_reset = addAction(i18nc("@action:inmenu", "Reset"));
        m_reset->setEnabled(cardChanged(def));
    }

    /// Runs the menu and returns the chosen action, or null for none or Reset
    QAction *run(const QPoint &pos)
    {
        QAction *chosen = nullptr;
        {
            const Busy busy;
            chosen = exec(pos);
        }
        if (chosen != m_reset) return chosen;
        Q_FOREACH (const QString &id, m_def.settings) R::instance()->reset(id);
        return nullptr;
    }

private:
    const CardDef &m_def;
    QAction *m_reset {nullptr};
};

/// A card: its title, its rows, and a mark while any of its settings differs from the default
class Card : public QFrame
{
public:
    std::function<void(const QPoint &globalPos)> menuRequested;

    Card(const CardDef &def, KisMainWindow *window, QWidget *parent, bool changedOnly = false, bool whole = false)
        : QFrame(parent)
        , m_def(def)
    {
        setObjectName(QStringLiteral("studioSettingsCard"));
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(KisModernStyle::space1, KisModernStyle::space2, KisModernStyle::space1, KisModernStyle::space1);
        layout->setSpacing(KisModernStyle::hairline);
        m_builder.card = this;
        m_builder.layout = layout;
        m_builder.window = window;
        m_builder.changedOnly = changedOnly;

        auto *header = new QHBoxLayout();
        header->setContentsMargins(Builder::textInset, 0, Builder::textInset, 0);
        header->setSpacing(KisModernStyle::space2);
        m_title = titleLabel(def.title, this);
        header->addWidget(m_title);
        m_builder.title = m_title;
        m_mark = new QLabel(QStringLiteral("●"), this);
        setInk(m_mark, Ink::Link);
        QFont markFont = m_mark->font();
        markFont.setPointSizeF(markFont.pointSizeF() * 0.6);
        m_mark->setFont(markFont);
        m_mark->setToolTip(i18nc("@info:tooltip", "Changed from the default"));
        header->addWidget(m_mark);
        if (const Setting *s = def.toggleId.isEmpty() ? nullptr : R::instance()->setting(def.toggleId)) {
            if (s->flags & R::Restart) header->addWidget(m_builder.restartMark(def.toggleId, this));
        }
        header->addStretch(1);
        // A single-switch card shows its switch next to the title
        if (!def.toggleId.isEmpty()) header->addWidget(m_builder.boundSwitch(def.toggleId));
        // its menu (reset) is its right click
        m_title->setToolTip(i18nc("@info:tooltip a gesture on a settings card's title", "Right-click: reset or pin"));
        m_builder.header = header;
        layout->addLayout(header);
        if (def.build) def.build(m_builder);
        m_builder.alignPictures();
        if (changedOnly) m_builder.leaveOutDefaults();
        else if (!whole) m_builder.leaveOutRare();
        if (def.bare && !whole && !changedOnly) {
            for (int i = 0; i < header->count(); i++) {
                if (QWidget *widget = header->itemAt(i)->widget()) widget->hide();
            }
            header->setContentsMargins(0, 0, 0, 0);
            m_bare = true;
        }
        if (const Setting *s = def.toggleId.isEmpty() ? nullptr : R::instance()->setting(def.toggleId)) m_builder.explain(s->help);

        // while hidden (the Settings panel closed) only noted, and shown right when seen: every card follows
        // every change, a dragged setting makes many, so once for all the changes of one pass of the event loop
        m_soon.setSingleShot(true);
        m_soon.setInterval(0);
        connect(&m_soon, &QTimer::timeout, this, [this]() {
            if (m_stale && isVisible()) refresh();
        });
        connect(R::instance(), &R::valueChanged, this, [this]() { refreshWhenSeen(); });
        connect(KisConfigNotifier::instance(), &KisConfigNotifier::configChanged, this, [this]() { refreshWhenSeen(); });
        refresh();
    }

    ~Card() override
    {
        // Children may still emit signals (a closing color dialog resets its color); keep them from reaching a half-destroyed card
        Q_FOREACH (QWidget *child, findChildren<QWidget *>()) child->blockSignals(true);
        disconnect(R::instance(), nullptr, this, nullptr);
        disconnect(KisConfigNotifier::instance(), nullptr, this, nullptr);
    }

    const CardDef &def() const { return m_def; }
    bool hasRare() const { return m_builder.moreFrom >= 0; }

    void refreshWhenSeen()
    {
        m_stale = true;
        if (isVisible() && !m_soon.isActive()) m_soon.start();
    }

    void refresh()
    {
        m_stale = false;
        // A follower may rebuild the cards, deleting this one
        const QPointer<Card> alive(this);
        const QVector<std::function<void()>> followers = m_builder.refresh;
        for (const auto &f : followers) {
            f();
            if (!alive) return;
        }
        m_mark->setVisible(!m_bare && cardChanged(m_def));
    }

    /// Briefly highlights the card, e.g. after Find jumped to it
    void flash()
    {
        auto *animation = new QVariantAnimation(this);
        animation->setDuration(1400);
        animation->setEasingCurve(KisModernStyle::motionCurve());
        animation->setStartValue(1.0);
        animation->setEndValue(0.0);
        connect(animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
            m_flash = value.toReal();
            update();
        });
        animation->start(QAbstractAnimation::DeleteWhenStopped);
    }

protected:
    void showEvent(QShowEvent *event) override
    {
        QFrame::showEvent(event);
        // right after, not inside the show: a follower may rebuild the cards
        if (m_stale) QTimer::singleShot(0, this, [this]() {
            if (m_stale) refresh();
        });
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        KisStudioGround::paint(painter, rect(), palette());
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (m_flash > 0) {
            QColor link = palette().color(QPalette::Link);
            link.setAlphaF(0.9 * m_flash);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(link, 1.5));
            painter.drawPath(KisModernStyle::squircle(r.adjusted(0.5, 0.5, -0.5, -0.5), KisModernStyle::cardRadius));
        }
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        if (menuRequested) menuRequested(event->globalPos());
        event->accept();
    }

private:
    CardDef m_def;
    Builder m_builder;
    QLabel *m_title {nullptr};
    QLabel *m_mark {nullptr};
    /// Its pictures say what it is: no title
    bool m_bare {false};
    /// A change came that it doesn't show yet
    bool m_stale {false};
    QTimer m_soon;
    qreal m_flash {0};
};

/// A section's cards in a column
class Page : public QWidget
{
public:
    explicit Page(QWidget *parent)
        : QWidget(parent)
    {
        m_layout = new QVBoxLayout(this);
        m_layout->setContentsMargins(0, 0, KisModernStyle::space1, KisModernStyle::space2);
        m_layout->setSpacing(KisModernStyle::space2);
    }

    QVBoxLayout *box() const { return m_layout; }
    QVector<Card *> cards() const { return findChildren<Card *>(QString(), Qt::FindDirectChildrenOnly).toVector(); }

    void heading(const QString &text)
    {
        auto *label = new QLabel(text, this);
        QFont font = label->font();
        font.setPointSizeF(font.pointSizeF() * 0.92);
        font.setWeight(QFont::DemiBold);
        label->setFont(font);
        setInk(label, Ink::Quiet);
        label->setContentsMargins(KisModernStyle::space1, KisModernStyle::space2, 0, 0);
        m_layout->addWidget(label);
    }

private:
    QVBoxLayout *m_layout {nullptr};
};

/// The dot of a changed setting as a button: shows only what is changed while it is on, and is there only when something is
class ChangedDot : public QAbstractButton
{
public:
    explicit ChangedDot(QWidget *parent)
        : QAbstractButton(parent)
    {
        setCheckable(true);
        setFixedSize(30, 30);
        setAccessibleName(i18nc("@action:button settings changed from default", "Changed"));
        setToolTip(i18nc("@info:tooltip", "Changed from the defaults"));
        // what is beside it stays in place
        QSizePolicy policy = sizePolicy();
        policy.setRetainSizeWhenHidden(true);
        setSizePolicy(policy);
        hide();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
        const qreal lit = isDown() ? 0.2 : isChecked() ? 0.16 : underMouse() || hasFocus() ? 0.08 : 0;
        if (lit > 0) painter.fillPath(KisModernStyle::squircle(r, KisModernStyle::tileRadius), ink(this, lit));
        const qreal radius = underMouse() || isChecked() ? 4.5 : 3.5;
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().color(QPalette::Link));
        painter.drawEllipse(r.center(), radius, radius);
    }

    void enterEvent(QEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }
};

/// The section list down the panel's side
class Rail : public QWidget
{
public:
    struct Item {
        QString id;
        QString title;
        QString icon;
        QRect rect;
    };
    std::function<void(const QString &id)> chosen;

    explicit Rail(QWidget *parent)
        : QWidget(parent)
    {
        setFixedWidth(railWidth);
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
    }

    void setItems(const QVector<Item> &items)
    {
        m_items = items;
        setFixedWidth(m_compact ? compactWidth : fullWidth());
        int y = 4;
        for (int i = 0; i < m_items.size(); i++) {
            const int height = qMax(30, fontMetrics().height() + 10);
            m_items[i].rect = QRect(6, y, width() - 12, height);
            y += height + 2;
        }
        setMinimumHeight(y + 4);
        update();
    }

    void setCurrent(const QString &id)
    {
        m_current = id;
        update();
    }

    /// Shows only the icons, for when there is no room for the names
    void setCompact(bool compact)
    {
        if (compact == m_compact) return;
        m_compact = compact;
        setItems(m_items);
    }
    static constexpr int compactWidth = 44;

    /// Wide enough for every section's name, as with a large font
    int fullWidth() const
    {
        int widest = 0;
        Q_FOREACH (const Item &item, m_items) widest = qMax(widest, fontMetrics().horizontalAdvance(item.title));
        return qMax(railWidth, 12 + 32 + widest + 6);
    }

    QRect rectOf(const QString &id) const
    {
        Q_FOREACH (const Item &item, m_items) {
            if (item.id == id) return item.rect;
        }
        return QRect();
    }

protected:
    int at(const QPoint &pos) const
    {
        for (int i = 0; i < m_items.size(); i++) {
            if (m_items[i].rect.contains(pos)) return i;
        }
        return -1;
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        for (int i = 0; i < m_items.size(); i++) {
            const Item &item = m_items[i];
            const bool current = item.id == m_current;
            if (current || i == m_hovered) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(ink(this, current ? 0.13 : 0.06));
                painter.drawPath(KisModernStyle::squircle(QRectF(item.rect).adjusted(0.5, 0.5, -0.5, -0.5), KisModernStyle::tileRadius));
            }
            const QRect iconRect(item.rect.left() + 8, item.rect.center().y() - 8, 16, 16);
            painter.setOpacity(current ? 1.0 : 0.8);
            if (!item.icon.isEmpty()) {
                KisIconUtils::loadIcon(item.icon).paint(&painter, iconRect);
            }
            painter.setOpacity(1.0);
            if (m_compact) continue;
            painter.setPen(current ? palette().color(QPalette::WindowText) : KisModernStyle::secondaryInk(palette().color(QPalette::WindowText)));
            const QRect text = item.rect.adjusted(32, 0, -6, 0);
            painter.drawText(text, Qt::AlignVCenter | Qt::AlignLeft, fontMetrics().elidedText(item.title, Qt::ElideRight, text.width()));
        }
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int hovered = at(event->pos());
        if (hovered != m_hovered) {
            m_hovered = hovered;
            update();
        }
    }

    void leaveEvent(QEvent *) override
    {
        m_hovered = -1;
        update();
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        const int i = at(event->pos());
        if (i < 0) return;
        if (event->button() == Qt::LeftButton && chosen) chosen(m_items[i].id);
    }

    bool event(QEvent *event) override
    {
        // In compact mode, show the name on hover
        if (event->type() == QEvent::ToolTip) {
            const int i = at(static_cast<QHelpEvent *>(event)->pos());
            if (m_compact && i >= 0) QToolTip::showText(static_cast<QHelpEvent *>(event)->globalPos(), m_items[i].title, this);
            else QToolTip::hideText();
            return true;
        }
        return QWidget::event(event);
    }

    /// Up and Down move through the sections
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() != Qt::Key_Up && event->key() != Qt::Key_Down) {
            QWidget::keyPressEvent(event);
            return;
        }
        int i = 0;
        for (; i < m_items.size() && m_items[i].id != m_current; i++) {}
        i = qBound(0, i + (event->key() == Qt::Key_Down ? 1 : -1), int(m_items.size()) - 1);
        if (chosen) chosen(m_items[i].id);
    }

private:
    QVector<Item> m_items;
    QString m_current;
    int m_hovered {-1};
    bool m_compact {false};
};

/// How well one search word matches a card's title, setting names, aliases or section
int wordScore(const CardDef &card, const QString &word)
{
    int score = KisStudioPicker::matchScore(word, card.title) * 2;
    Q_FOREACH (const QString &id, card.settings) {
        if (const Setting *s = R::instance()->setting(id)) score = qMax(score, KisStudioPicker::matchScore(word, s->label));
    }
    score = qMax(score, KisStudioPicker::matchScore(word, card.aliases) / 2);
    return qMax(score, KisStudioPicker::matchScore(word, sectionTitle(card.section)) / 4);
}

/// A card's search score: every word of \p query must match somewhere ("pen pressure"), or the title fuzzily
int cardScore(const CardDef &card, const QString &query)
{
    int score = 0;
    Q_FOREACH (const QString &word, query.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        const int one = wordScore(card, word);
        if (!one) {
            score = 0;
            break;
        }
        score += one;
    }
    if (!score) {
        int fuzzy = 0;
        if (kfts::fuzzy_match(query, card.title, fuzzy)) score = qMax(1, fuzzy / 10);
    }
    return score;
}

} // namespace

struct KisStudioSettings::Private
{
    KisStudioSettings *q {nullptr};
    KisMainWindow *mainWindow {nullptr};
    QPointer<QWidget> area;
    std::function<QRect(const QSize &)> placement;

    Rail *rail {nullptr};
    QScrollArea *railScroll {nullptr};
    QLineEdit *search {nullptr};
    /// Typing rebuilds the results once it pauses
    QTimer *searchTimer {nullptr};
    /// The section the page showed last, whose place is kept when it is rebuilt
    QString lastShown;
    ChangedDot *changedButton {nullptr};
    QStackedWidget *stack {nullptr};
    QScrollArea *scroll {nullptr};
    QPointer<Page> page;
    QWidget *keysHolder {nullptr};
    QPointer<KisKeysPage> keys;
    QWidget *review {nullptr};
    /// Restarts Krita; shown while changes are waiting for a restart
    QPushButton *footer {nullptr};
    /// Krita's resources were copied here; the resource list reads them at the next start
    bool resourcesTaken {false};
    /// An imported arrangement waits for the next start
    bool arrangementTaken {false};
    QPushButton *undo {nullptr};
    QLabel *status {nullptr};
    QTimer statusTimer;

    QString section {QStringLiteral("appearance")};
    /// The focus before opening, restored on close (falls back to the canvas)
    QPointer<QWidget> focusBefore;
    bool showChanged {false};
    /// A card with rare rows that Find or a link opened: shown by itself, with all of them
    QString alone;
    /// The values when the panel opened, which Undo restores
    QHash<QString, QVariant> opened;
    QTimer refreshFooter;

    QString shownSection() const
    {
        // the search and Changed look through the keys while they are shown
        if (section == keysSection) return keysSection;
        if (!search->text().trimmed().isEmpty()) return searchId;
        if (showChanged) return changedId;
        if (!alone.isEmpty()) return aloneId;
        return section;
    }

    /// Applies the Keys page and discards it. A page is good for one apply (it reloads the profiles it
    /// points into), and a stale one would overwrite shortcuts changed elsewhere, so a fresh one is made next time.
    void applyKeys()
    {
        if (!keys) return;
        keys->apply();
        keys->hide();
        keys->deleteLater();
        keys = nullptr;
    }

    /// Shows \p widget in the stack, applying the Keys page when leaving it
    void showInStack(QWidget *widget)
    {
        if (stack->currentWidget() == keysHolder && widget != keysHolder) applyKeys();
        stack->setCurrentWidget(widget);
    }

    void updateRail()
    {
        QVector<Rail::Item> items;
        Q_FOREACH (const SectionDef &s, builtinSections()) items << Rail::Item{s.id, s.title, s.icon, QRect()};
        rail->setItems(items);
        rail->setCurrent(shownSection() == section ? section : QString());
    }

    void updateChangedCount()
    {
        const bool ofKeys = section == keysSection && keys;
        int count = ofKeys ? keys->changedCount() : 0;
        Q_FOREACH (const CardDef &card, allCards()) {
            if (!ofKeys && cardChanged(card)) count++;
        }
        changedButton->setVisible(count > 0 || showChanged);
    }

    void updateFooter()
    {
        // The review page has its own buttons there
        if (stack->currentWidget() == review) return;
        QStringList waiting;
        Q_FOREACH (const QString &id, R::instance()->waitingForRestart()) {
            if (const Setting *s = R::instance()->setting(id)) waiting << s->label;
        }
        if (resourcesTaken) waiting << i18nc("what a restart applies", "Krita's brushes");
        if (arrangementTaken) waiting << i18nc("what a restart applies", "the imported panels, buttons and shortcuts");
        footer->setToolTip(i18nc("@info:tooltip what a restart applies", "Applies %1", waiting.join(QStringLiteral(", "))));
        footer->setVisible(!waiting.isEmpty());
        bool differs = false;
        for (auto it = opened.constBegin(); it != opened.constEnd() && !differs; ++it) {
            const Setting *s = R::instance()->setting(it.key());
            differs = s && !R::instance()->sameValue(*s, R::instance()->value(it.key()), it.value());
        }
        undo->setVisible(differs);
        updateChangedCount();
    }

    /// \p whole: with its title and its rare rows, as when it was searched for
    Card *makeCard(const CardDef &def, Page *on, bool changedOnly = false, bool whole = false)
    {
        auto *card = new Card(def, mainWindow, on, changedOnly, whole);
        const QString id = def.id;
        card->menuRequested = [this, id](const QPoint &pos) { cardMenu(id, pos); };
        return card;
    }

    void cardMenu(const QString &cardId, const QPoint &pos)
    {
        if (const CardDef *def = cardDef(cardId)) CardMenu(*def, q).run(pos);
    }

    void choose(const QString &id)
    {
        section = shelfOf(id);
        alone.clear();
        showChanged = false;
        changedButton->setChecked(false);
        if (!search->text().isEmpty()) {
            const QSignalBlocker blocker(search);
            search->clear();
        }
        rail->setCurrent(id);
        rebuild();
    }

    /// One retry waiting at a time, however often a rebuild is asked for meanwhile
    bool rebuildPending {false};
    bool paletteRebuildPending {false};

    /// Rebuilds the cards for the section, search or changed list being shown
    void rebuild()
    {
        if (searchTimer) searchTimer->stop();
        if (cardsBusy || cardDialogOpen()) {
            // Retry once the card's drag, menu or dialog is over
            if (!rebuildPending) {
                rebuildPending = true;
                QTimer::singleShot(50, q, [this]() {
                    rebuildPending = false;
                    rebuild();
                });
            }
            return;
        }
        const QString shown = shownSection();
        if (shown == keysSection) {
            if (!keys) {
                keys = new KisKeysPage(keysHolder);
                keysHolder->layout()->addWidget(keys);
                QObject::connect(keys, &KisKeysPage::changedCountChanged, q, [this]() { updateChangedCount(); });
                QObject::connect(keys, &KisKeysPage::keyPicked, q, [this](const QString &key) {
                    const QSignalBlocker blocker(search);
                    search->setText(key);
                });
            }
            keys->setFilter(search->text().trimmed(), showChanged);
            showInStack(keysHolder);
            rail->setCurrent(keysSection);
            search->setPlaceholderText(i18nc("@info:placeholder keys page", "Find a command"));
            updateChangedCount();
            q->reposition();
            return;
        }
        const int kept = shown == lastShown && shown != searchId ? scroll->verticalScrollBar()->value() : 0;
        lastShown = shown;
        showInStack(scroll);
        search->setPlaceholderText(i18nc("@info:placeholder", "Find a setting"));
        updateChangedCount();
        auto *fresh = new Page(scroll);
        fresh->setAutoFillBackground(false);

        if (shown == aloneId) {
            if (const CardDef *def = cardDef(alone)) fresh->box()->addWidget(makeCard(*def, fresh, false, true));
            rail->setCurrent(section);
        } else if (shown == searchId || shown == changedId) {
            const QString query = search->text().trimmed();
            QVector<QPair<int, const CardDef *>> found;
            Q_FOREACH (const CardDef &def, allCards()) {
                const int score = shown == searchId ? cardScore(def, query) : (cardChanged(def) ? 1 : 0);
                if (score > 0) found << qMakePair(score, &def);
            }
            if (shown == searchId) {
                // Keys is a section, not a card, so offer a button to it when the search matches
                const QString keysWords = i18nc("find result", "Keys and shortcuts") + QStringLiteral(" keyboard hotkeys keybindings mouse held rings");
                bool keysFound = !query.isEmpty();
                Q_FOREACH (const QString &word, query.split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
                    keysFound = keysFound && KisStudioPicker::matchScore(word, keysWords) > 0;
                }
                if (keysFound) {
                    auto *keysButton = new QPushButton(i18nc("@action:button", "Keys and shortcuts"), fresh);
                    QObject::connect(keysButton, &QPushButton::clicked, q, [this]() { QTimer::singleShot(0, q, [this]() { choose(keysSection); }); });
                    fresh->box()->addWidget(keysButton, 0, Qt::AlignLeft);
                }
                std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) { return a.first > b.first; });
                Q_FOREACH (const auto &match, found) fresh->box()->addWidget(makeCard(*match.second, fresh, false, true));
            } else {
                QString heading;
                Q_FOREACH (const auto &match, found) {
                    if (match.second->section != heading) {
                        heading = match.second->section;
                        fresh->heading(sectionTitle(heading));
                    }
                    fresh->box()->addWidget(makeCard(*match.second, fresh, true));
                }
            }
            if (found.isEmpty() && fresh->box()->count() == 0) {
                fresh->box()->addWidget(dimLabel(shown == searchId ? i18nc("@info", "No setting is called that.")
                                                                   : i18nc("@info", "Everything is as it comes."), fresh));
            }
            rail->setCurrent(QString());
        } else {
            // the section's own cards first, then each group folded into it
            QStringList groups {shown};
            Q_FOREACH (const CardDef &def, allCards()) {
                if (!def.rare && shelfOf(def.section) == shown && !groups.contains(def.section)) groups << def.section;
            }
            Q_FOREACH (const QString &group, groups) {
                Q_FOREACH (const CardDef &def, allCards()) {
                    if (def.section == group && !def.rare) fresh->box()->addWidget(makeCard(def, fresh));
                }
            }
            rail->setCurrent(shown);
        }
        fresh->box()->addStretch(1);
        scroll->setWidget(fresh);
        page = fresh;
        if (kept > 0) {
            // a theme picked or a card moved further down keeps the page where it was
            scroll->verticalScrollBar()->setValue(kept);
            QTimer::singleShot(0, fresh, [this, kept]() { scroll->verticalScrollBar()->setValue(kept); });
        }
        updateFooter();
        q->reposition();
    }

    void showCard(const QString &cardId)
    {
        const CardDef *def = cardDef(cardId);
        if (!def) return;
        choose(def->section);
        if (!page) return;
        bool shown = false, whole = true;
        Q_FOREACH (Card *card, page->cards()) {
            if (card->def().id != cardId) continue;
            shown = true;
            whole = !card->hasRare();
        }
        if (!shown || !whole) {
            alone = cardId;
            rebuild();
        }
        Q_FOREACH (Card *card, page->cards()) {
            if (card->def().id != cardId) continue;
            // Once laid out
            QPointer<Card> guard = card;
            QTimer::singleShot(0, q, [this, guard]() {
                if (!guard) return;
                scroll->ensureWidgetVisible(guard, 0, 24);
                guard->flash();
            });
        }
    }

    // ---- Transferring settings

    void showPlan(const KisSettingsTransfer::Plan &plan, const QString &title, const QString &applyText,
                  std::function<void(const QVector<KisSettingsTransfer::Change> &, bool arrangement)> apply)
    {
        if (!plan.error.isEmpty()) {
            q->say(plan.error);
            return;
        }
        if (plan.changes.isEmpty() && plan.arrangement.isEmpty()) {
            q->say(i18nc("@info", "Nothing would change: they're the same already."));
            return;
        }
        delete review->layout();
        Q_FOREACH (QWidget *child, review->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) child->deleteLater();
        auto *layout = new QVBoxLayout(review);
        layout->setContentsMargins(0, 0, KisModernStyle::space1, 0);
        layout->addWidget(titleLabel(title, review));
        auto *list = new QScrollArea(review);
        list->setFrameShape(QFrame::NoFrame);
        list->setWidgetResizable(true);
        list->viewport()->setAutoFillBackground(false);
        auto *rows = new QWidget(list);
        rows->setAutoFillBackground(false);
        auto *rowsLayout = new QVBoxLayout(rows);
        rowsLayout->setContentsMargins(0, KisModernStyle::space1, 0, KisModernStyle::space1);
        QVector<QPair<QCheckBox *, KisSettingsTransfer::Change>> boxes;
        Q_FOREACH (const KisSettingsTransfer::Change &change, plan.changes) {
            const Setting *s = R::instance()->setting(change.id);
            if (!s) continue;
            auto *box = new QCheckBox(i18nc("@option:check a setting's change: name, from, to", "%1: %2 → %3", s->label,
                                            R::instance()->display(*s, change.from), R::instance()->display(*s, change.to)),
                                      rows);
            box->setChecked(true);
            rowsLayout->addWidget(box);
            boxes << qMakePair(box, change);
        }
        QCheckBox *arrangementBox = nullptr;
        if (!plan.arrangement.isEmpty()) {
            arrangementBox = new QCheckBox(i18nc("@option:check", "Panels, buttons, pinned items, curves and shortcuts, from the file"), rows);
            arrangementBox->setChecked(true);
            rowsLayout->addWidget(arrangementBox);
        }
        if (!plan.skipped.isEmpty()) {
            rowsLayout->addSpacing(8);
            rowsLayout->addWidget(dimLabel(i18nc("@info", "Left as they are:") + QStringLiteral("\n") + plan.skipped.join(QLatin1Char('\n')), rows));
        }
        rowsLayout->addStretch(1);
        list->setWidget(rows);
        layout->addWidget(list, 1);
        auto *buttons = new QHBoxLayout();
        buttons->addStretch(1);
        auto *cancel = new QPushButton(i18nc("@action:button", "Cancel"), review);
        auto *ok = new QPushButton(applyText, review);
        ok->setDefault(true);
        buttons->addWidget(cancel);
        buttons->addWidget(ok);
        layout->addLayout(buttons);
        QObject::connect(cancel, &QPushButton::clicked, review, [this]() { rebuild(); });
        QObject::connect(ok, &QPushButton::clicked, review, [boxes, arrangementBox, apply]() {
            QVector<KisSettingsTransfer::Change> chosen;
            for (const auto &box : boxes) {
                if (box.first->isChecked()) chosen << box.second;
            }
            apply(chosen, arrangementBox && arrangementBox->isChecked());
        });
        showInStack(review);
        rail->setCurrent(QString());
        // Hide the footer buttons so a click meant for Apply can't land on them
        footer->hide();
        undo->hide();
    }

    void applyHere(const QVector<KisSettingsTransfer::Change> &changes, const QByteArray &arrangement = QByteArray())
    {
        int applied = 0;
        Q_FOREACH (const KisSettingsTransfer::Change &change, changes) {
            if (R::instance()->setValue(change.id, change.to)) applied++;
        }
        R::instance()->flush();
        QString error;
        if (!arrangement.isEmpty() && !KisSettingsTransfer::applyArrangement(arrangement, &error)) {
            q->say(error);
        } else if (!arrangement.isEmpty()) {
            arrangementTaken = true;
            q->say(i18ncp("@info", "%1 setting changed. Panels, buttons and shortcuts follow at the next start.",
                          "%1 settings changed. Panels, buttons and shortcuts follow at the next start.", applied));
        } else {
            q->say(i18ncp("@info", "%1 setting changed.", "%1 settings changed.", applied));
        }
        rebuild();
        updateFooter();
    }

    /// Settings, panels, shortcuts, brushes and the other resources and their tags, in one file
    void backUpFile()
    {
        KoFileDialog dialog(q, KoFileDialog::SaveFile, QStringLiteral("StudioBackup"));
        dialog.setCaption(i18nc("@title:window", "Back Up"));
        dialog.setNameFilter(i18nc("file type", "Backup (*.zip)"));
        dialog.setDefaultDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/')
                             + KisSettingsTransfer::backupFileName());
        QString path = dialog.filename();
        if (path.isEmpty()) return;
        if (!path.endsWith(QLatin1String(".zip"), Qt::CaseInsensitive)) path += QStringLiteral(".zip");
        QString error;
        if (KisSettingsTransfer::backUp(path, &error)) {
            q->say(i18nc("@info", "Backed up to %1", QFileInfo(path).fileName()));
        } else {
            q->say(error);
        }
    }

    /// A backup's brushes and other resources that aren't here, then its settings as a plan to look over
    void restoreFile()
    {
        KoFileDialog dialog(q, KoFileDialog::OpenFile, QStringLiteral("StudioBackup"));
        dialog.setCaption(i18nc("@title:window", "Restore"));
        dialog.setNameFilter(i18nc("file type", "Backup or settings (*.zip *.json)"));
        const QString path = dialog.filename();
        if (path.isEmpty()) return;
        const KisSettingsTransfer::Plan plan = KisSettingsTransfer::planRestore(path);
        if (!plan.error.isEmpty()) {
            q->say(plan.error);
            return;
        }
        QString error;
        const int copied = KisSettingsTransfer::restoreResources(path, &error);
        if (copied > 0) {
            resourcesTaken = true;
            updateFooter();
        }
        showPlan(plan, i18nc("@title", "Restore from %1", QFileInfo(path).fileName()), i18nc("@action:button", "Restore"),
                 [this, plan](const QVector<KisSettingsTransfer::Change> &chosen, bool arrangement) {
                     applyHere(chosen, arrangement ? plan.arrangement : QByteArray());
                 });
    }

    /// A backup each day in a folder the user keeps safe (a synced drive); chosen again, it stops
    void dailyBackups()
    {
        if (!KisSettingsTransfer::backupFolder().isEmpty()) {
            KisSettingsTransfer::setBackupFolder(QString());
            q->say(i18nc("@info", "No more daily backups."));
            return;
        }
        KoFileDialog dialog(q, KoFileDialog::OpenDirectory, QStringLiteral("StudioBackupFolder"));
        dialog.setCaption(i18nc("@title:window", "Back Up Each Day To"));
        dialog.setDefaultDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
        const QString folder = dialog.filename();
        if (folder.isEmpty()) return;
        KisSettingsTransfer::setBackupFolder(folder);
        KisSettingsTransfer::backUpDaily();
        q->say(i18nc("@info", "Backed up each day to %1", QDir(folder).dirName()));
    }

    void fromKrita()
    {
        const KisSettingsTransfer::Plan plan = KisSettingsTransfer::planFromKrita();
        showPlan(plan, i18nc("@title", "Krita's settings, here"), i18nc("@action:button", "Take them"),
                 [this](const QVector<KisSettingsTransfer::Change> &chosen, bool) { applyHere(chosen); });
    }

    /// Krita's own brushes, patterns, palettes and bundles, copied here with their tags; they are read at the next start
    void brushesFromKrita()
    {
        QString error;
        const int copied = KisSettingsTransfer::takeKritaResources(&error);
        if (copied < 0) {
            q->say(error);
            return;
        }
        const int tagged = KisSettingsTransfer::takeKritaTags();
        if (copied == 0 && tagged == 0) {
            q->say(i18nc("@info", "Krita's brushes are all here already."));
        } else if (copied == 0) {
            q->say(i18nc("@info", "Took Krita's tags."));
        } else {
            q->say(tagged > 0 ? i18ncp("@info", "Took %1 file of Krita's brushes, patterns and palettes, and their tags.",
                                       "Took %1 files of Krita's brushes, patterns and palettes, and their tags.", copied)
                              : i18ncp("@info", "Took %1 file of Krita's brushes, patterns and palettes.",
                                       "Took %1 files of Krita's brushes, patterns and palettes.", copied));
            resourcesTaken = true;
            updateFooter();
        }
    }

    void moreMenu(QWidget *anchor)
    {
        QMenu menu(q);
        QAction *backUpAction = menu.addAction(i18nc("@action:inmenu", "Back up…"));
        QAction *restoreAction = menu.addAction(i18nc("@action:inmenu", "Restore…"));
        QAction *resetLayout = menu.addAction(i18nc("@action:inmenu", "Reset layout"));
        const QString folder = KisSettingsTransfer::backupFolder();
        QAction *daily = menu.addAction(folder.isEmpty() ? i18nc("@action:inmenu", "Back up each day to…")
                                                         : i18nc("@action:inmenu, %1 a folder", "Back up each day to %1", QDir(folder).dirName()));
        daily->setCheckable(true);
        daily->setChecked(!folder.isEmpty());
        if (!folder.isEmpty()) daily->setToolTip(QDir::toNativeSeparators(folder));
        QAction *from = nullptr;
        QAction *resources = nullptr;
        // Krita's settings and resources are only ever read
        const bool settings = !KisSettingsTransfer::kritaSettingsPath().isEmpty();
        const bool brushes = !KisSettingsTransfer::kritaResourcesPath().isEmpty();
        if (settings || brushes) menu.addSeparator();
        if (settings) from = menu.addAction(i18nc("@action:inmenu", "Take Krita's settings"));
        if (brushes) resources = menu.addAction(i18nc("@action:inmenu", "Take Krita's brushes"));
        QAction *chosen = menu.exec(anchor->mapToGlobal(QPoint(0, anchor->height())));
        if (!chosen) return;
        if (chosen == resetLayout) KisStudioLayout::resetArrangement();
        else if (chosen == backUpAction) backUpFile();
        else if (chosen == restoreAction) restoreFile();
        else if (chosen == daily) dailyBackups();
        else if (chosen == from) fromKrita();
        else if (chosen == resources) brushesFromKrita();
    }
};

KisStudioSettings::KisStudioSettings(KisMainWindow *mainWindow, QWidget *canvasArea)
    // Parented to the window rather than the canvas area, so it stays above the panels there, which raise themselves
    : QWidget(mainWindow)
    , d(new Private)
{
    d->q = this;
    d->mainWindow = mainWindow;
    d->area = canvasArea;
    setAttribute(Qt::WA_TranslucentBackground);
    setObjectName(QStringLiteral("studioSettings"));
    // Right clicks on its buttons open its own menus, not the shortcut cards
    setProperty("ownContextMenu", true);
    setFocusPolicy(Qt::StrongFocus);
    hide();

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(KisModernStyle::space2, KisModernStyle::space2, KisModernStyle::space2, KisModernStyle::space2);
    layout->setSpacing(KisModernStyle::space2);

    d->rail = new Rail(this);
    auto *railScroll = new QScrollArea(this);
    railScroll->setFrameShape(QFrame::NoFrame);
    railScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    railScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    railScroll->setWidgetResizable(true);
    railScroll->setFixedWidth(railWidth);
    railScroll->viewport()->setAutoFillBackground(false);
    railScroll->setWidget(d->rail);
    d->railScroll = railScroll;
    layout->addWidget(railScroll);
    d->rail->chosen = [this](const QString &id) { d->choose(id); };


    auto *body = new QVBoxLayout();
    body->setSpacing(KisModernStyle::space2);
    auto *header = new QHBoxLayout();
    header->setSpacing(KisModernStyle::space1);
    d->search = new QLineEdit(this);
    d->search->setPlaceholderText(i18nc("@info:placeholder", "Find a setting"));
    d->search->setClearButtonEnabled(true);
    d->search->setMinimumHeight(30);
    header->addWidget(d->search, 1);
    d->changedButton = new ChangedDot(this);
    header->addWidget(d->changedButton);
    auto *more = new QToolButton(this);
    more->setAutoRaise(true);
    more->setIcon(KisIconUtils::loadIcon(QStringLiteral("studio_more")));
    more->setToolTip(i18nc("@info:tooltip", "Export, import, Krita's settings"));
    header->addWidget(more);
    auto *close = new QToolButton(this);
    close->setAutoRaise(true);
    close->setIcon(KisIconUtils::loadIcon(QStringLiteral("studio_cancel")));
    close->setToolTip(i18nc("@info:tooltip", "Close (Esc)"));
    header->addWidget(close);
    body->addLayout(header);

    d->stack = new QStackedWidget(this);
    d->scroll = new QScrollArea(d->stack);
    d->scroll->setFrameShape(QFrame::NoFrame);
    // In a narrow window, what doesn't fit can still be scrolled to
    d->scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    d->scroll->setWidgetResizable(true);
    d->scroll->viewport()->setAutoFillBackground(false);
    d->stack->addWidget(d->scroll);
    d->keysHolder = new QWidget(d->stack);
    auto *keysLayout = new QVBoxLayout(d->keysHolder);
    keysLayout->setContentsMargins(0, 0, 0, 0);
    d->stack->addWidget(d->keysHolder);
    d->review = new QWidget(d->stack);
    d->stack->addWidget(d->review);
    body->addWidget(d->stack, 1);

    d->status = new QLabel(this);
    d->status->setWordWrap(true);
    d->status->hide();
    body->addWidget(d->status);
    d->statusTimer.setSingleShot(true);
    d->statusTimer.setInterval(6000);
    connect(&d->statusTimer, &QTimer::timeout, d->status, &QWidget::hide);

    auto *footer = new QHBoxLayout();
    d->footer = new QPushButton(KisIconUtils::loadIcon(QStringLiteral("studio_refresh")), i18nc("@action:button restart the app", "Restart"), this);
    d->footer->hide();
    connect(d->footer, &QPushButton::clicked, this, []() { KisSkissaUpdater::restart(); });
    footer->addWidget(d->footer, 0, Qt::AlignLeft);
    footer->addStretch(1);
    d->undo = new QPushButton(i18nc("@action:button undo the changes made since Settings opened", "Undo"), this);
    d->undo->setToolTip(i18nc("@info:tooltip", "Undo all changes since Settings opened"));
    footer->addWidget(d->undo, 0, Qt::AlignRight);
    body->addLayout(footer);
    layout->addLayout(body, 1);

    d->searchTimer = new QTimer(this);
    d->searchTimer->setSingleShot(true);
    d->searchTimer->setInterval(120);
    connect(d->searchTimer, &QTimer::timeout, this, [this]() { d->rebuild(); });
    connect(d->search, &QLineEdit::textChanged, this, [this](const QString &text) {
        d->alone.clear();
        // every match is built as a card: built once typing pauses, and at once when cleared
        if (text.trimmed().isEmpty()) d->rebuild();
        else d->searchTimer->start();
    });
    connect(d->changedButton, &QToolButton::toggled, this, [this](bool on) {
        d->showChanged = on;
        d->alone.clear();
        if (on && !d->search->text().isEmpty()) {
            const QSignalBlocker blocker(d->search);
            d->search->clear();
        }
        d->rebuild();
    });
    connect(more, &QToolButton::clicked, this, [this, more]() { d->moreMenu(more); });
    connect(close, &QToolButton::clicked, this, &QWidget::hide);
    connect(d->undo, &QPushButton::clicked, this, [this]() {
        R::instance()->restore(d->opened);
        R::instance()->flush();
        d->updateFooter();
    });

    // Update the footer once changes settle, not at every step of a drag
    d->refreshFooter.setSingleShot(true);
    d->refreshFooter.setInterval(60);
    connect(&d->refreshFooter, &QTimer::timeout, this, [this]() { d->updateFooter(); });
    connect(R::instance(), &R::valueChanged, this, [this]() {
        if (isVisible()) d->refreshFooter.start();
    });

    canvasArea->installEventFilter(this);
    KisStudioGlass::setSeeThrough(this, true);
    KisStudioGlass::setOverOverlays(this);
}

KisStudioSettings::~KisStudioSettings() = default;

void KisStudioSettings::setPlacement(std::function<QRect(const QSize &)> placement)
{
    d->placement = placement;
    if (isVisible()) reposition();
}

void KisStudioSettings::reposition()
{
    QWidget *area = d->area;
    if (!area || !parentWidget()) return;
    int width = railWidth + bodyWidth + 20;
    if (d->stack->currentWidget() == d->keysHolder && d->keys) {
        width = qMax(width, railWidth + qMax(d->keys->sizeHint().width(), d->keys->minimumSizeHint().width()) + 80);
    }
    const QSize wanted(width, area->height());
    const QRect inArea = d->placement ? d->placement(wanted) : QRect(area->width() - wanted.width() - 6, 6, wanted.width(), area->height() - 12);
    const QRect place(area->mapTo(parentWidget(), inArea.topLeft()), inArea.size());
    // Without room for the section names, show only their icons
    const bool compact = place.width() < d->rail->fullWidth() + bodyWidth + 20;
    d->rail->setCompact(compact);
    d->railScroll->setFixedWidth(d->rail->width());
    if (geometry() != place) setGeometry(place);
    KisStudioLayout::keepAbove(this, KisStudioLayout::Level::Front);
}

void KisStudioSettings::open(const QString &cardId)
{
    if (!isVisible()) {
        QWidget *focus = QApplication::focusWidget();
        d->focusBefore = focus && !isAncestorOf(focus) ? focus : nullptr;
        d->opened = R::instance()->snapshot();
        d->updateRail();
        d->rebuild();
        reposition();
        KisStudioMotion::showFaded(this);
        raise();
        d->updateFooter();
    }
    if (cardId == keysSection) {
        d->choose(keysSection);
    } else if (!cardId.isEmpty()) {
        d->showCard(currentCardId(cardId));
    } else {
        d->search->setFocus();
    }
}

void KisStudioSettings::say(const QString &text)
{
    d->status->setText(text);
    d->status->show();
    d->statusTimer.start();
}

QVector<KisStudioSettings::CardInfo> KisStudioSettings::cardInfos()
{
    QVector<CardInfo> infos;
    infos << CardInfo{keysSection, i18nc("find result", "Keys and shortcuts"), sectionTitle(keysSection),
                      QStringLiteral("keyboard hotkeys keybindings canvas input mouse pan zoom rotate held rings"), QString()};
    Q_FOREACH (const CardDef &card, allCards()) {
        QStringList words{card.aliases};
        Q_FOREACH (const QString &id, card.settings) {
            if (const Setting *s = R::instance()->setting(id)) words << s->label;
        }
        infos << CardInfo{card.id, card.title, sectionTitle(card.section), words.join(QLatin1Char(' ')), card.toggleId};
        if (!card.toggleId.isEmpty()) continue;
        // Each of its switches, findable by name and flippable from Find
        Q_FOREACH (const QString &id, card.settings) {
            const Setting *s = R::instance()->setting(id);
            if (s && s->kind == R::Kind::Toggle) infos << CardInfo{card.id, s->label, card.title, card.aliases, id};
        }
    }
    return infos;
}

bool KisStudioSettings::flip(const QString &settingId)
{
    const Setting *s = R::instance()->setting(settingId);
    if (!s || s->kind != R::Kind::Toggle) return false;
    const bool ok = R::instance()->setValue(settingId, !R::instance()->value(settingId).toBool());
    R::instance()->flush();
    return ok;
}

bool KisStudioSettings::event(QEvent *event)
{
    if (event->type() == QEvent::ApplicationPaletteChange && !d->paletteRebuildPending) {
        // Rebuild what was drawn in the old theme's colors (dimmed text, marks, icons); once for a burst of
        // changes (a lightness dragged)
        d->paletteRebuildPending = true;
        QTimer::singleShot(0, this, [this]() {
            d->paletteRebuildPending = false;
            d->footer->setIcon(KisIconUtils::loadIcon(QStringLiteral("studio_refresh")));
            d->updateRail();
            // in place, so what is dragged or glides there goes on
            if (d->page) followTheme(d->page);
            update();
        });
    }
    return QWidget::event(event);
}

bool KisStudioSettings::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == d->area && (event->type() == QEvent::Resize || event->type() == QEvent::Move) && isVisible()) reposition();
    return QWidget::eventFilter(watched, event);
}

void KisStudioSettings::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QPainterPath shape = KisStudioGlass::paint(painter, this, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 12);
    KisStudioGlass::paintBorder(painter, this, shape, ink(this, 0.12));
}

void KisStudioSettings::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        if (!d->search->text().isEmpty()) d->search->clear();
        else hide();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void KisStudioSettings::hideEvent(QHideEvent *event)
{
    // Return focus to where it was (usually the canvas) instead of the next widget in the window
    if (isAncestorOf(QApplication::focusWidget())) {
        QWidget *back = d->focusBefore;
        if (!back && d->mainWindow->activeView() && d->mainWindow->activeView()->canvasBase()) {
            back = d->mainWindow->activeView()->canvasBase()->canvasWidget();
        }
        if (back) back->setFocus(Qt::OtherFocusReason);
    }
    if (d->stack->currentWidget() == d->keysHolder) d->applyKeys();
    R::instance()->flush();
    QWidget::hideEvent(event);
}
