/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOLAYOUTPARTS_P_H
#define KISSTUDIOLAYOUTPARTS_P_H

#include "KisStudioReach.h"
#include "KisStudioLayout.h"
#include "KisStudioGlide.h"
#include "KisStudioGround.h"
#include "KisStudioTools.h"
#include "KisStudioTiles.h"

#include <KisSentenceCase.h>
#include <KisResourceItemChooser.h>
#include "KisColorDrop.h"

#include <memory>
#include <QScopedValueRollback>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <ksharedconfig.h>
#include <kconfiggroup.h>
#include <QAbstractButton>
#include <QTreeView>
#include <QListView>
#include <QAbstractItemView>
#include <QAction>
#include <QElapsedTimer>
#include <QApplication>
#include <QDockWidget>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QHash>
#include <QAbstractSpinBox>
#include <QCursor>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMdiArea>
#include <QMdiSubWindow>
#include <QActionEvent>
#include <QMenu>
#include <QMenuBar>
#include <QContextMenuEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScrollArea>
#include <QLabel>
#include <QScrollBar>
#include <QSet>
#include <QStatusBar>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QTabletEvent>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QWheelEvent>
#include <QWidgetAction>
#include <QScreen>
#include <QWindow>

#include <cmath>
#include <functional>
#include <limits>

#include <KoCanvasController.h>
#include <KoToolFactoryBase.h>
#include <KoToolManager.h>
#include <KoToolRegistry.h>
#include <filter/kis_filter.h>
#include <filter/kis_filter_configuration.h>
#include <kactioncollection.h>
#include <klocalizedstring.h>
#include <kxmlguifactory.h>

#include "KisDocument.h"
#include "KisMainWindow.h"
#include "KisModernStyle.h"
#include "KisResourceServerProvider.h"
#include "KisSettingsRegistry.h"
#include "KisSkissaUpdater.h"
#include "KisStudioBarButtons.h"
#include "KisStudioGroups.h"
#include "KisStudioItems.h"
#include "KisStudioBrushTweaks.h"
#include "KisSettingsTransfer.h"
#include "KisStudioBrushEditor.h"
#include "KisStudioMakeBrush.h"
#include "KisStudioBrushMemory.h"
#include "KisStudioBrushPicker.h"
#include "KisStudioCanvasHud.h"
#include "KisStudioRings.h"
#include "KisStudioColorPanel.h"
#include "KisStudioEffectOverlay.h"
#include "KisStudioEffectsPicker.h"
#include "KisStudioFind.h"
#include "KisStudioGlass.h"
#include "KisStudioItemCard.h"
#include "KisStudioEmptyStates.h"
#include "KisStudioMotion.h"
#include "KisStudioPanelPicker.h"
#include "KisStudioScrubber.h"
#include "KisStudioSettings.h"
#include "KisStudioSmoothing.h"
#include "KisStudioToolRail.h"
#include "KisStudioToolStrip.h"
#include "KisStudioPanelPages.h"
#include "KisStudioWindowDrag.h"
#include "KisStudioWindowFrame.h"
#include "KisTouchMode.h"
#include "KisView.h"
#include "KisViewManager.h"
#include "kis_node_manager.h"
#include <kis_image.h>
#include <kis_image_animation_interface.h>
#include <kis_layer.h>
#include <kis_paint_layer.h>
#include <QSharedPointer>
#include "KisWelcomePageWidget.h"
#include "KisStudioStartPage.h"
#include "widgets/KisStudioPopup.h"
#include "widgets/KisStudioColorField.h"
#include "canvas/kis_canvas2.h"
#include "canvas/kis_coordinates_converter.h"
#include "canvas/kis_canvas_controller.h"
#include "kis_canvas_resource_provider.h"
#include "kis_config.h"
#include "kis_filter_manager.h"
#include "kis_icon_utils.h"
#include "kis_paintop_box.h"
#include "kis_selection_actions_panel_button.h"
#include "kis_slider_spin_box.h"
#include "kis_workspace_resource.h"


// The Studio layout's keys, small helpers, grips, handles and chips; private to KisStudioLayout*.cpp

