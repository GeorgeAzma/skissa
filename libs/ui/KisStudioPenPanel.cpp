/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioPenPanel.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QTabletEvent>
#include <QtMath>

#include <KSharedConfig>
#include <KConfigGroup>
#include <KoColor.h>
#include <KoColorSpaceConstants.h>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisModernStyle.h"
#include "KisSettingsRegistry.h"
#include "KisStudioBrushPicker.h"
#include "KisStudioFind.h"
#include "KisStudioGlass.h"
#include "KisViewManager.h"
#include "canvas/kis_canvas2.h"
#include "kis_canvas_resource_provider.h"
#include "kis_coordinates_converter.h"
#include "kis_image.h"
#include "kis_paint_device.h"
#include "kis_paintop_preset.h"
#include "kis_selection.h"
#include "widgets/KisStudioPopup.h"

namespace
{
const QString slotsKey = QStringLiteral("StudioRadialSlots");
const QString colorSlot = QStringLiteral("radial:color");
const QString recentSlot = QStringLiteral("radial:recent:");
constexpr int slotSize = 40;
constexpr int ringSlots = 9;
constexpr qreal ringRadius = 70;
constexpr qreal outerRadius = ringRadius + slotSize + KisModernStyle::space2;
/// Released this close to where it was pressed, the press was a tap
constexpr qreal hubRadius = 22;

/// The ring clockwise from the top, then the selection's commands above it
QStringList defaultSlots()
{
    return {colorSlot,
            QStringLiteral("action:edit_redo"),
            recentSlot + QStringLiteral("1"),
            recentSlot + QStringLiteral("2"),
            recentSlot + QStringLiteral("3"),
            recentSlot + QStringLiteral("4"),
            recentSlot + QStringLiteral("5"),
            QStringLiteral("slot:erase"),
            QStringLiteral("action:edit_undo"),
            QStringLiteral("action:invert_selection"),
            QStringLiteral("action:deselect"),
            QStringLiteral("action:clear")};
}

QStringList savedSlots()
{
    QStringList slotKeys = defaultSlots();
    const QStringList saved = KSharedConfig::openConfig()->group(QString()).readEntry(slotsKey, QStringList());
    for (int i = 0; i < qMin(saved.size(), slotKeys.size()); i++) {
        if (!saved[i].isEmpty()) slotKeys[i] = saved[i];
    }
    return slotKeys;
}

/// The ring, drawn and handled in one widget
class Ring : public QWidget
{
public:
    Ring(KisMainWindow *mainWindow, KisStudioPopup *popup)
        : QWidget(popup)
        , m_mainWindow(mainWindow)
        , m_popup(popup)
    {
        setMouseTracking(true);
    }

    /// When it opened, so the copy Windows makes of the opening pen press isn't taken as a press here
    QElapsedTimer opened;
    /// The middle of the ring, in this widget
    QPointF middle;

    /// Fills the slots for an opening: the color under the pointer, the recent brushes, whether there is a selection
    void prepare(const KoColor &sampled, bool sampledAny, bool selection)
    {
        m_slots = savedSlots();
        m_sampled = sampled;
        m_sampledAny = sampledAny;
        m_selection = selection;
        m_recent.clear();
        KisViewManager *view = m_mainWindow->viewManager();
        KisCanvasResourceProvider *resources = view ? view->canvasResourceProvider() : nullptr;
        const QString current = resources && resources->currentPreset() ? resources->currentPreset()->name() : QString();
        Q_FOREACH (const QString &brush, KisStudioBrushPicker::recentBrushes()) {
            if (brush != current) m_recent << brush;
        }
        m_pictures.clear();
        m_hover = -1;
        update();
    }

    int count() const
    {
        return m_selection ? m_slots.size() : ringSlots;
    }

    /// The slot nearest the pointer once it has left the middle, or -1
    int slotAt(const QPointF &pos) const
    {
        if (QLineF(pos, middle).length() < hubRadius) return -1;
        int nearest = -1;
        qreal best = 0;
        for (int i = 0; i < count(); i++) {
            if (keyOf(i).isEmpty()) continue;
            const qreal distance = QLineF(pos, centerOf(i)).length();
            if (nearest < 0 || distance < best) {
                nearest = i;
                best = distance;
            }
        }
        return nearest;
    }

    void hoverAt(const QPoint &global)
    {
        const int at = slotAt(mapFromGlobal(global));
        if (at == m_hover) return;
        m_hover = at;
        update();
    }