namespace KisStudioLayoutParts
{

/// Menu items only the classic layout has: toolbars, styles and themes of their own, a status bar, tiled windows; and
/// the resource database's explorer, a developer's tool; pinning to the timeline, which the timeline's own rows do; Krita's kinds of smoothing,
/// which are one amount here
inline const QStringList &classicOnlyActions()
{
    static const QStringList names = {QStringLiteral("options_configure_toolbars"), QStringLiteral("lock_toolbars"), QStringLiteral("dbexplorer"),
                                      QStringLiteral("toolbars_submenu_action"), QStringLiteral("style_menu"),
                                      QStringLiteral("theme_menu"), QStringLiteral("showStatusBar"), QStringLiteral("windows_tile"),
                                      QStringLiteral("windows_cascade"), QStringLiteral("windows_next"),
                                      QStringLiteral("windows_previous"), QStringLiteral("help_about_kde"), QStringLiteral("pin_to_timeline"),
                                      QStringLiteral("set_simple_brush_smoothing"), QStringLiteral("set_weighted_brush_smoothing")};
    return names;
}

/// Krita's color popups, bare squares of the retired color panels: the Studio's color picker does what they did
inline const QStringList &retiredColorPopups()
{
    static const QStringList names = {QStringLiteral("show_color_selector"), QStringLiteral("show_mypaint_shade_selector"),
                                      QStringLiteral("show_minimal_shade_selector"), QStringLiteral("show_color_history"),
                                      QStringLiteral("show_common_colors"), QStringLiteral("show_wg_color_selector"),
                                      QStringLiteral("show_wg_shade_selector"), QStringLiteral("show_wg_mypaint_selector"),
                                      QStringLiteral("show_wg_color_history")};
    return names;
}

/// Whether \p menu shows anything: a menu whose submenus are all empty (Scripts without scripts) leads nowhere
inline bool hasContent(const QMenu *menu)
{
    Q_FOREACH (QAction *action, menu->actions()) {
        if (!action->isVisible() || action->isSeparator()) continue;
        if (!action->menu() || hasContent(action->menu())) return true;
    }
    return false;
}

inline const QString toolBoxId = QStringLiteral("ToolBox");

inline const QString activeKey = QStringLiteral("StudioLayoutActive");
inline const QString panelsKey = QStringLiteral("StudioLayoutPanels");
inline const QString pinnedKey = QStringLiteral("StudioLayoutPinnedPanels");
/// Legacy key: the pinned panels on the left of the canvas, read when no panel side is saved
inline const QString leftKey = QStringLiteral("StudioLayoutLeftPanels");
/// A panel dropped this close to the canvas edge is pinned there
inline const int stripDropZone = 140;
/// Heights set by the handles between pinned panels, as "id=height" entries; the others fit their contents
inline const QString heightsKey = QStringLiteral("StudioLayoutPanelSizes");
inline const QString foldedKey = QStringLiteral("StudioLayoutFoldedPanels");
/// Pinned panels put away with their button, which stay away
inline const QString hiddenPinnedKey = QStringLiteral("StudioLayoutHiddenPanels");
inline const QString columnWidthKey = QStringLiteral("StudioLayoutPanelWidth");
/// The pinned panels docked on the far side of the canvas, away from the panel buttons
inline const QString farKey = QStringLiteral("StudioLayoutFarPanels");
inline const QString farWidthKey = QStringLiteral("StudioLayoutFarPanelWidth");
/// The pinned panels in floating groups of their own, as "id=group" entries (groups from 2 on)
inline const QString groupsKey = QStringLiteral("StudioLayoutPanelGroups");
/// The pinned panels in a lane of their group's other than the first, as "id=lane" entries
inline const QString lanesKey = QStringLiteral("StudioLayoutPanelLanes");
/// A floating group's own setting: Spot, Width or Side
inline QString groupKey(int group, const char *what)
{
    return QStringLiteral("StudioLayoutPanelGroup%1%2").arg(group).arg(QLatin1String(what));
}
/// "left" or "right"
inline const QString panelSideKey = QStringLiteral("StudioLayoutPanelSide");
inline const QString panelsHiddenKey = QStringLiteral("StudioLayoutPanelsTucked");
inline const QString topBarHiddenKey = QStringLiteral("StudioLayoutTopBarTucked");
/// Where each pill was dragged to: "across,down", as shares of the room it has (see shareOf()); across is from its own side
inline const QString panelSpotKey = QStringLiteral("StudioLayoutPanelSpot");
inline const QString farSpotKey = QStringLiteral("StudioLayoutFarPanelSpot");
inline const QString topBarSpotKey = QStringLiteral("StudioLayoutTopBarSpot");
inline const QString classicStateKey = QStringLiteral("StudioLayoutClassicState");

/// The arrangement as of the last step of the undo history (see KisStudioLayout::arrangementNow())
inline QString &committedStore()
{
    static QString committed;
    return committed;
}

/// Every window's layout: an undo of the arrangement arranges them all
inline QList<QPointer<KisStudioLayout>> &everyLayout()
{
    static QList<QPointer<KisStudioLayout>> layouts;
    return layouts;
}

/// Whether \p key holds part of the arrangement undone as one: not whether the Studio is on, the classic layout to go
/// back to, or the panel buttons (a setting of their own, written in the same step when a gesture changes them)
inline bool isArrangementKey(const QString &key)
{
    return key.startsWith(QLatin1String("StudioLayout")) && key != activeKey && key != classicStateKey && key != panelsKey;
}

/// The panels on the rail by default, what painting needs (the palette and History are one ⋯ away); the tool options
/// open from the tool chip instead
inline QStringList defaultRailPanels()
{
    return {
        QStringLiteral("KisLayerBox"),
        QStringLiteral("PresetDocker"),
        QStringLiteral("StudioColor"),
    };
}

inline QPoint globalMousePos(const QMouseEvent *event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return event->globalPosition().toPoint();
#else
    return event->globalPos();
#endif
}

inline QString railIconName(const QString &id)
{
    static const QHash<QString, QString> icons = {
        {QStringLiteral("KisLayerBox"), QStringLiteral("studio_layers")},
        {QStringLiteral("PresetDocker"), QStringLiteral("studio_brushes")},
        {QStringLiteral("StudioColor"), QStringLiteral("studio_color")},
        {QStringLiteral("ColorSelectorNg"), QStringLiteral("studio_color")},
        {QStringLiteral("WideGamutColorSelector"), QStringLiteral("studio_color")},
        {QStringLiteral("sharedtooldocker"), QStringLiteral("studio_tool_options")},
        {QStringLiteral("PaletteDocker"), QStringLiteral("studio_palette")},
        {QStringLiteral("History"), QStringLiteral("studio_history")},
        {QStringLiteral("RecorderDocker"), QStringLiteral("studio_timelapse")},
        {QStringLiteral("TimelineDocker"), QStringLiteral("studio_timeline")},
        {QStringLiteral("AnimationCurvesDocker"), QStringLiteral("studio_anim_curves")},
        {QStringLiteral("OnionSkinsDocker"), QStringLiteral("studio_onion")},
        {QStringLiteral("StoryboardDocker"), QStringLiteral("studio_storyboard")},
        {QStringLiteral("ArrangeDocker"), QStringLiteral("studio_arrange")},
        {QStringLiteral("ChannelDocker"), QStringLiteral("studio_channels")},
        {QStringLiteral("CompositionDocker"), QStringLiteral("studio_compositions")},
        {QStringLiteral("GridDocker"), QStringLiteral("studio_grid")},
        {QStringLiteral("HistogramDocker"), QStringLiteral("studio_histogram")},
        {QStringLiteral("LutDocker"), QStringLiteral("studio_lut")},
        {QStringLiteral("OverviewDocker"), QStringLiteral("studio_overview")},
        {QStringLiteral("ReferencesDocker"), QStringLiteral("studio_reference")},
        {QStringLiteral("PatternDocker"), QStringLiteral("studio_patterns")},
        {QStringLiteral("Snapshot"), QStringLiteral("studio_snapshots")},
        {QStringLiteral("SvgSymbolCollectionDocker"), QStringLiteral("studio_symbols")},
        {QStringLiteral("TextProperties"), QStringLiteral("studio_text_properties")},
    };
    // the further references panels, made by dragging a picture out of one
    if (id.startsWith(QLatin1String("ReferencesDocker"))) return QStringLiteral("studio_reference");
    return icons.value(id);
}

/**
 * A mark to drag something by. It shows while what it moves is pointed at (always in touch mode), so nothing
 * but the contents is seen at rest; its place stays.
 */
class MoveMark : public QWidget
{
public:
    explicit MoveMark(QWidget *parent)
        : QWidget(parent)
    {
        setSurface(parent);
    }

    /// What it moves, if that is more than its parent
    void setSurface(QWidget *surface)
    {
        if (surface == m_surface) return;
        if (m_surface) m_surface->removeEventFilter(this);
        m_surface = surface;
        if (surface) surface->installEventFilter(this);
        update();
    }

protected:
    bool isShown() const
    {
        return KisTouchMode::isActive() || underMouse() || (m_surface && m_surface->underMouse());
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_surface && (event->type() == QEvent::Enter || event->type() == QEvent::Leave)) update();
        return QWidget::eventFilter(watched, event);
    }

private:
    QPointer<QWidget> m_surface;
};

/// A panel's title bar: drag to move the panel, click to fold it, right-click to close it
class PanelGrip : public MoveMark
{
public:
    std::function<void(const QPoint &globalPos)> dragged;
    std::function<void(const QPoint &globalPos)> dropped;
    std::function<void()> closeRequested;
    std::function<void()> clicked;

    explicit PanelGrip(QWidget *parent) : MoveMark(parent)
    {
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::OpenHandCursor);
        setToolTip(i18nc("@info:tooltip a panel's title bar", "Drag: move\nClick: fold\nRight-click: close"));
        QObject::connect(KisTouchMode::instance(), &KisTouchMode::changed, this, [this]() { fit(); });
        fit();
    }

    /// A folded panel shows only this grip, with the panel's name
    void setFolded(bool folded, const QString &title)
    {
        m_folded = folded;
        m_title = title;
        setToolTip(folded ? i18nc("@info:tooltip a panel's title bar", "Drag: move\nClick: unfold\nRight-click: close")
                          : i18nc("@info:tooltip a panel's title bar", "Drag: move\nClick: fold\nRight-click: close"));
        fit();
        update();
    }
    bool isFolded() const { return m_folded; }

    /// The only panel of its group, whose grip moves and folds it: no bar of its own (but its name when folded).
    /// Hidden, a dock's title bar would still keep its room.
    bool isAlone() const { return m_alone; }
    void setAlone(bool alone)
    {
        if (alone == m_alone) return;
        m_alone = alone;
        fit();
        update();
    }

    // its height is fixed (see fit()), and right after it shows again its geometry may not be yet
    QSize sizeHint() const override { return QSize(40, minimumHeight()); }

protected:
    void fit()
    {
        // taller in touch mode, for fingers
        const bool touch = KisTouchMode::isActive();
        setFixedHeight(m_folded ? (touch ? 32 : 22) : m_alone ? 0 : (touch ? 22 : 10));
        auto *dock = qobject_cast<QDockWidget *>(parentWidget());
        if (m_folded && dock) dock->setMaximumHeight(height());
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor ink = palette().color(QPalette::WindowText);
        if (m_folded) {
            ink.setAlphaF(underMouse() ? 0.85 : 0.6);
            QFont font = this->font();
            font.setPointSizeF(font.pointSizeF() * 0.9);
            painter.setFont(font);
            painter.setPen(ink);
            painter.drawText(rect().adjusted(10, 0, -10, 0), Qt::AlignLeft | Qt::AlignVCenter,
                             QFontMetrics(font).elidedText(m_title, Qt::ElideRight, width() - 20));
            return;
        }
        if (!m_dragging && !isShown()) return;
        ink.setAlphaF(m_dragging ? 0.6 : underMouse() ? 0.4 : 0.2);
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        const QRectF pill(width() / 2.0 - 14, height() / 2.0 - 1.5, 28, 3);
        painter.drawPath(KisModernStyle::squircle(pill, 1.5));
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            m_pressPos = globalMousePos(event);
            m_pressed = true;
        }
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!(event->buttons() & Qt::LeftButton)) return;
        const QPoint pos = globalMousePos(event);
        if (!m_dragging && (pos - m_pressPos).manhattanLength() >= KisModernStyle::dragDistance(event)) {
            m_dragging = true;
            setCursor(Qt::ClosedHandCursor);
            update();
        }
        if (m_dragging && dragged) dragged(pos);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const bool wasPressed = m_pressed;
        m_pressed = false;
        if (!m_dragging) {
            // a click only if released over the grip; a long press can end far away
            if (wasPressed && event->button() == Qt::LeftButton && rect().contains(event->pos()) && clicked) {
                QTimer::singleShot(0, this, [this]() { if (clicked) clicked(); });
            }
            return;
        }
        m_dragging = false;
        setCursor(Qt::OpenHandCursor);
        update();
        if (dropped) dropped(globalMousePos(event));
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->accept();
        // deferred: closing rearranges the panel and its grip
        if (closeRequested) QTimer::singleShot(0, this, [this]() { if (closeRequested) closeRequested(); });
    }

private:
    QPoint m_pressPos;
    bool m_pressed {false};
    bool m_dragging {false};
    bool m_folded {false};
    bool m_alone {false};
    QString m_title;
};