    /// The press that opened it ends: a drag picks the slot it went toward, a tap leaves the ring open
    void released(const QPoint &global)
    {
        const int at = slotAt(mapFromGlobal(global));
        if (at >= 0) use(at);
    }

protected:
    QPointF centerOf(int index) const
    {
        if (index < ringSlots) {
            const qreal angle = qDegreesToRadians(-90.0 + 360.0 * index / ringSlots);
            return middle + ringRadius * QPointF(qCos(angle), qSin(angle));
        }
        // the selection's commands in an arc over the top of the ring
        const qreal step = qRadiansToDegrees(2 * qAsin((slotSize + KisModernStyle::space1) / (2 * outerRadius)));
        const qreal angle = qDegreesToRadians(-90.0 + (index - ringSlots - (m_slots.size() - ringSlots - 1) / 2.0) * step);
        return middle + outerRadius * QPointF(qCos(angle), qSin(angle));
    }

    /// What the slot does now: a recent brush as that brush, nothing for one not there yet
    QString keyOf(int index) const
    {
        if (index < 0 || index >= m_slots.size()) return QString();
        const QString &key = m_slots[index];
        if (key.startsWith(recentSlot)) {
            const int nth = key.mid(recentSlot.size()).toInt() - 1;
            return nth >= 0 && nth < m_recent.size() ? QStringLiteral("brush:") + m_recent[nth] : QString();
        }
        if (key == colorSlot && !m_sampledAny) return QString();
        return key;
    }

    QString titleOf(const QString &key) const
    {
        if (key == colorSlot) return i18nc("@info the radial's color slot", "Color here");
        if (key.startsWith(QLatin1String("brush:"))) return KisStudioBrushPicker::title(key.mid(6));
        KisStudioFind::Item item;
        KisStudioFind *find = m_mainWindow->studioFind();
        return find && find->item(key, &item) ? item.title : QString();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QColor ink = palette().color(QPalette::Text);
        auto withAlpha = [](QColor color, qreal alpha) {
            color.setAlphaF(alpha);
            return color;
        };
        // where it was pressed
        painter.setPen(QPen(withAlpha(ink, 0.3), 1.5));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(middle, 3, 3);
        for (int i = 0; i < count(); i++) {
            const QString key = keyOf(i);
            const qreal size = i == m_hover ? slotSize + KisModernStyle::space1 : slotSize;
            const QRectF r(centerOf(i) - QPointF(size, size) / 2, QSizeF(size, size));
            const QPainterPath shape = KisModernStyle::squircle(r, size / 2);
            painter.setPen(Qt::NoPen);
            painter.setBrush(withAlpha(ink, key.isEmpty() ? 0.03 : i == m_hover ? 0.18 : 0.07));
            painter.drawPath(shape);
            if (key.isEmpty()) continue;
            if (key == colorSlot) {
                // a drop of the paint under the pointer
                painter.setPen(QPen(withAlpha(ink, 0.25), 1));
                painter.setBrush(m_sampled.toQColor());
                painter.drawEllipse(r.center(), size * 0.3, size * 0.3);
                continue;
            }
            if (key.startsWith(QLatin1String("brush:"))) {
                const QImage picture = pictureOf(key.mid(6));
                if (picture.isNull()) continue;
                painter.save();
                painter.setClipPath(shape);
                const qreal scale = qMax(r.width() / picture.width(), r.height() / picture.height());
                const QSizeF drawn = QSizeF(picture.size()) * scale;
                painter.drawImage(QRectF(r.center() - QPointF(drawn.width(), drawn.height()) / 2, drawn), picture);
                painter.restore();
                continue;
            }
            KisStudioFind::Item item;
            KisStudioFind *find = m_mainWindow->studioFind();
            if (find && find->item(key, &item)) {
                item.icon.paint(&painter, QRect(r.center().toPoint() - QPoint(11, 11), QSize(22, 22)));
            }
        }
        // the name of the slot the pointer is toward, in the middle
        const QString name = m_hover >= 0 ? titleOf(keyOf(m_hover)) : QString();
        if (!name.isEmpty()) {
            painter.setPen(ink);
            const QRectF text(middle - QPointF(ringRadius - slotSize / 2, 9) + QPointF(0, 18), QSizeF(2 * (ringRadius - slotSize / 2), 18));
            painter.drawText(text, Qt::AlignCenter, fontMetrics().elidedText(name, Qt::ElideRight, text.width()));
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        event->accept();
        // the copy of the pen press that opened it lands here
        if (opened.isValid() && opened.elapsed() < QApplication::doubleClickInterval()) return;
        const int at = slotAt(event->pos());
        if (event->button() == Qt::RightButton && at >= 0) menuFor(at, event->globalPos());
        else if (event->button() == Qt::LeftButton && at >= 0 && QLineF(event->pos(), centerOf(at)).length() <= slotSize) use(at);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int at = slotAt(event->pos());
        const int hover = at >= 0 && QLineF(event->pos(), centerOf(at)).length() <= slotSize ? at : -1;
        if (hover == m_hover) return;
        m_hover = hover;
        update();
    }

    void leaveEvent(QEvent *) override
    {
        m_hover = -1;
        update();
    }

private:
    QImage pictureOf(const QString &brush)
    {
        if (!m_pictures.contains(brush)) m_pictures.insert(brush, KisStudioBrushPicker::strokePicture(brush));
        return m_pictures.value(brush);
    }

    void menuFor(int index, const QPoint &global)
    {
        QMenu menu(this);
        QAction *change = menu.addAction(i18nc("@action:inmenu a slot of the right-click radial", "Change…"));
        QAction *reset = menu.addAction(i18nc("@action:inmenu a slot of the right-click radial", "Reset"));
        reset->setEnabled(m_slots[index] != defaultSlots().value(index));
        QAction *chosen = menu.exec(global);
        if (chosen == reset) {
            save(index, defaultSlots().value(index));
        } else if (chosen == change) {
            KisStudioFind *find = m_mainWindow->studioFind();
            if (!find) return;
            m_popup->hide();
            find->pick(i18nc("@info:placeholder", "Put in the radial"), [index](const QString &key) {
                if (!key.isEmpty()) save(index, key);
            });
        }
    }

    static void save(int index, const QString &key)
    {
        QStringList slotKeys = savedSlots();
        if (index < 0 || index >= slotKeys.size()) return;
        slotKeys[index] = key;
        KisSettingsRegistry::writeItems(slotsKey, slotKeys);
    }

    void use(int index)
    {
        const QString key = keyOf(index);
        m_popup->hide();
        if (key.isEmpty()) return;
        KisViewManager *view = m_mainWindow->viewManager();
        if (key == colorSlot) {
            if (view && view->canvasResourceProvider()) view->canvasResourceProvider()->setFGColor(m_sampled);
        } else if (key.startsWith(QLatin1String("brush:"))) {
            if (view) KisStudioBrushPicker::use(view, key.mid(6));
        } else if (KisStudioFind *find = m_mainWindow->studioFind()) {
            find->run(key);
        }
    }

    KisMainWindow *m_mainWindow {nullptr};
    KisStudioPopup *m_popup {nullptr};
    QStringList m_slots;
    QStringList m_recent;
    KoColor m_sampled;
    bool m_sampledAny {false};
    bool m_selection {false};
    QHash<QString, QImage> m_pictures;
    int m_hover {-1};
};

/// The ring's window: a round pane of glass
class Panel : public KisStudioPopup
{
public:
    explicit Panel(KisMainWindow *mainWindow)
        : KisStudioPopup(mainWindow)
    {
        ring = new Ring(mainWindow, this);
    }