/// Where a dragged panel would land: in the column, or onto the canvas if \c column is false
struct PanelDrop {
    bool column {false};
    /// The group it goes into: 0 the column with the panel buttons, 1 the one across the canvas, then floating ones
    int group {0};
    /// Into a new floating group at \c place (canvas area coordinates)
    bool fresh {false};
    QRect place;
    /// The lane it goes into, left to right; a new one there if \c newLane
    int lane {0};
    bool newLane {false};
    QString before;      ///< the panel it goes above; empty for the bottom
    QRect indicator;     ///< in main window coordinates
    QObject *tabs {nullptr}; ///< a panel's own tabs it joins (the references'), which take it at the drop's point
};

/// The active tool's name and icon at the start of the top bar; a click opens its options
class ToolChip : public QToolButton
{
public:
    /// What fills the chip from its left (the brush's smoothing), 0 to 1; -1: nothing, and the chip isn't dragged
    std::function<qreal()> amount;
    std::function<void(qreal)> setAmount;
    /// The amount as shown while dragged
    std::function<QString()> amountText;
    std::function<void()> resetAmount;
    /// A click on the chip's picture (the brush's): its own, not the chip's
    std::function<void()> pictureClicked;

    explicit ToolChip(QWidget *parent)
        : QToolButton(parent)
    {
        setObjectName(QStringLiteral("studioToolChip"));
        setAutoRaise(true);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
        setToolTip(i18nc("@info:tooltip", "Tool options"));
    }

    QSize sizeHint() const override
    {
        const int icon = iconSize().width();
        // measured without the '&' mnemonic the accelerator manager adds
        const QString label = QString(text()).remove(QLatin1Char('&'));
        int textWidth = fontMetrics().horizontalAdvance(label);
        // room for the smoothing while it is dragged, at its widest
        if (amount && amount() >= 0) textWidth = qMax(textWidth, fontMetrics().horizontalAdvance(scrubText(QStringLiteral("100%"))));
        return QSize(padding + icon + gap + textWidth + padding, qMax(28, icon + 8));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QStylePainter painter(this);
        QStyleOptionToolButton option;
        initStyleOption(&option);
        if (option.state & (QStyle::State_MouseOver | QStyle::State_Sunken | QStyle::State_On)) {
            painter.drawPrimitive(QStyle::PE_PanelButtonTool, option);
        }
        const qreal filled = amount ? amount() : -1;
        if (filled > 0) {
            // the smoothing, as layer opacity fills its row
            painter.save();
            painter.setRenderHint(QPainter::Antialiasing, true);
            const QRectF box = QRectF(rect()).adjusted(1, 3, -1, -3);
            painter.setClipPath(KisModernStyle::squircle(box, KisModernStyle::cornerRadius));
            QColor fill = palette().color(QPalette::ButtonText);
            fill.setAlphaF(m_scrubbing ? 0.2 : 0.11);
            painter.fillRect(QRectF(box.left(), box.top(), box.width() * filled, box.height()), fill);
            painter.restore();
        }

        const int icon = iconSize().width();
        QRect area = rect().adjusted(padding, 0, -padding, 0);
        this->icon().paint(&painter, QRect(area.left(), (height() - icon) / 2, icon, icon));
        area.setLeft(area.left() + icon + gap);
        painter.setPen(palette().color(QPalette::ButtonText));
        const QString shown = m_scrubbing && amountText ? scrubText(amountText()) : text();
        painter.drawText(area, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextHideMnemonic, fontMetrics().elidedText(shown, Qt::ElideRight, area.width()));
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        m_scrubbing = false;
        m_scrubbedThisPress = false;
        m_pressX = event->pos().x();
        m_onPicture = pictureClicked && event->button() == Qt::LeftButton && event->pos().x() < padding + iconSize().width() + gap / 2;
        if (m_onPicture) {
            event->accept();
            return;
        }
        QToolButton::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_onPicture) {
            event->accept();
            return;
        }
        const bool scrubbable = amount && setAmount && amount() >= 0;
        if (scrubbable && (event->buttons() & Qt::LeftButton)) {
            const bool fine = event->modifiers() & Qt::ShiftModifier;
            if (!m_scrubbing && qAbs(event->pos().x() - m_pressX) > KisModernStyle::dragDistance(event)) {
                // dragged sideways: the smoothing, not a click
                m_scrubbing = true;
                m_scrubbedThisPress = true;
                setDown(false);
                m_fine = !fine;
            }
            if (m_scrubbing) {
                if (fine != m_fine) {
                    // Shift held or let go: on from here, finer or not
                    m_fine = fine;
                    m_pressX = event->pos().x();
                    m_pressAmount = amount();
                }
                // the fill's edge follows the pointer, as a drawn bar's does; Shift a quarter as fast
                const qreal span = qMax(1, width() - 2) * (fine ? 4.0 : 1.0);
                setAmount(qBound(0.0, m_pressAmount + (event->pos().x() - m_pressX) / span, 1.0));
                update();
                event->accept();
                return;
            }
        }
        QToolButton::mouseMoveEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_onPicture) {
            m_onPicture = false;
            event->accept();
            if (rect().contains(event->pos()) && pictureClicked) pictureClicked();
            return;
        }
        if (m_scrubbing) {
            m_scrubbing = false;
            setDown(false);
            update();
            event->accept();
            return;
        }
        QToolButton::mouseReleaseEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        // a release that went to a popup closing under the press
        if (m_scrubbing && !(QGuiApplication::mouseButtons() & Qt::LeftButton)) {
            m_scrubbing = false;
            setDown(false);
            update();
        }
        QToolButton::leaveEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        // right click: the smoothing back to its default; not a finger held still after a drag
        if (amount && resetAmount && amount() >= 0 && !m_scrubbedThisPress) {
            resetAmount();
            update();
        }
        event->accept();
    }

private:
    static QString scrubText(const QString &value)
    {
        return i18nc("the brush chip while the steadiness of its line is dragged, e.g. Steady 50%", "Steady %1", value);
    }

    bool m_scrubbing {false};
    bool m_onPicture {false};
    bool m_scrubbedThisPress {false};
    bool m_fine {false};
    int m_pressX {0};
    qreal m_pressAmount {0.0};

    static constexpr int padding = 8;
    static constexpr int gap = 6;
};

/// The arc in a corner of \p box that can be pulled, on its \p right and \p below or the other sides
inline void paintCornerMark(QPainter &painter, const QRectF &box, qreal round, bool right, bool below, QColor ink)
{
    ink.setAlphaF(0.4);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(ink, 2, Qt::SolidLine, Qt::RoundCap));
    painter.setBrush(Qt::NoBrush);
    const QRectF circle(right ? box.right() - 2 * round : box.left(), below ? box.bottom() - 2 * round : box.top(), 2 * round, 2 * round);
    painter.drawArc(circle, (below ? (right ? 270 : 180) : (right ? 0 : 90)) * 16, 90 * 16);
}

/// Whether the timeline is open for an image, on the image
const char *const timelineShownProperty = "studioTimelineShown";
/// Canvas area properties: how far the pinned panels and top pills cover its edges
const char *const leftInsetProperty = "studioCanvasLeftInset";
const char *const rightInsetProperty = "studioCanvasRightInset";
const char *const topInsetProperty = "studioCanvasTopInset";
const char *const bottomInsetProperty = "studioCanvasBottomInset";
/// Set on widgets whose empty space drags the window, like a title bar
const char *const captionProperty = "studioCaption";

inline QMargins canvasInsets(const QWidget *canvasArea)
{
    if (!canvasArea) return QMargins();
    return QMargins(canvasArea->property(leftInsetProperty).toInt(), canvasArea->property(topInsetProperty).toInt(),
                    canvasArea->property(rightInsetProperty).toInt(), canvasArea->property(bottomInsetProperty).toInt());
}

/**
 * How much more room the canvas area would have with the window filling its screen. Places are shares of
 * that room, so a smaller window keeps each pill as far from its nearer edge as it is there (see offsetOf()).
 */
inline QSize roomGrowth(const QWidget *widget)
{
    // not by the window's state: a resize arrives before its new state
    const QWidget *window = widget ? widget->window() : nullptr;
    if (!window || !window->screen()) return QSize();
    // the timeline takes from it too: what it doesn't reach stays where it is
    const int timeline = widget->property("studioTimelineReach").toInt();
    return window->screen()->availableGeometry().size() - window->size() + QSize(0, timeline);
}

/**
 * The pointer's speed over the last moments of a drag; while it creeps, nothing snaps. Kept as it was once the pointer
 * rests, so a drag stopped to be let go is judged by how it came.
 */
class DragPace
{
public:
    void start()
    {
        m_trail.clear();
        m_slow = false;
    }

    void follow(const QPoint &global)
    {
        if (!m_clock.isValid()) m_clock.start();
        const qint64 now = m_clock.elapsed();
        m_trail.append({now, global});
        while (m_trail.size() > 2 && now - m_trail[1].first > 200) m_trail.removeFirst();
        const qint64 span = now - m_trail.first().first;
        if (span < 60) return;
        qreal path = 0;
        for (int i = 1; i < m_trail.size(); i++) {
            const QPoint step = m_trail[i].second - m_trail[i - 1].second;
            path += std::hypot(step.x(), step.y());
        }
        // pixels per millisecond: a creep is under about 100 px a second, a reach over 200
        const qreal speed = path / span;
        if (speed < 0.10) m_slow = true;
        else if (speed > 0.20) m_slow = false;
    }

    bool isSlow() const { return m_slow; }

private:
    QElapsedTimer m_clock;
    QVector<QPair<qint64, QPoint>> m_trail; ///< where the pointer was, by time
    bool m_slow {false};
};

/// Shows where something dragged would land: a bar between things, or the box it would take
class DropMark : public QWidget
{
public:
    explicit DropMark(QWidget *parent)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
    }

    void showAt(const QRect &rect)
    {
        // from place to place it glides; one that follows the pointer stays with it
        KisStudioGlide::of(this)->goTo(rect, !isVisible() || rect.size() == KisStudioGlide::of(this)->targetRect().size());
        show();
        KisStudioLayout::keepAbove(this, KisStudioLayout::Level::Held);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        if (qMin(width(), height()) <= KisModernStyle::space1) {
            // in the ink with an edge of its opposite: it lies over any picture
            const qreal round = qMin(width(), height()) / 2.0;
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(QPen(palette().color(QPalette::Window), 1));
            painter.setBrush(palette().color(QPalette::WindowText));
            painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), round, round);
            return;
        }
        painter.setRenderHint(QPainter::Antialiasing);
        QColor ink = palette().color(QPalette::WindowText);
        ink.setAlphaF(0.6);
        painter.setPen(QPen(ink, KisModernStyle::hairline));
        ink.setAlphaF(0.12);
        painter.setBrush(ink);
        painter.drawPath(KisModernStyle::squircle(QRectF(rect()).adjusted(1, 1, -1, -1), KisModernStyle::panelRadius));
    }
};

/// A panel dragged by its title bar, as it looks, held where it was taken
class PanelPicture : public QWidget
{
public:
    PanelPicture(QWidget *window, QDockWidget *panel, const QPoint &global)
        : QWidget(window)
        , m_panel(panel)
        , m_picture(panel->grab())
        , m_hold(panel->mapFromGlobal(global))
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        resize(panel->size());
        moveTo(global);
        show();
        KisStudioLayout::keepAbove(this, KisStudioLayout::Level::Held);
        KisStudioMotion::makeClear(panel);
    }
    ~PanelPicture() override { KisStudioMotion::makeWhole(m_panel); }

    /// Where in the panel it is held
    QPoint hold() const { return m_hold; }
    void moveTo(const QPoint &global) { move(parentWidget()->mapFromGlobal(global) - m_hold); }

    /// Let go: goes where the panel lands, making way for it (\p at in the window's coordinates; none: where it is)
    void land(const QRect &at)
    {
        if (at.isValid()) KisStudioGlide::of(this)->goTo(at);
        KisStudioMotion::makeWhole(m_panel);
        KisStudioMotion::hideFaded(this, [this]() {
            hide();
            deleteLater();
        });
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setOpacity(0.85);
        painter.setClipPath(KisModernStyle::squircle(QRectF(rect()), KisModernStyle::cardRadius));
        painter.fillRect(rect(), palette().color(QPalette::Window));
        painter.drawPixmap(0, 0, m_picture);
    }