    Ring *ring {nullptr};

    /// Opens with its middle at \p global, as big as its slots need
    void openAt(const QPoint &global, bool selection, QWidget *anchor)
    {
        const int margin = shadowMargin();
        const int half = qCeil((selection ? outerRadius : ringRadius) + slotSize / 2.0 + KisModernStyle::space3);
        setFixedSize(2 * (half + margin), 2 * (half + margin));
        ring->setGeometry(rect());
        popupAt(global - QPoint(half, half), anchor);
        // kept on screen near an edge, the middle stays where the pointer is
        ring->middle = QPointF(ring->mapFromGlobal(global));
        ring->opened.start();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const int margin = shadowMargin();
        const QRectF disc = QRectF(rect()).adjusted(margin, margin, -margin, -margin);
        const qreal radius = disc.width() / 2;
        if (margin) KisStudioGlass::paintShadow(painter, disc, radius, margin, 34, 4);
        const QPainterPath shape = KisStudioGlass::paint(painter, this, disc.adjusted(0.5, 0.5, -0.5, -0.5), radius);
        QColor border = palette().color(QPalette::WindowText);
        border.setAlphaF(0.08);
        KisStudioGlass::paintBorder(painter, this, shape, border);
    }
};
} // namespace

struct KisStudioPenPanel::Private {
    KisMainWindow *mainWindow {nullptr};
    QPointer<Panel> panel;
    /// The press that opened the ring is still down: moves aim, its release picks
    bool holding {false};
    /// The button of a pen press taken here: Windows sends a mouse press of its own after it, swallowed with its release
    Qt::MouseButton penPress {Qt::NoButton};
    QElapsedTimer penPressed;
    Qt::MouseButton eatRelease {Qt::NoButton};
};

KisStudioPenPanel::KisStudioPenPanel(KisMainWindow *mainWindow)
    : QObject(mainWindow)
    , d(new Private)
{
    d->mainWindow = mainWindow;
    qApp->installEventFilter(this);
}

KisStudioPenPanel::~KisStudioPenPanel()
{
    delete d->panel;
    delete d;
}

bool KisStudioPenPanel::eventFilter(QObject *watched, QEvent *event)
{
    const QEvent::Type type = event->type();
    if (d->holding) {
        Panel *panel = d->panel;
        if (!panel || !panel->isVisible()) {
            d->holding = false;
        } else if (type == QEvent::MouseMove || type == QEvent::TabletMove) {
            const QPoint global = type == QEvent::TabletMove ? static_cast<QTabletEvent *>(event)->globalPos()
                                                              : static_cast<QMouseEvent *>(event)->globalPos();
            panel->ring->hoverAt(global);
            return true;
        } else if (type == QEvent::MouseButtonRelease || type == QEvent::TabletRelease) {
            const bool tablet = type == QEvent::TabletRelease;
            const Qt::MouseButton button = tablet ? static_cast<QTabletEvent *>(event)->button() : static_cast<QMouseEvent *>(event)->button();
            if (button == Qt::RightButton) {
                d->holding = false;
                if (!tablet) d->eatRelease = Qt::NoButton;
                panel->ring->released(tablet ? static_cast<QTabletEvent *>(event)->globalPos() : static_cast<QMouseEvent *>(event)->globalPos());
                return true;
            }
        }
    }
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonRelease && type != QEvent::TabletPress
        && type != QEvent::MouseButtonDblClick) {
        return false;
    }
    if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick || type == QEvent::MouseButtonRelease) {
        const Qt::MouseButton button = static_cast<QMouseEvent *>(event)->button();
        if (type != QEvent::MouseButtonRelease && button == d->penPress) {
            d->penPress = Qt::NoButton;
            if (d->penPressed.elapsed() < QApplication::doubleClickInterval()) {
                d->eatRelease = button;
                return true;
            }
        }
        if (type == QEvent::MouseButtonRelease && button == d->eatRelease) {
            d->eatRelease = Qt::NoButton;
            return true;
        }
        if (type == QEvent::MouseButtonRelease) return false;
    }

    KisViewManager *view = d->mainWindow->viewManager();
    KisCanvas2 *canvas = view ? view->canvasBase() : nullptr;
    QWidget *canvasWidget = canvas ? canvas->canvasWidget() : nullptr;
    if (!canvasWidget || watched != canvasWidget) return false;

    QPoint global;
    QPointF local;
    Qt::MouseButton button;
    Qt::MouseButtons buttons;
    Qt::KeyboardModifiers modifiers;
    if (type == QEvent::TabletPress) {
        auto *tablet = static_cast<QTabletEvent *>(event);
        global = tablet->globalPos();
        local = tablet->posF();
        button = tablet->button();
        buttons = tablet->buttons();
        modifiers = tablet->modifiers();
    } else {
        auto *mouse = static_cast<QMouseEvent *>(event);
        // while the pen alone paints, the real mouse's right button is its own (KisShortcutMatcher), the pen's opens this
        if (mouse->source() == Qt::MouseEventNotSynthesized
            && KisSettingsRegistry::instance()->value(QStringLiteral("PenOnlyPaints")).toBool()) {
            return false;
        }
        global = mouse->globalPos();
        local = mouse->localPos();
        button = mouse->button();
        buttons = mouse->buttons();
        modifiers = mouse->modifiers();
    }
    // a right press with a painting tool, not while another button is down (painting)
    if (button != Qt::RightButton || buttons != Qt::RightButton || modifiers != Qt::NoModifier || !KisStudioBrushPicker::paintToolActive()) {
        return false;
    }
    // the image's color under the pointer, as it shows
    KoColor sampled;
    bool sampledAny = false;
    if (KisImageSP image = canvas->image()) {
        const QPoint pixel = canvas->coordinatesConverter()->widgetToImage(local).toPoint();
        if (image->bounds().contains(pixel)) {
            image->projection()->pixel(pixel.x(), pixel.y(), &sampled);
            sampled.setOpacity(OPACITY_OPAQUE_U8);
            sampledAny = true;
        }
    }
    const KisSelectionSP selection = view->selection();
    const bool hasSelection = selection && !selection->selectedExactRect().isEmpty();
    if (!d->panel) d->panel = new Panel(d->mainWindow);
    if (type == QEvent::TabletPress) {
        d->penPress = button;
        d->penPressed.start();
    }
    d->panel->ring->prepare(sampled, sampledAny, hasSelection);
    d->panel->openAt(global, hasSelection, canvasWidget);
    d->holding = true;
    return true;
}