private:
    QPointer<QDockWidget> m_panel;
    QPixmap m_picture;
    QPoint m_hold;
};

/// The share of the room at \p offset, measured from the nearer edge in a room \p grown larger (see roomGrowth())
inline qreal shareAt(int offset, int room, int grown = 0)
{
    if (room <= 0) return 0;
    if (qAbs(2 * offset - room) <= 1) return 0.5;
    const int whole = room + grown;
    if (grown == 0 || whole <= 0) return qBound(0.0, qreal(offset) / room, 1.0);
    if (2 * offset < room) return qBound(0.0, qreal(offset) / whole, 0.499);
    return qBound(0.501, 1 - qreal(room - offset) / whole, 1.0);
}

/**
 * Where a pill that can be dragged anywhere sits along one axis: the share of the room it can move in,
 * 0 against the near edge and 1 against the far one. Dropped near an edge or the middle, it is caught
 * there (so corners are easy to hit), and it stays there as the window changes size; elsewhere it keeps
 * its distance from the nearer edge.
 */
inline qreal shareOf(int offset, int room, int grown = 0)
{
    const int snap = snapReach();
    if (room <= 0 || offset < snap) return 0;
    if (offset > room - snap) return 1;
    if (qAbs(offset - room / 2) < snap) return 0.5;
    return shareAt(offset, room, grown);
}

inline int offsetOf(qreal share, int room, int grown = 0)
{
    share = qBound(0.0, share, 1.0);
    room = qMax(0, room);
    if (grown == 0 || share <= 0 || share >= 1 || share == 0.5) return qRound(share * room);
    const int whole = qMax(0, room + grown);
    const int offset = share < 0.5 ? qRound(share * whole) : room - qRound((1 - share) * whole);
    return qBound(0, offset, room);
}

/// A pill's place as "across,down" shares (see shareOf())
inline QPointF readSpot(const QString &key)
{
    const QStringList parts = KisConfig(true).readEntry<QString>(key, QString()).split(QLatin1Char(','));
    if (parts.size() < 2) return QPointF();
    return QPointF(qBound(0.0, parts[0].toDouble(), 1.0), qBound(0.0, parts[1].toDouble(), 1.0));
}

/// In place of that height: docked, it fills its side of the window between the bars along the top and bottom
constexpr int fillsSide = -1;
/// As that height: docked, all of its side the bars leave free
constexpr int wholeSide = 1 << 20;

/// The height a group of panels had when its place was taken, written after its spot; 0 if not
inline int readSpotHeight(const QString &key)
{
    const QStringList parts = KisConfig(true).readEntry<QString>(key, QString()).split(QLatin1Char(','));
    return parts.size() >= 3 ? qMax(fillsSide, parts[2].toInt()) : 0;
}

/// Whether that height was given to a docked group, rather than its panels'
inline bool readSpotGiven(const QString &key)
{
    return KisConfig(true).readEntry<QString>(key, QString()).split(QLatin1Char(',')).value(3) == QLatin1String("1");
}

/// \p height: the height of a group of panels when its place was taken, so a folded one keeps its top; \p given: see readSpotGiven()
inline void writeSpot(const QString &key, const QPointF &spot, int height = 0, bool given = false)
{
    QString value = QString::number(spot.x()) + QLatin1Char(',') + QString::number(spot.y());
    if (height != 0) value += QLatin1Char(',') + QString::number(height);
    if (height != 0 && given) value += QLatin1String(",1");
    KisSettingsRegistry::writeLater(key, value);
}

/// How far the pinned panels' pill reaches in from the left and right edges, even when only its strip shows
const char *const leftPillProperty = "studioPanelPillLeft";
const char *const rightPillProperty = "studioPanelPillRight";

/// Paints \p widget as glass with a rim of opacity \p rim
inline void paintGlass(QPainter &painter, QWidget *widget, qreal radius, qreal rim)
{
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QPainterPath shape = KisStudioGlass::paint(painter, widget, QRectF(widget->rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius);
    QColor border = widget->palette().color(QPalette::WindowText);
    border.setAlphaF(rim);
    KisStudioGlass::paintBorder(painter, widget, shape, border);
    KisStudioGround::paintDocks(painter, widget);
}

/// Six dots to drag a pill or rail by; mouse events go to the parent
class DragGrip : public MoveMark
{
public:
    /// A right click on it; without one the parent gets it
    std::function<void()> rightClicked;

    explicit DragGrip(QWidget *parent)
        : MoveMark(parent)
    {
        setCursor(Qt::OpenHandCursor);
        setFixedHeight(14);
        setToolTip(i18nc("@info:tooltip", "Drag: move"));
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (!isShown()) return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor ink = palette().color(QPalette::WindowText);
        ink.setAlphaF(underMouse() ? 0.6 : 0.3);
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        // three along the longer side, two across, each centred on a pixel so none blurs
        const bool upright = height() > width();
        const int along = 3, across = 2;
        const qreal pitch = 5.0;
        const qreal ratio = devicePixelRatioF();
        const QPointF center = QRectF(rect()).center();
        for (int i = 0; i < along; i++) {
            for (int j = 0; j < across; j++) {
                const qreal a = (i - (along - 1) / 2.0) * pitch;
                const qreal b = (j - (across - 1) / 2.0) * pitch;
                QPointF dot = center + (upright ? QPointF(b, a) : QPointF(a, b));
                dot = QPointF((std::floor(dot.x() * ratio) + 0.5) / ratio, (std::floor(dot.y() * ratio) + 0.5) / ratio);
                painter.drawEllipse(dot, 1.3, 1.3);
            }
        }
    }

    void enterEvent(QEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        if (!rightClicked) {
            event->ignore();
            return;
        }
        event->accept();
        // deferred: what it does may rearrange or remove the grip
        QTimer::singleShot(0, this, [this]() { if (rightClicked) rightClicked(); });
    }
};

/// The top bar's grip: dragging moves the bar, a tap tucks it away
class TopGrip : public DragGrip
{
public:
    std::function<void()> tapped;
    std::function<void(const QPoint &globalPos)> pressed;
    std::function<void(const QPoint &globalPos)> dragged;
    std::function<void()> dropped;

    using DragGrip::DragGrip;

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) {
            DragGrip::mousePressEvent(event);
            return;
        }
        m_pressPos = globalMousePos(event);
        m_pressed = true;
        m_dragging = false;
        if (pressed) pressed(m_pressPos);
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_pressed || !(event->buttons() & Qt::LeftButton)) return;
        const QPoint pos = globalMousePos(event);
        if (!m_dragging && (pos - m_pressPos).manhattanLength() < KisModernStyle::dragDistance(event)) return;
        m_dragging = true;
        setCursor(Qt::ClosedHandCursor);
        if (dragged) dragged(pos);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!m_pressed || event->button() != Qt::LeftButton) return;
        m_pressed = false;
        if (m_dragging) {
            m_dragging = false;
            setCursor(Qt::OpenHandCursor);
            if (dropped) dropped();
            return;
        }
        if (rect().contains(event->pos()) && tapped) tapped();
    }

private:
    QPoint m_pressPos;
    bool m_pressed {false};
    bool m_dragging {false};
};

/// One of the things side by side (or stacked) that a line between them resizes
struct LineShare {
    int size {0};
    int minimum {0};
    int maximum {0};
};

/**
 * The sizes once line \p line (the one after that share; -1 the near edge, the last share's the far edge) is moved
 * \p by from where \p start had it. The line follows the pointer and nothing else moves: what one side gains the
 * other gives, the nearest first, and only an edge, or a line with no more to take, makes the whole larger or
 * smaller, by \p room at most. \p farStays: it is the far edge that stays then, not the near one.
 */
inline QVector<int> movedLine(const QVector<LineShare> &start, int line, int by, int room, bool farStays)
{
    const int count = start.size();
    QVector<int> sizes;
    for (const LineShare &share : start) sizes << share.size;
    auto take = [&](int from, int step, int amount) {
        int taken = 0;
        for (int i = from; i >= 0 && i < count && taken < amount; i += step) {
            const int part = qBound(0, sizes[i] - start[i].minimum, amount - taken);
            sizes[i] -= part;
            taken += part;
        }
        return taken;
    };
    auto give = [&](int from, int step, int amount) {
        for (int i = from; i >= 0 && i < count && amount > 0; i += step) {
            const int part = qBound(0, start[i].maximum - sizes[i], amount);
            sizes[i] += part;
            amount -= part;
        }
    };
    auto grown = [room](int extra) { return qBound(0, extra, qMax(0, room)); };
    if (line < 0) {
        if (by < 0) give(0, 1, grown(-by));
        else take(0, 1, by);
    } else if (line >= count - 1) {
        if (by > 0) give(count - 1, -1, grown(by));
        else take(count - 1, -1, -by);
    } else if (by > 0) {
        const int taken = take(line + 1, 1, by);
        give(line, -1, taken + (farStays ? 0 : grown(by - taken)));
    } else {
        const int taken = take(line, -1, -by);
        give(line + 1, 1, taken + (farStays ? grown(-by - taken) : 0));
    }
    return sizes;
}

/// The handle of a line that can be dragged, shown only near the pointer: short and soft, at \p at along it
inline void paintLineMark(QPainter &painter, const QWidget *line, bool upright, int at, bool pressed)
{
    const int along = upright ? line->height() : line->width();
    const qreal length = qMin(48, along - 2 * KisModernStyle::space1);
    const qreal thick = 3;
    if (length <= thick) return;
    const qreal start = qBound<qreal>(KisModernStyle::space1, at - length / 2, along - KisModernStyle::space1 - length);
    const qreal across = ((upright ? line->width() : line->height()) - thick) / 2;
    QColor ink = line->palette().color(QPalette::WindowText);
    ink.setAlphaF(pressed ? 0.5 : 0.28);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(ink);
    painter.drawRoundedRect(upright ? QRectF(across, start, thick, length) : QRectF(start, across, length, thick), thick / 2, thick / 2);
}

/// Drags the edges of something in \c edges: a line under a panel, or an edge or a corner of a group
class SizeHandle : public QWidget
{
public:
    /// How far a corner reaches along its two edges
    static constexpr int cornerReach = 24;

    std::function<void()> pressed;
    /// Moved \p by since the press; \p done on release
    std::function<void(const QPoint &by, bool done)> dragged;
    std::function<void()> tapped;
    /// A right click
    std::function<void()> reset;

    SizeHandle(QWidget *parent, Qt::Edges edges)
        : QWidget(parent)
        , m_edges(edges)
    {
        setAttribute(Qt::WA_Hover);
        setAttribute(Qt::WA_NoSystemBackground);
        const bool across = edges & (Qt::LeftEdge | Qt::RightEdge);
        const bool down = edges & (Qt::TopEdge | Qt::BottomEdge);
        const bool falling = edges == (Qt::LeftEdge | Qt::TopEdge) || edges == (Qt::RightEdge | Qt::BottomEdge);
        setCursor(!down ? Qt::SizeHorCursor : !across ? Qt::SizeVerCursor : falling ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor);
    }

    Qt::Edges edges() const { return m_edges; }
    bool isPressed() const { return m_pressed; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        // invisible until the pointer finds it, so the glass shows through
        if (!underMouse() && !m_pressed) return;
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor ink = palette().color(QPalette::WindowText);
        const bool across = m_edges & (Qt::LeftEdge | Qt::RightEdge);
        const bool down = m_edges & (Qt::TopEdge | Qt::BottomEdge);
        if (across && down) {
            paintCornerMark(painter, QRectF(rect()).adjusted(2, 2, -2, -2), KisModernStyle::cardRadius, m_edges & Qt::RightEdge, m_edges & Qt::BottomEdge, ink);
            return;
        }
        paintLineMark(painter, this, across, across ? m_at.y() : m_at.x(), m_pressed);
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverMove) {
            m_at = static_cast<QHoverEvent *>(event)->pos();
            update();
        }
        return QWidget::event(event);
    }
    void leaveEvent(QEvent *) override { update(); }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) return;
        m_pressed = true;
        m_moved = false;
        m_at = event->pos();
        m_by = QPoint();
        m_pressPos = globalMousePos(event);
        update();
        if (pressed) pressed();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_pressed) return;
        const QPoint by = globalMousePos(event) - m_pressPos;
        if (!(event->buttons() & Qt::LeftButton)) {
            // let go in another window, whose release never comes here: done where it is
            finish();
            return;
        }
        // a tap (or a pen's wobble) isn't a resize
        if (!m_moved && by.manhattanLength() < KisModernStyle::dragDistance(event)) return;
        m_moved = true;
        if (by == m_by) return;
        m_by = by;
        if (dragged) dragged(by, false);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (!m_pressed || event->button() != Qt::LeftButton) return;
        if (m_moved) m_by = globalMousePos(event) - m_pressPos;
        finish();
    }

    void hideEvent(QHideEvent *event) override
    {
        // gone from under the pointer (its panel closed by a key): its release never comes
        if (m_pressed) finish();
        QWidget::hideEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->accept();
        if (reset && !m_pressed) reset();
    }

private:
    void finish()
    {
        const bool moved = m_moved;
        m_pressed = false;
        update();
        if (dragged) dragged(moved ? m_by : QPoint(), true);
        if (!moved && tapped) tapped();
    }

    Qt::Edges m_edges;
    /// Where the pointer is on it
    QPoint m_at;
    bool m_pressed {false};
    bool m_moved {false};
    QPoint m_pressPos;
    QPoint m_by;
};

/**
 * Krita's resource lists turn into a strip of tiles when short, which a panel
 * fitted to its contents would then stay. In a column they stay lists.
 */
inline void keepUpright(QDockWidget *dock, bool upright)
{
    Q_FOREACH (KisResourceItemChooser *chooser, dock->findChildren<KisResourceItemChooser *>()) {
        if (upright) {
            if (!chooser->property("studioResponsive").isValid()) chooser->setProperty("studioResponsive", chooser->isResponsive());
            // a list again first: a responsive chooser lays itself out by its height when resized
            if (chooser->isResponsive() && chooser->height() <= 100) {
                const QSize before = chooser->size();
                chooser->resize(chooser->width(), 200);
                QResizeEvent resized(chooser->size(), before);
                QCoreApplication::sendEvent(chooser, &resized);
            }
            chooser->setResponsiveness(false);
        } else if (chooser->property("studioResponsive").isValid()) {
            // as it was before it was in a column
            chooser->setResponsiveness(chooser->property("studioResponsive").toBool());
            chooser->setProperty("studioResponsive", QVariant());
        }
    }
}

/// The scroll area that holds most of \p dock's contents: what the panel grows to show more of
inline QAbstractScrollArea *mainScrollArea(const QDockWidget *dock)
{
    QAbstractScrollArea *best = nullptr;
    int bestArea = 0;
    Q_FOREACH (QAbstractScrollArea *area, dock->findChildren<QAbstractScrollArea *>()) {
        if (!area->isVisibleTo(dock)) continue;
        const int size = area->width() * area->height();
        if (size > bestArea) {
            best = area;
            bestArea = size;
        }
    }
    return best;
}

/// How tall \p area's contents are: what it shows without scrolling; -1 if that can't be told. Past \p enough,
/// just that: a tree's rows are walked one by one
inline int contentsHeight(QAbstractScrollArea *area, int enough = std::numeric_limits<int>::max())
{
    if (auto *scroll = qobject_cast<QScrollArea *>(area)) {
        QWidget *widget = scroll->widget();
        if (!widget) return 0;
        return widget->hasHeightForWidth() ? widget->heightForWidth(scroll->viewport()->width()) : widget->sizeHint().height();
    }
    auto *view = qobject_cast<QAbstractItemView *>(area);
    QAbstractItemModel *model = view ? view->model() : nullptr;
    if (!model) return -1;
    const QModelIndex root = view->rootIndex();
    if (model->rowCount(root) == 0) return 0;
    const QModelIndex first = model->index(0, 0, root);
    QModelIndex last = model->index(model->rowCount(root) - 1, 0, root);
    const QRect top = view->visualRect(first);
    if (auto *tree = qobject_cast<QTreeView *>(view)) {
        for (QModelIndex i = first; i.isValid(); i = tree->indexBelow(i)) {
            last = i;
            if (enough < std::numeric_limits<int>::max() && top.isValid() && view->visualRect(i).bottom() - top.top() + 1 >= enough) {
                return enough;
            }
        }
    }
    const QRect bottom = view->visualRect(last);
    if (!top.isValid() || !bottom.isValid()) return -1;
    auto *list = qobject_cast<QListView *>(view);
    return bottom.bottom() - top.top() + 1 + (list ? 2 * list->spacing() : 0);
}

} // namespace KisStudioLayoutParts

#endif // KISSTUDIOLAYOUTPARTS_P_H
