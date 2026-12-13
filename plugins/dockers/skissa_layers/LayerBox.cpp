/*
 *  LayerBox.cc - part of Krita aka Krayon aka KimageShop
 *
 *  SPDX-FileCopyrightText: 2002 Patrick Julien <freak@codepimps.org>
 *  SPDX-FileCopyrightText: 2006 Gábor Lehel <illissius@gmail.com>
 *  SPDX-FileCopyrightText: 2007 Thomas Zander <zander@kde.org>
 *  SPDX-FileCopyrightText: 2007 Boudewijn Rempt <boud@valdyas.org>
 *  SPDX-FileCopyrightText: 2011 José Luis Vergara <pentalis@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "LayerBox.h"
#include <kis_filter_manager.h>
#include <KisStudioTools.h>
#include <KisSentenceCase.h>
#include <KisFrameRate.h>

#include <KoCanvasResourceProvider.h>
#include "KisBlendModePicker.h"
#include "KisStudioBrushMemory.h"

#include <QLabel>
#include <QApplication>
#include <QToolButton>
#include <QLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPoint>
#include <QRect>
#include <QString>
#include <QToolTip>
#include <QHelpEvent>
#include <functional>
#include <QWidget>
#include <QComboBox>
#include <QCheckBox>
#include <QVBoxLayout>
#include <QPixmap>
#include <QList>
#include <QMenu>
#include <QWidgetAction>
#include <QPointer>
#include <QProxyStyle>
#include <QStyleFactory>

#include <kis_debug.h>
#include <klocalizedstring.h>

#include <KisScreenMigrationTracker.h>

#include <kis_icon.h>
#include <KoColorSpace.h>
#include <KoCompositeOpRegistry.h>
#include <QContextMenuEvent>
#include <KisDocument.h>
#include <kis_time_span.h>

#include <kis_types.h>
#include <kis_image.h>
#include <kis_paint_device.h>
#include <kis_layer.h>
#include <kis_group_layer.h>
#include <kis_mask.h>
#include <kis_node.h>
#include <kis_base_node.h>
#include <kis_composite_ops_model.h>
#include <kis_keyframe_channel.h>
#include <kis_image_animation_interface.h>
#include <KoProperties.h>

#include <kis_action.h>
#include "kis_action_manager.h"
#include "widgets/kis_cmb_composite.h"
#include "kis_slider_spin_box.h"
#include "KisViewManager.h"
#include "kis_node_manager.h"
#include "kis_node_commands_adapter.h"
#include "kis_paint_layer.h"
#include "kis_node_model.h"
#include <kis_clipboard.h>

#include "canvas/kis_canvas2.h"
#include "kis_dummies_facade_base.h"
#include "kis_shape_controller.h"
#include "kis_selection_mask.h"
#include "kis_config.h"
#include "KisView.h"
#include "krita_utils.h"
#include "kis_color_filter_combo.h"
#include "kis_node_filter_proxy_model.h"
#include <KisSpinBoxI18nHelper.h>

#include "kis_selection.h"
#include "kis_processing_applicator.h"
#include "kis_command_ids.h"
#include "commands/kis_node_opacity_command.h"
#include "commands/kis_node_compositeop_command.h"
#include "commands/kis_set_global_selection_command.h"
#include "commands/kis_node_property_list_command.h"
#include "kis_layer_properties_icons.h"
#include <KisLayerColorNames.h>
#include <QUuid>
#include "widgets/KisStudioInlineEdit.h"
#include "KisSelectionActionsAdapter.h"
#include "KisIdleTasksManager.h"

#include "kis_layer_utils.h"

#include "ui_WdgLayerBox.h"
#include "LayerCard.h"
#include "LayerColorDrop.h"
#include "NodeView.h"
#include "SyncButtonAndAction.h"
#include "KisModernStyle.h"
#include "KisTouchMode.h"
#include "NodeDelegate.h"
#include <QStyleOption>
#include <QTimer>
#include <QScrollBar>

namespace {
/// Keeps \p bar over the right edge of \p list
class FloatingBarPlacer : public QObject
{
public:
    FloatingBarPlacer(QAbstractScrollArea *list, QScrollBar *bar)
        : QObject(bar), m_list(list), m_bar(bar)
    {
        list->installEventFilter(this);
    }

    void place()
    {
        const int width = m_bar->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, m_bar);
        const QRect area(m_list->viewport()->mapTo(m_list->parentWidget(), QPoint()), m_list->viewport()->size());
        m_bar->setGeometry(area.right() + 1 - width, area.top(), width, area.height());
        m_bar->raise();
    }

    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::Resize || event->type() == QEvent::Move || event->type() == QEvent::Show) place();
        return false;
    }

private:
    QAbstractScrollArea *m_list;
    QScrollBar *m_bar;
};

/// The list's scrollbar floats over its edge instead of taking a column, so rows and the current one's
/// highlight reach as far right as they reach left
void floatScrollBar(QAbstractScrollArea *list)
{
    QScrollBar *real = list->verticalScrollBar();
    list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *bar = new QScrollBar(Qt::Vertical, list->parentWidget());
    auto *placer = new FloatingBarPlacer(list, bar);
    auto sync = [bar, real]() {
        bar->setRange(real->minimum(), real->maximum());
        bar->setPageStep(real->pageStep());
        bar->setSingleStep(real->singleStep());
        bar->setValue(real->value());
        bar->setVisible(real->maximum() > real->minimum());
    };
    QObject::connect(real, &QScrollBar::rangeChanged, bar, sync);
    QObject::connect(real, &QScrollBar::valueChanged, bar, &QScrollBar::setValue);
    QObject::connect(bar, &QScrollBar::valueChanged, real, &QScrollBar::setValue);
    sync();
    placer->place();
}
}

class LayerBoxStyle : public QProxyStyle
{
public:
    LayerBoxStyle(QStyle *baseStyle = 0) : QProxyStyle(baseStyle) {}

    void drawPrimitive(PrimitiveElement element,
                       const QStyleOption *option,
                       QPainter *painter,
                       const QWidget *widget) const override
    {
        if (element == QStyle::PE_IndicatorItemViewItemDrop)
        {
            QColor color(widget->palette().color(QPalette::Highlight).lighter());

            if (option->rect.height() == 0) {
                QBrush brush(color);

                QRect r(option->rect);
                r.setTop(r.top() - 2);
                r.setBottom(r.bottom() + 2);

                painter->fillRect(r, brush);
            } else {
                color.setAlpha(200);
                QBrush brush(color);
                painter->fillRect(option->rect, brush);
            }
        }
        else
        {
            QProxyStyle::drawPrimitive(element, option, painter, widget);
        }
    }
};

/// The index of the list in the panel's layout, to insert rows above it
static int listRow(Ui_WdgLayerBox *ui)
{
    for (int i = 0; i < ui->verticalLayout->count(); i++) {
        QLayoutItem *item = ui->verticalLayout->itemAt(i);
        if (item->widget() == ui->listLayers || (item->layout() && item->layout()->indexOf(ui->listLayers) >= 0)) {
            return i;
        }
    }
    return 0;
}

/// A layer's opacity while it is dragged sideways on its row: the row filled up to it, with the number
class OpacityScrub : public QWidget
{
public:
    explicit OpacityScrub(QWidget *parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

    void setValue(qreal percent)
    {
        m_percent = percent;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        // the row's own shape, in the text's ink: readable on any theme, with or without an accent
        const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
        const QColor ink = palette().color(QPalette::Text);
        QColor back = palette().color(QPalette::Window);
        back.setAlphaF(0.9);
        QColor wash = ink;
        wash.setAlphaF(0.22);
        QPainterPath clip;
        clip.addPath(KisModernStyle::squircle(r, 6));
        painter.setClipPath(clip);
        painter.fillRect(r, back);
        const qreal edge = r.left() + r.width() * m_percent / 100.0;
        painter.fillRect(QRectF(r.left(), r.top(), edge - r.left(), r.height()), wash);
        painter.fillRect(QRectF(edge - 1, r.top(), 2, r.height()), ink);
        QFont font = this->font();
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(ink);
        // let go at nothing, the layer is hidden instead
        const QString text = qRound(m_percent) == 0 ? i18nc("a layer's opacity dragged to nothing: it will be hidden, its opacity kept", "Hidden")
                                                    : QStringLiteral("%1%").arg(qRound(m_percent));
        painter.drawText(r.adjusted(0, 0, -KisModernStyle::space3, 0), Qt::AlignRight | Qt::AlignVCenter, text);
    }

private:
    qreal m_percent {100};
};

/// Where a click between two rows adds a layer: a line with a "+" at its start
class GapIndicator : public QWidget
{
public:
    explicit GapIndicator(QWidget *parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QColor ink = palette().color(QPalette::Highlight);
        const qreal y = height() / 2.0;
        painter.fillRect(QRectF(16, y - 1, width() - 20, 2), ink);
        painter.setPen(Qt::NoPen);
        painter.setBrush(ink);
        painter.drawEllipse(QPointF(9, y), 5.5, 5.5);
        painter.setPen(QPen(palette().color(QPalette::HighlightedText), 1.4));
        painter.drawLine(QPointF(6.5, y), QPointF(11.5, y));
        painter.drawLine(QPointF(9, y - 2.5), QPointF(9, y + 2.5));
    }
};

/// Above the list: "+" adds a layer above the current one (a right click offers the other kinds);
/// beside it the current layer's locks, so rows carry only a mark for a lock that is on
class AddLayerStrip : public QAbstractButton
{
public:
    explicit AddLayerStrip(QWidget *parent) : QAbstractButton(parent)
    {
        setAttribute(Qt::WA_Hover);
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setContextMenuPolicy(Qt::CustomContextMenu);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto fit = [this]() { setFixedHeight(KisTouchMode::isActive() ? 34 : 26); };
        fit();
        QObject::connect(KisTouchMode::instance(), &KisTouchMode::changed, this, fit);
    }

    std::function<KisNodeSP()> activeNode;
    std::function<KisImageSP()> image;

protected:
    static const KoID &lockId(int slot)
    {
        static const KoID *const ids[] = {&KisLayerPropertiesIcons::locked, &KisLayerPropertiesIcons::alphaLocked,
                                          &KisLayerPropertiesIcons::inheritAlpha};
        return *ids[slot];
    }

    int slotWidth() const { return height(); }
    QRect slotRect(int slot) const { return QRect(width() - (3 - slot) * slotWidth(), 0, slotWidth(), height()); }
    QRect addRect() const { return QRect(0, 0, width() - 3 * slotWidth(), height()); }

    /// the current layer's own property for that lock, or none when its kind has no such lock
    bool lockState(int slot, bool *on) const
    {
        KisNodeSP node = activeNode ? activeNode() : KisNodeSP();
        if (!node) return false;
        const KisBaseNode::PropertyList props = node->sectionModelProperties();
        for (const KisBaseNode::Property &prop : props) {
            if (prop.id == lockId(slot).id() && prop.isMutable) {
                *on = prop.state.toBool();
                return true;
            }
        }
        return false;
    }

    int slotAt(const QPoint &pos) const
    {
        for (int slot = 0; slot < 3; ++slot) {
            bool on = false;
            if (slotRect(slot).contains(pos) && lockState(slot, &on)) return slot;
        }
        return -1;
    }

    bool hitButton(const QPoint &pos) const override { return addRect().contains(pos); }

    void mousePressEvent(QMouseEvent *event) override
    {
        m_pressedSlot = event->button() == Qt::LeftButton ? slotAt(event->pos()) : -1;
        if (m_pressedSlot >= 0) {
            event->accept();
            return;
        }
        QAbstractButton::mousePressEvent(event);
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (m_pressedSlot >= 0) {
            const int slot = m_pressedSlot;
            m_pressedSlot = -1;
            bool on = false;
            KisNodeSP node = activeNode ? activeNode() : KisNodeSP();
            KisImageSP img = image ? image() : KisImageSP();
            if (slotAt(event->pos()) == slot && node && img && lockState(slot, &on)) {
                KisLayerPropertiesIcons::setNodePropertyAutoUndo(node, lockId(slot), !on, img);
            }
            update();
            event->accept();
            return;
        }
        QAbstractButton::mouseReleaseEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        update();
        QAbstractButton::mouseMoveEvent(event);
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ToolTip) {
            auto *help = static_cast<QHelpEvent *>(event);
            const int slot = slotAt(help->pos());
            if (slot >= 0) {
                const QString tip = slot == 0 ? i18nc("@info:tooltip", "Lock")
                    : slot == 1 ? i18nc("@info:tooltip", "Lock alpha: paint only where there is paint")
                                : i18nc("@info:tooltip", "Clip: show only over the layer below");
                QToolTip::showText(help->globalPos(), tip, this, slotRect(slot));
            } else if (addRect().contains(help->pos())) {
                QToolTip::showText(help->globalPos(), i18nc("@info:tooltip", "New layer\nRight-click: other kinds"), this, addRect());
            } else {
                QToolTip::hideText();
            }
            return true;
        }
        if (event->type() == QEvent::Leave) update();
        return QAbstractButton::event(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QPoint pointer = mapFromGlobal(QCursor::pos());
        const bool overAdd = underMouse() && addRect().contains(pointer);
        QColor ink = palette().color(QPalette::WindowText);
        if (overAdd || isDown()) {
            QColor wash = ink;
            wash.setAlphaF(isDown() ? 0.12 : 0.06);
            painter.setPen(Qt::NoPen);
            painter.setBrush(wash);
            painter.drawPath(KisModernStyle::squircle(QRectF(addRect()).adjusted(1, 1, -1, -1), KisModernStyle::cornerRadius));
        }
        ink.setAlphaF(overAdd ? 0.85 : 0.55);
        const qreal y = height() / 2.0;
        // in line with the rows' eyes, or in the middle when the panel is narrow
        const qreal x = addRect().width() < 96 ? addRect().center().x() + 0.5 : 17;
        QPen pen(ink, 1.5);
        pen.setCapStyle(Qt::RoundCap);
        painter.setPen(pen);
        painter.drawLine(QPointF(x - 5, y), QPointF(x + 5, y));
        painter.drawLine(QPointF(x, y - 5), QPointF(x, y + 5));

        // on: a plate under it; off: faint; hovered: a lighter plate
        const int iconSize = 16;
        for (int slot = 0; slot < 3; ++slot) {
            bool on = false;
            if (!lockState(slot, &on)) continue;
            const QRect cell = slotRect(slot);
            const bool lit = underMouse() && cell.contains(pointer);
            if (on || lit) {
                QColor plate = palette().color(QPalette::WindowText);
                plate.setAlphaF((on ? 0.2 : 0.0) + (lit ? 0.1 : 0.0));
                painter.setPen(Qt::NoPen);
                painter.setBrush(plate);
                painter.drawPath(KisModernStyle::squircle(QRectF(cell).adjusted(2, 2, -2, -2), KisModernStyle::cornerRadius));
            }
            const KisBaseNode::Property prop = KisLayerPropertiesIcons::getProperty(lockId(slot), on);
            painter.setOpacity(on || lit ? 1.0 : 0.45);
            const QIcon icon = on ? prop.onIcon : prop.offIcon;
            icon.paint(&painter, QRect(cell.center().x() - iconSize / 2 + 1, cell.center().y() - iconSize / 2 + 1, iconSize, iconSize));
            painter.setOpacity(1.0);
        }
    }

private:
    int m_pressedSlot {-1};
};

inline void LayerBox::connectActionToButton(KisViewManager* viewManager, QAbstractButton *button, const QString &id)
{
    if (!viewManager || !button) return;

    KisAction *action = viewManager->actionManager()->actionByName(id);

    if (!action) return;

    connect(button, SIGNAL(clicked()), action, SLOT(trigger()));
    connect(action, SIGNAL(sigEnableSlaves(bool)), button, SLOT(setEnabled(bool)));
    connect(viewManager->mainWindowAsQWidget(), SIGNAL(themeChanged()), this, SLOT(slotUpdateIcons()));
}

inline void LayerBox::addActionToMenu(QMenu *menu, const QString &id)
{
    if (m_canvas) {
        menu->addAction(m_canvas->viewManager()->actionManager()->actionByName(id));
    }
}

void LayerBox::updateVectorChoices()
{
    if (!m_canvas || !m_image) return;
    KisAction *action = m_canvas->viewManager()->actionManager()->actionByName("add_new_shape_layer");
    if (!action) return;
    const bool any = bool(KisLayerUtils::recursiveFindNode(m_image->rootLayer(), [](KisNodeSP node) {
        return node->inherits("KisShapeLayer");
    }));
    // hidden, it also leaves Find and the Layer menu
    action->setVisible(any);
}

qint32 LayerBox::convertOpacityToInt(qreal opacity)
{
    /**
     * Scales opacity from the range 0...100
     * to the integer range 0...255
     */

    return qMin(255, int(opacity * 2.55 + 0.5));
}

LayerBox::LayerBox()
    : QDockWidget(i18n("Layers"))
    , m_canvas(0)
    , m_wdgLayerBox(new Ui_WdgLayerBox)
    , m_colorLabelCompressor(500, KisSignalCompressor::FIRST_INACTIVE)
    , m_thumbnailSizeCompressor(100, KisSignalCompressor::FIRST_INACTIVE)
    , m_treeIndentationCompressor(100, KisSignalCompressor::FIRST_INACTIVE)
    , m_nodeOpacityCompressor(KisFrameRate::frameMs(), KisSignalCompressor::FIRST_ACTIVE, KisSignalCompressor::ADDITIVE_INTERVAL)
{
    KisConfig cfg(false);

    QWidget* mainWidget = new QWidget(this);
    setWidget(mainWidget);

    m_wdgLayerBox->setupUi(mainWidget);

    QStyle *newStyle = KisModernStyle::create(m_wdgLayerBox->listLayers->style()->objectName());
    // proxy style steals the ownership of the style and deletes it later
    LayerBoxStyle *proxyStyle = new LayerBoxStyle(newStyle);

    proxyStyle->setParent(m_wdgLayerBox->listLayers);
    m_wdgLayerBox->listLayers->setStyle(proxyStyle);

    connect(m_wdgLayerBox->listLayers,
            SIGNAL(contextMenuRequested(QPoint,QModelIndex)),
            this, SLOT(slotContextMenuRequested(QPoint,QModelIndex)));
    connect(m_wdgLayerBox->listLayers, &NodeView::eyeMenuRequested, this, [this](const QPoint &pos, const QModelIndex &index) {
        if (!m_canvas) return;
        auto *menu = new QMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        // the layer whose eye it is, alone
        QPersistentModelIndex eye(index);
        QAction *isolate = menu->addAction(i18nc("@action:inmenu show this layer alone, from its eye", "Isolate"));
        connect(isolate, &QAction::triggered, this, [this, eye]() {
            if (!m_nodeManager || !m_filteringModel) return;
            KisNodeSP node = eye.isValid() ? m_filteringModel->nodeFromIndex(eye) : KisNodeSP();
            if (node && node != m_nodeManager->activeNode()) m_nodeManager->slotNonUiActivatedNode(node);
            if (KisAction *action = m_canvas ? m_canvas->viewManager()->actionManager()->actionByName("isolate_active_layer") : nullptr) {
                action->trigger();
            }
        });
        menu->addSeparator();
        addMenuEntry(menu, "select_visible_layers", i18nc("@action:inmenu choose layers, from an eye", "Select visible"));
        addMenuEntry(menu, "select_invisible_layers", i18nc("@action:inmenu choose layers, from an eye", "Select hidden"));
        addMenuEntry(menu, "select_locked_layers", i18nc("@action:inmenu choose layers, from an eye", "Select locked"));
        addMenuEntry(menu, "select_unlocked_layers", i18nc("@action:inmenu choose layers, from an eye", "Select unlocked"));
        addMenuEntry(menu, "select_all_layers", i18nc("@action:inmenu choose layers, from an eye", "Select all"));
        menu->popup(pos);
    });
    connect(m_wdgLayerBox->listLayers,
            SIGNAL(collapsed(QModelIndex)), SLOT(slotCollapsed(QModelIndex)));
    connect(m_wdgLayerBox->listLayers,
            SIGNAL(expanded(QModelIndex)), SLOT(slotExpanded(QModelIndex)));
    connect(m_wdgLayerBox->listLayers,
            SIGNAL(selectionChanged(QModelIndexList)), SLOT(selectionChanged(QModelIndexList)));
    connect(m_wdgLayerBox->listLayers, SIGNAL(propertiesRequested()), SLOT(slotPropertiesClicked()));

    slotUpdateIcons();

    m_wdgLayerBox->bnAdd->setIconSize(QSize(22, 22));
    m_wdgLayerBox->bnDelete->setIconSize(QSize(22, 22));
    m_wdgLayerBox->bnRaise->setIconSize(QSize(22, 22));
    m_wdgLayerBox->bnLower->setIconSize(QSize(22, 22));
    m_wdgLayerBox->bnProperties->setIconSize(QSize(22, 22));
    m_wdgLayerBox->bnDuplicate->setIconSize(QSize(22, 22));

    m_wdgLayerBox->bnLower->setEnabled(false);
    m_wdgLayerBox->bnRaise->setEnabled(false);

    m_wdgLayerBox->doubleOpacity->setRange(0, 100, 0);
    // the glyph next to it says what the number is
    KisSpinBoxI18nHelper::setText(m_wdgLayerBox->doubleOpacity,
                                  i18nc("{n} is the number value, % is the percent sign", "{n}%"));

    /**
     * The list is the panel: the current layer's row holds its blend mode and opacity, a strip above
     * the list or a click between two rows adds a layer, a layer dropped off the panel is deleted,
     * Ctrl+wheel sizes the rows; the rest is in the context menu. The buttons under the list are
     * hidden but kept for their actions.
     */
    {
        Ui_WdgLayerBox *ui = m_wdgLayerBox;
        ui->hbox2->removeWidget(ui->cmbComposite);
        ui->hbox2->removeWidget(ui->bnLayerFilters);
        ui->opacityLayout->removeWidget(ui->doubleOpacity);
        ui->opacityLayout->removeWidget(ui->configureLayerDockerToolbar);
        ui->opacityLabel->hide();
        ui->verticalLayout->removeItem(ui->hbox2);
        ui->verticalLayout->removeItem(ui->opacityLayout);
        ui->verticalLayout->removeItem(ui->hbox1);
        delete ui->hbox2;
        ui->hbox2 = nullptr;
        delete ui->opacityLayout;
        ui->opacityLayout = nullptr;
        delete ui->hbox1;
        ui->hbox1 = nullptr;
        for (QWidget *button : std::initializer_list<QWidget *>{ui->bnAdd, ui->bnDuplicate, ui->bnRaise, ui->bnLower, ui->bnProperties,
                                                                  ui->bnDelete, ui->bnLayerFilters, ui->configureLayerDockerToolbar}) {
            button->hide();
        }

        ui->verticalLayout->setContentsMargins(6, 2, 6, 6);
        floatScrollBar(ui->listLayers);

        // placed in the current layer's row by placeRowControls(); its opacity is written beside it by the
        // list and set by a sideways drag on the row, so Krita's slider is kept only for its value
        m_rowControls = new QWidget(ui->listLayers->viewport());
        auto *row = new QHBoxLayout(m_rowControls);
        row->setContentsMargins(0, 3, 2, 3);
        row->setSpacing(2);
        ui->cmbComposite->setFrame(false);
        row->addWidget(ui->cmbComposite);
        ui->doubleOpacity->hide();
        // as wide as the mode's name; the row's name ends where it begins
        auto fit = [this]() {
            Ui_WdgLayerBox *ui = m_wdgLayerBox;
            QStyleOptionComboBox option;
            option.initFrom(ui->cmbComposite);
            option.frame = false;
            // the full name: the box's own text is squeezed to the width it had for the mode before
            const QSize text(ui->cmbComposite->fontMetrics().horizontalAdvance(ui->cmbComposite->selectedCompositeOp().name()), ui->cmbComposite->height());
            const int mode = qMin(140, ui->cmbComposite->style()->sizeFromContents(QStyle::CT_ComboBox, &option, text, ui->cmbComposite).width());
            ui->cmbComposite->setFixedWidth(mode);
            // computed, not read back: width() changes only once the layout has run
            const QMargins margins = m_rowControls->layout()->contentsMargins();
            m_modeWidth = mode + margins.left() + margins.right();
            updateRowShown();
        };
        connect(ui->cmbComposite, QOverload<int>::of(&QComboBox::currentIndexChanged), this, fit);
        fit();
        // once its font is the panel's
        QTimer::singleShot(0, this, fit);
        // fingers can't hover: what shows on hover shows always
        connect(KisTouchMode::instance(), &KisTouchMode::changed, this, [this]() { updateRowShown(); });
        if (auto *delegate = qobject_cast<NodeDelegate *>(ui->listLayers->itemDelegate())) {
            connect(delegate, &NodeDelegate::renamingChanged, this, &LayerBox::placeRowControls);
        }
        quietenMode();
        m_rowControls->hide();
        ui->listLayers->viewport()->installEventFilter(this);
        ui->listLayers->installEventFilter(this);
        ui->cmbComposite->installEventFilter(this);
        connect(ui->listLayers, &NodeView::draggedOff, this, [this]() {
            if (m_removeAction) m_removeAction->trigger();
        });

        m_opacityScrub = new OpacityScrub(ui->listLayers->viewport());
        m_opacityScrub->hide();
        m_gapIndicator = new GapIndicator(ui->listLayers->viewport());
        m_colorDrop = new LayerColorDrop(this);
        m_gapIndicator->hide();
        m_gapTimer = new QTimer(this);
        m_gapTimer->setSingleShot(true);
        m_gapTimer->setInterval(400);
        connect(m_gapTimer, &QTimer::timeout, this, [this]() {
            if (!m_gapIndex.isValid()) return;
            m_gapIndicator->show();
            m_gapIndicator->raise();
        });

        auto *strip = new AddLayerStrip(mainWidget);
        strip->activeNode = [this]() { return m_nodeManager ? m_nodeManager->activeNode() : KisNodeSP(); };
        strip->image = [this]() { return KisImageSP(m_image); };
        m_addStrip = strip;
        connect(m_addStrip, &QAbstractButton::clicked, this, &LayerBox::slotAddLayerBnClicked);
        connect(m_addStrip, &QWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
            m_newLayerMenu->popup(m_addStrip->mapToGlobal(pos));
        });
        ui->verticalLayout->insertWidget(listRow(ui), m_addStrip);
    }

    connect(m_wdgLayerBox->doubleOpacity, SIGNAL(valueChanged(qreal)), SLOT(slotOpacitySliderMoved(qreal)));
    connect(&m_nodeOpacityCompressor, SIGNAL(timeout()), SLOT(slotOpacityChanged()));

    connect(m_wdgLayerBox->cmbComposite, SIGNAL(activated(int)), SLOT(slotCompositeOpChanged(int)));
    connect(m_wdgLayerBox->cmbComposite, SIGNAL(sigPreviewBlendMode(QString)), SLOT(slotPreviewBlendMode(QString)));
    // the picker shows each mode on this layer over the ones below it
    m_wdgLayerBox->cmbComposite->setPreviewPictures([this]() {
        KisNodeSP node = m_nodeManager ? m_nodeManager->activeNode() : KisNodeSP();
        const QColor color = m_canvas && m_canvas->resourceManager() ? m_canvas->resourceManager()->foregroundColor().toQColor()
                                                                       : QColor(200, 85, 61);
        return KisBlendModePicker::layerPictures(node, KisBlendModePicker::pictureSize(this), color);
    });

    m_newLayerMenu = new QMenu(this);
    m_wdgLayerBox->bnAdd->setMenu(m_newLayerMenu);
    m_wdgLayerBox->bnAdd->setPopupMode(QToolButton::MenuButtonPopup);

    m_nodeModel = new KisNodeModel(this, 2);
    m_filteringModel = new KisNodeFilterProxyModel(this);
    m_filteringModel->setNodeModel(m_nodeModel);

    /**
     * Connect model updateUI() to enable/disable controls.
     * Note: nodeActivated() is connected separately in setImage(), because
     *       it needs particular order of calls: first the connection to the
     *       node manager should be called, then updateUI()
     */
    connect(m_nodeModel, SIGNAL(rowsInserted(QModelIndex,int,int)), SLOT(updateUI()));
    connect(m_nodeModel, SIGNAL(rowsRemoved(QModelIndex,int,int)), SLOT(updateUI()));
    connect(m_nodeModel, SIGNAL(rowsMoved(QModelIndex,int,int,QModelIndex,int)), SLOT(updateUI()));
    connect(m_nodeModel, SIGNAL(dataChanged(QModelIndex,QModelIndex)), SLOT(updateUI()));
    connect(m_nodeModel, SIGNAL(modelReset()), SLOT(slotModelReset()));

    // Color by name: new layers and renamed ones, once the model has settled
    connect(m_nodeModel, &QAbstractItemModel::modelReset, this, [this]() {
        m_knownNames.clear();
        if (!m_image) return;
        KisLayerUtils::recursiveApplyNodes(KisNodeSP(m_image->root()), [this](KisNodeSP node) {
            m_knownNames.insert(node->uuid(), node->name());
        });
    });
    connect(m_nodeModel, &QAbstractItemModel::rowsInserted, this, [this](const QModelIndex &parent, int first, int last) {
        for (int row = first; row <= last; ++row) {
            KisNodeSP node = m_nodeModel->nodeFromIndex(m_nodeModel->index(row, 0, parent));
            if (!node) continue;
            m_knownNames.insert(node->uuid(), node->name());
            KisNodeWSP weak(node);
            QTimer::singleShot(0, this, [weak]() {
                if (KisNodeSP alive = weak) KisLayerColorNames::applyToNew(alive);
            });
        }
    });
    connect(m_nodeModel, &QAbstractItemModel::dataChanged, this, [this](const QModelIndex &topLeft, const QModelIndex &bottomRight) {
        if (topLeft.parent() != bottomRight.parent()) return;
        for (int row = topLeft.row(); row <= bottomRight.row(); ++row) {
            KisNodeSP node = m_nodeModel->nodeFromIndex(m_nodeModel->index(row, 0, topLeft.parent()));
            if (!node) continue;
            auto known = m_knownNames.find(node->uuid());
            if (known == m_knownNames.end()) {
                m_knownNames.insert(node->uuid(), node->name());
                continue;
            }
            if (known.value() == node->name()) continue;
            const QString oldName = known.value();
            known.value() = node->name();
            KisNodeWSP weak(node);
            QTimer::singleShot(0, this, [weak, oldName]() {
                if (KisNodeSP alive = weak) KisLayerColorNames::applyToRenamed(alive, oldName);
            });
        }
    });

    connect(m_nodeModel, SIGNAL(rowsInserted(QModelIndex,int,int)), SLOT(slotForgetAboutSavedNodeBeforeEditSelectionMode()));
    connect(m_nodeModel, SIGNAL(rowsRemoved(QModelIndex,int,int)), SLOT(slotForgetAboutSavedNodeBeforeEditSelectionMode()));
    connect(m_nodeModel, SIGNAL(rowsMoved(QModelIndex,int,int,QModelIndex,int)), SLOT(slotForgetAboutSavedNodeBeforeEditSelectionMode()));
    connect(m_nodeModel, SIGNAL(modelReset()), SLOT(slotForgetAboutSavedNodeBeforeEditSelectionMode()));

    // we should update expanded state of the nodes on adding the nodes
    connect(m_nodeModel, SIGNAL(rowsInserted(QModelIndex,int,int)), SLOT(slotNodeCollapsedChanged()));
    connect(m_nodeModel, SIGNAL(modelReset()), SLOT(slotNodeCollapsedChanged()));

    m_showGlobalSelectionMask = new KisAction(i18n("&Show Global Selection Mask"), this);
    m_showGlobalSelectionMask->setObjectName("show-global-selection-mask");
    m_showGlobalSelectionMask->setActivationFlags(KisAction::ACTIVE_IMAGE);
    m_showGlobalSelectionMask->setToolTip(i18nc("@info:tooltip", "Shows global selection as a usual selection mask in <b>Layers</b> docker"));
    m_showGlobalSelectionMask->setCheckable(true);
    connect(m_showGlobalSelectionMask, SIGNAL(triggered(bool)), SLOT(slotEditGlobalSelection(bool)));

    m_showGlobalSelectionMask->setChecked(cfg.showGlobalSelection());

    connect(m_nodeModel, SIGNAL(dataChanged(QModelIndex,QModelIndex)),
            &m_colorLabelCompressor, SLOT(start()));

    m_wdgLayerBox->listLayers->setModel(m_filteringModel);
    // this connection should be done *after* the setModel() call to
    // happen later than the internal selection model
    connect(m_filteringModel.data(), &KisNodeFilterProxyModel::sigBeforeBeginRemoveRows,
            this, &LayerBox::slotAdjustCurrentBeforeRemoveRows);


    // filtering by name and color label: a row above the list, shown while filtering
    layerFilterWidget = new KisLayerFilterWidget(this);
    connect(layerFilterWidget, SIGNAL(filteringOptionsChanged()), this, SLOT(updateLayerFiltering()));
    connect(layerFilterWidget, &KisLayerFilterWidget::filteringOptionsChanged, this, [this]() {
        if (!layerFilterWidget->isCurrentlyFiltering() && !layerFilterWidget->isAncestorOf(QApplication::focusWidget())) {
            layerFilterWidget->hide();
        }
    });
    m_wdgLayerBox->verticalLayout->insertWidget(listRow(m_wdgLayerBox), layerFilterWidget);
    layerFilterWidget->hide();
    if (QLineEdit *field = layerFilterWidget->findChild<QLineEdit *>()) {
        field->installEventFilter(this);
    }

    setEnabled(false);

    connect(&m_colorLabelCompressor, SIGNAL(timeout()), SLOT(updateAvailableLabels()));


    QMenu* configureMenu = new QMenu(i18nc("@item:inmenu the layers list's look", "List"), this);
    configureMenu->setContentsMargins(6, 6, 6, 6);
    // choosing a layer takes the brush last painted with on it (KisStudioBrushMemory)
    QAction *rememberBrushes = configureMenu->addAction(i18nc("@option:check", "Layers remember their brush"));
    rememberBrushes->setCheckable(true);
    rememberBrushes->setToolTip(i18nc("@info:tooltip", "Selecting a layer restores its brush"));
    connect(configureMenu, &QMenu::aboutToShow, rememberBrushes, [rememberBrushes]() {
        QSignalBlocker blocker(rememberBrushes);
        rememberBrushes->setChecked(KisStudioBrushMemory::layersRememberBrushes());
    });
    connect(rememberBrushes, &QAction::toggled, this, [](bool on) { KisStudioBrushMemory::setLayersRememberBrushes(on); });
    configureMenu->addSection(i18n("Thumbnail Size"));
    m_configureMenu = configureMenu;


    // add horizontal slider
    thumbnailSizeSlider = new QSlider(this);
    thumbnailSizeSlider->setOrientation(Qt::Horizontal);
    thumbnailSizeSlider->setRange(20, 80);

    thumbnailSizeSlider->setValue(cfg.layerThumbnailSize(false)); // grab this from the kritarc

    thumbnailSizeSlider->setMinimumHeight(20);
    thumbnailSizeSlider->setMinimumWidth(40);
    thumbnailSizeSlider->setTickInterval(5);
    // four times the shown size: the rows bring it down with Lanczos (NodeDelegate::drawThumbnail), and this size is cached
    m_nodeModel->setPreferredThumnalSize(4 * int(cfg.layerThumbnailSize() * m_wdgLayerBox->listLayers->devicePixelRatioF()));

    QWidgetAction *sliderAction= new QWidgetAction(this);
    sliderAction->setDefaultWidget(thumbnailSizeSlider);
    configureMenu->addAction(sliderAction);


    connect(thumbnailSizeSlider, SIGNAL(valueChanged(int)), &m_thumbnailSizeCompressor, SLOT(start()));
    connect(&m_thumbnailSizeCompressor, SIGNAL(timeout()), SLOT(slotUpdateThumbnailIconSize()));

    configureMenu->addSection(i18nc("@item:inmenu Layers Docker settings, slider", "Tree Indentation"));

    // add horizontal slider
    indentationSlider = new QSlider(Qt::Horizontal, this);
    indentationSlider->setRange(20, 100);
    indentationSlider->setMinimumSize(40, 20);
    indentationSlider->setSingleStep(5);
    indentationSlider->setPageStep(20);
    indentationSlider->setValue(cfg.layerTreeIndentation());


    sliderAction= new QWidgetAction(this);
    sliderAction->setDefaultWidget(indentationSlider);
    configureMenu->addAction(sliderAction);

    // NOTE: if KisConfig would just compress its file sync events, we wouldn't need
    // this extra compressor that juggles between slow UI and disk thrashing
    connect(indentationSlider, SIGNAL(valueChanged(int)), &m_treeIndentationCompressor, SLOT(start()));
    connect(&m_treeIndentationCompressor, SIGNAL(timeout()), SLOT(slotUpdateTreeIndentation()));


    // Layer info-text settings:
    // blending info-text style combobox
    configureMenu->addSection(i18nc("@item:inmenu Layers Docker settings, combobox", "Blending Info Style"));
    infoTextCombobox = new QComboBox(this);
    infoTextCombobox->setToolTip(i18nc("@item:tooltip", "None: Show nothing.\n"
                                                        "Simple: Show changed opacities or blending modes.\n"
                                                        "Balanced: Show both opacity and blending mode if either are changed.\n"
                                                        "Detailed: Show both opacity and blending mode even if unchanged."));
    infoTextCombobox->insertItems(0, QStringList ({
        i18nc("@item:inlistbox Layer Docker blending info style", "None"),
        i18nc("@item:inlistbox Layer Docker blending info style", "Simple"),
        i18nc("@item:inlistbox Layer Docker blending info style", "Balanced"),
        i18nc("@item:inlistbox Layer Docker blending info style", "Detailed"),
    }));
    infoTextCombobox->setCurrentIndex((int)cfg.layerInfoTextStyle());

    QWidgetAction *cmbboxAction = new QWidgetAction(this);
    cmbboxAction->setDefaultWidget(infoTextCombobox);
    configureMenu->addAction(cmbboxAction);
    connect(infoTextCombobox, SIGNAL(currentIndexChanged(int)), SLOT(slotUpdateLayerInfoTextStyle()));

    layerSelectionCheckBox = new QCheckBox(
        i18nc("@item:inmenu Layers Docker settings, checkbox", "Checkbox for Selecting Layers"), this);
    layerSelectionCheckBox->setToolTip(i18nc("@item:tooltip", "Show checkbox to select/unselect layers."));
    layerSelectionCheckBox->setChecked(cfg.useLayerSelectionCheckbox());

    QWidgetAction *layerSelectionAction = new QWidgetAction(this);
    layerSelectionAction->setDefaultWidget(layerSelectionCheckBox);
    configureMenu->addAction(layerSelectionAction);
    connect(layerSelectionCheckBox, SIGNAL(stateChanged(int)), SLOT(slotUpdateUseLayerSelectionCheckbox()));

    m_screenMigrationTracker.reset(new KisScreenMigrationTracker(m_wdgLayerBox->listLayers));
    connect(m_screenMigrationTracker.data(), &KisScreenMigrationTracker::sigScreenOrResolutionChanged,
            this, &LayerBox::slotSyncThumbnailIconSize);
}

LayerBox::~LayerBox()
{
    delete m_wdgLayerBox;
}


void expandNodesRecursively(KisNodeSP root, QPointer<KisNodeFilterProxyModel> filteringModel, NodeView *nodeView)
{
    if (!root) return;
    if (filteringModel.isNull()) return;
    if (!nodeView) return;

    nodeView->blockSignals(true);

    KisNodeSP node = root->firstChild();
    while (node) {
        QModelIndex idx = filteringModel->indexFromNode(node);
        if (idx.isValid()) {
            nodeView->setExpanded(idx, !node->collapsed());
        }
        if (!node->collapsed() && node->childCount() > 0) {
            expandNodesRecursively(node, filteringModel, nodeView);
        }
        node = node->nextSibling();
    }
    nodeView->blockSignals(false);
}

void LayerBox::slotAddLayerBnClicked()
{
    if (m_canvas) {
        KisNodeList nodes = m_nodeManager->selectedNodes();

        if (nodes.size() == 1) {
            KisAction *action = m_canvas->viewManager()->actionManager()->actionByName("add_new_paint_layer");
            action->trigger();
        } else {
            KisAction *action = m_canvas->viewManager()->actionManager()->actionByName("create_quick_group");
            action->trigger();
        }
    }
}

void LayerBox::addLayerBelow()
{
    KisNodeSP active = m_nodeManager ? m_nodeManager->activeNode() : KisNodeSP();
    if (!m_canvas || !m_image || !active) return;
    // below the layer a mask belongs to
    while (active->parent() && !qobject_cast<KisLayer *>(active.data())) active = active->parent();
    KisNodeSP parent = active->parent() ? active->parent() : KisNodeSP(m_image->root());
    // as Add Paint Layer makes one: its group's colors, pinned to the timeline as set
    const KisGroupLayer *group = dynamic_cast<const KisGroupLayer *>(parent.data());
    KisPaintLayerSP layer = new KisPaintLayer(m_image.data(), m_image->nextLayerName(), OPACITY_OPAQUE_U8,
                                              group ? group->colorSpace() : m_image->colorSpace());
    layer->setPinnedToTimeline(KisConfig(true).autoPinLayersToTimeline());
    // at the current layer's place, which moves it up one; one step, where adding above and moving down moved the
    // old layer (the new one wasn't current yet), and nothing at all under the bottom one. It becomes the current
    // layer once the image has it, as any added layer does
    KisNodeCommandsAdapter adapter(m_canvas->viewManager());
    adapter.addNodeAsync(layer, parent, quint32(parent->index(active)));
}

void LayerBox::setViewManager(KisViewManager* kisview)
{
    m_nodeManager = kisview->nodeManager();

    if (m_nodeManager) {
        connect(m_nodeManager, SIGNAL(sigNodeActivated(KisNodeSP)), SLOT(slotForgetAboutSavedNodeBeforeEditSelectionMode()));
    }

    kisview->actionManager()->
            addAction(m_showGlobalSelectionMask->objectName(),
                      m_showGlobalSelectionMask);

    connect(m_wdgLayerBox->bnAdd, SIGNAL(clicked()), this, SLOT(slotAddLayerBnClicked()));

    connectActionToButton(kisview, m_wdgLayerBox->bnDuplicate, "duplicatelayer");

    KisActionManager *actionManager = kisview->actionManager();

    KisAction *action = actionManager->createAction("RenameCurrentLayer");
    Q_ASSERT(action);
    connect(action, SIGNAL(triggered()), this, SLOT(slotRenameCurrentNode()));

    m_propertiesAction = actionManager->createAction("layer_properties");
    Q_ASSERT(m_propertiesAction);
    new SyncButtonAndAction(m_propertiesAction, m_wdgLayerBox->bnProperties, this);
    connect(m_propertiesAction, SIGNAL(triggered()), this, SLOT(slotPropertiesClicked()));

    m_removeAction = actionManager->createAction("remove_layer");
    Q_ASSERT(m_removeAction);
    new SyncButtonAndAction(m_removeAction, m_wdgLayerBox->bnDelete, this);
    connect(m_removeAction, SIGNAL(triggered()), this, SLOT(slotRmClicked()));

    action = actionManager->createAction("move_layer_up");
    Q_ASSERT(action);
    new SyncButtonAndAction(action, m_wdgLayerBox->bnRaise, this);
    connect(action, SIGNAL(triggered()), this, SLOT(slotRaiseClicked()));

    action = actionManager->createAction("move_layer_down");
    Q_ASSERT(action);
    new SyncButtonAndAction(action, m_wdgLayerBox->bnLower, this);
    connect(action, SIGNAL(triggered()), this, SLOT(slotLowerClicked()));

    m_changeCloneSourceAction = actionManager->createAction("set-copy-from");
    Q_ASSERT(m_changeCloneSourceAction);
    connect(m_changeCloneSourceAction, &KisAction::triggered,
            this, &LayerBox::slotChangeCloneSourceClicked);

    m_layerToggleSolo = actionManager->createAction("toggle_layer_soloing");
    connect(m_layerToggleSolo, SIGNAL(triggered(bool)), this, SLOT(toggleActiveLayerSolo()));
}

void LayerBox::setCanvas(KoCanvasBase *canvas)
{
    if (m_canvas == canvas)
        return;

    slotPreviewBlendMode(QString());
    setEnabled(canvas != 0);

    if (m_canvas) {
        m_canvas->disconnectCanvasObserver(this);
        m_nodeModel->setIdleTaskManager(0);
        m_nodeModel->setDummiesFacade(0, 0, 0, 0, 0);
        m_selectionActionsAdapter.reset();

        if (m_image) {
            KisImageAnimationInterface *animation = m_image->animationInterface();
            animation->disconnect(this);
        }

        disconnect(m_image, 0, this, 0);
        disconnect(m_nodeManager, 0, this, 0);
        disconnect(m_nodeModel, 0, m_nodeManager, 0);
        m_nodeManager->slotSetSelectedNodes(KisNodeList());
    }

    m_canvas = dynamic_cast<KisCanvas2*>(canvas);

    if (m_canvas) {
        m_image = m_canvas->image();
        Q_EMIT imageChanged();

        KisDocument* doc = static_cast<KisDocument*>(m_canvas->imageView()->document());
        KisShapeController *kritaShapeController =
                dynamic_cast<KisShapeController*>(doc->shapeController());
        KisDummiesFacadeBase *kritaDummiesFacade =
                static_cast<KisDummiesFacadeBase*>(kritaShapeController);


        m_selectionActionsAdapter.reset(new KisSelectionActionsAdapter(m_canvas->viewManager()->selectionManager()));
        m_nodeModel->setDummiesFacade(kritaDummiesFacade,
                                      m_image,
                                      kritaShapeController,
                                      m_selectionActionsAdapter.data(),
                                      m_nodeManager);

        if (isVisible()) {
            m_nodeModel->setIdleTaskManager(m_canvas->viewManager()->idleTasksManager());
        }

        connect(m_image, SIGNAL(sigAboutToBeDeleted()), SLOT(notifyImageDeleted()));
        connect(m_image, SIGNAL(sigNodeCollapsedChanged()), SLOT(slotNodeCollapsedChanged()));
        connect(m_nodeModel, &QAbstractItemModel::rowsInserted, this, &LayerBox::updateVectorChoices, Qt::UniqueConnection);
        connect(m_nodeModel, &QAbstractItemModel::rowsRemoved, this, &LayerBox::updateVectorChoices, Qt::UniqueConnection);
        connect(m_nodeModel, &QAbstractItemModel::modelReset, this, &LayerBox::updateVectorChoices, Qt::UniqueConnection);
        updateVectorChoices();

        // cold start
        if (m_nodeManager) {
            setCurrentNode(m_nodeManager->activeNode());
            // Connection KisNodeManager -> LayerBox
            connect(m_nodeManager, SIGNAL(sigUiNeedChangeActiveNode(KisNodeSP)),
                    this, SLOT(setCurrentNode(KisNodeSP)));

            connect(m_nodeManager,
                    SIGNAL(sigUiNeedChangeSelectedNodes(QList<KisNodeSP>)),
                    SLOT(slotNodeManagerChangedSelection(QList<KisNodeSP>)));
        }
        else {
            setCurrentNode(m_canvas->imageView()->currentNode());
        }

        // Connection LayerBox -> KisNodeManager (isolate layer)
        connect(m_nodeModel, SIGNAL(toggleIsolateActiveNode()),
                m_nodeManager, SLOT(toggleIsolateActiveNode()));

        KisImageAnimationInterface *animation = m_image->animationInterface();
        connect(animation, &KisImageAnimationInterface::sigUiTimeChanged, this, &LayerBox::slotImageTimeChanged);

        expandNodesRecursively(m_image->rootLayer(), m_filteringModel, m_wdgLayerBox->listLayers);
        m_wdgLayerBox->listLayers->scrollTo(m_wdgLayerBox->listLayers->currentIndex());
        updateAvailableLabels();

        addActionToMenu(m_newLayerMenu, "add_new_paint_layer");
        connect(m_newLayerMenu->addAction(KisIconUtils::loadIcon(QStringLiteral("arrowdown")), i18nc("@action:inmenu a new paint layer under the current one", "Add paint layer below")),
                &QAction::triggered, this, &LayerBox::addLayerBelow);
        addActionToMenu(m_newLayerMenu, "add_new_group_layer");
        addActionToMenu(m_newLayerMenu, "add_new_clone_layer");
        addActionToMenu(m_newLayerMenu, "add_new_shape_layer");
        addActionToMenu(m_newLayerMenu, "add_new_adjustment_layer");
        addActionToMenu(m_newLayerMenu, "add_new_fill_layer");
        addActionToMenu(m_newLayerMenu, "add_new_file_layer");
        m_newLayerMenu->addSeparator();
        addActionToMenu(m_newLayerMenu, "add_new_transparency_mask");
        addActionToMenu(m_newLayerMenu, "add_new_filter_mask");
        addActionToMenu(m_newLayerMenu, "add_new_fast_color_overlay_mask");
        addActionToMenu(m_newLayerMenu, "add_new_colorize_mask");
        addActionToMenu(m_newLayerMenu, "add_new_transform_mask");
        addActionToMenu(m_newLayerMenu, "add_new_selection_mask");
    }
}


void LayerBox::unsetCanvas()
{
    setEnabled(false);
    if (m_canvas) {
        m_newLayerMenu->clear();
    }

    m_filteringModel->unsetDummiesFacade();
    disconnect(m_image, 0, this, 0);
    disconnect(m_nodeManager, 0, this, 0);
    disconnect(m_nodeModel, 0, m_nodeManager, 0);
    m_nodeManager->slotSetSelectedNodes(KisNodeList());

    m_canvas = 0;
}

void LayerBox::showEvent(QShowEvent *event)
{
    QDockWidget::showEvent(event);

    if (m_canvas) {
        m_nodeModel->setIdleTaskManager(m_canvas->viewManager()->idleTasksManager());
    }
}

void LayerBox::hideEvent(QHideEvent *event)
{
    QDockWidget::hideEvent(event);
    m_nodeModel->setIdleTaskManager(0);
}

void LayerBox::notifyImageDeleted()
{
    setCanvas(0);
}

void LayerBox::updateUI()
{
    if (!m_canvas) return;
    if (!m_nodeManager) return;

    KisNodeSP activeNode = m_nodeManager->activeNode();
    if (m_addStrip) m_addStrip->update();

    if (activeNode != m_activeNode) {
        // a blend mode previewed on the previous layer must not stay on it outside undo
        slotPreviewBlendMode(QString());
        m_activeNodeConnections.clear();
        m_activeNode = activeNode;

        if (activeNode) {
            KisPaintDeviceSP parentLayerDevice = activeNode->parent() ? activeNode->parent()->original() : 0;
            if (parentLayerDevice) {
                // update blending modes availability
                m_activeNodeConnections.addConnection(
                     parentLayerDevice, SIGNAL(colorSpaceChanged(const KoColorSpace*)),
                     this, SLOT(updateUI()));
            }

            m_activeNodeConnections.addConnection(
                    activeNode, SIGNAL(opacityChanged(quint8)),
                    this, SLOT(slotUpdateOpacitySlider(quint8)));
        }
    }

    m_wdgLayerBox->bnRaise->setEnabled(activeNode && activeNode->isEditable(false) && (activeNode->nextSibling()
                                                                                       || (activeNode->parent() && activeNode->parent() != m_image->root())));
    m_wdgLayerBox->bnLower->setEnabled(activeNode && activeNode->isEditable(false) && (activeNode->prevSibling()
                                                                                       || (activeNode->parent() && activeNode->parent() != m_image->root())));

    m_wdgLayerBox->doubleOpacity->setEnabled(activeNode && activeNode->isEditable(false));

    m_wdgLayerBox->cmbComposite->setEnabled(activeNode && activeNode->isEditable(false));

    if (activeNode) {
        if (activeNode->inherits("KisColorizeMask") || activeNode->inherits("KisLayer")) {

            m_wdgLayerBox->doubleOpacity->setEnabled(true);

            if (!m_wdgLayerBox->doubleOpacity->isDragging()) {
                slotSetOpacity(activeNode->opacity() * 100.0 / 255);
            }

            const KoCompositeOp* compositeOp = activeNode->compositeOp();
            if (compositeOp) {
                /// the composite op works in the color space of the parent layer,
                /// not the active one.
                m_wdgLayerBox->cmbComposite->validate(compositeOp->colorSpace());
                slotSetCompositeOp(compositeOp);
            } else {
                m_wdgLayerBox->cmbComposite->setEnabled(false);
            }

            const KisGroupLayer *group = qobject_cast<const KisGroupLayer*>(activeNode.data());
            bool compositeSelectionActive = !(group && group->passThroughMode());

            m_wdgLayerBox->cmbComposite->setEnabled(compositeSelectionActive);
        } else if (activeNode->inherits("KisMask")) {
            m_wdgLayerBox->cmbComposite->setEnabled(false);
            m_wdgLayerBox->doubleOpacity->setEnabled(false);
        }
    }
}


/**
 * This method is called *only* when non-GUI code requested the
 * change of the current node
 */
void LayerBox::setCurrentNode(KisNodeSP node)
{
    /**
     * setCanvas() calls to node managed and layer box are coming out-of-sync,
     * so it might happen that setCurrentNode() call will arrive with a node
     * from a different image. We should check that and ignore such calls.
     *
     * TODO: make bootstrapping of layers-related structures a bit more
     * straight-forward. We need to have a single source of truth for the
     * "active layer", and all the initialization should happen in one
     * direction without cycles.
     */
    if (node && m_image && node->graphListener() != m_image.data()) {
        return;
    }

    m_filteringModel->setActiveNode(node);

    QModelIndex index = node ? m_filteringModel->indexFromNode(node) : QModelIndex();
    m_filteringModel->setData(index, true, KisNodeModel::ActiveRole);
    updateUI();
}

void LayerBox::slotModelReset()
{
    if(m_nodeModel->hasDummiesFacade()) {
        QItemSelection selection;
        Q_FOREACH (const KisNodeSP node, m_nodeManager->selectedNodes()) {
            const QModelIndex &idx = m_filteringModel->indexFromNode(node);
            if(idx.isValid()){
                QItemSelectionRange selectionRange(idx);
                selection << selectionRange;
            }
        }

        m_wdgLayerBox->listLayers->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
    }

    updateUI();
}

void LayerBox::slotSetCompositeOp(const KoCompositeOp* compositeOp)
{
    KoID opId = KoCompositeOpRegistry::instance().getKoID(compositeOp->id());

    m_wdgLayerBox->cmbComposite->blockSignals(true);
    m_wdgLayerBox->cmbComposite->selectCompositeOp(opId);
    m_wdgLayerBox->cmbComposite->blockSignals(false);
}

// range: 0-100
void LayerBox::slotSetOpacity(double opacity)
{
    Q_ASSERT(opacity >= 0 && opacity <= 100);
    m_wdgLayerBox->doubleOpacity->blockSignals(true);
    m_wdgLayerBox->doubleOpacity->setValue(opacity);
    m_wdgLayerBox->doubleOpacity->blockSignals(false);
}

void LayerBox::slotUpdateOpacitySlider(quint8 value) {
    double percentage = value * 100.0 / 255.0;

    m_wdgLayerBox->doubleOpacity->blockSignals(true);
    m_wdgLayerBox->doubleOpacity->setValue(percentage);
    m_wdgLayerBox->doubleOpacity->blockSignals(false);
}

void LayerBox::slotContextMenuRequested(const QPoint &pos, const QModelIndex &index)
{
    if (!m_canvas || !m_nodeManager) return;
    KisNodeList nodes = m_nodeManager->selectedNodes();
    KisNodeSP activeNode = m_nodeManager->activeNode();

    KisNodeSP node = index.isValid() ? m_filteringModel->nodeFromIndex(index) : KisNodeSP();
    if (node && !nodes.isEmpty() && activeNode) {
        // a layer's right click is its card
        showCard(index);
        return;
    }
    // empty rows: the list's own card
    auto *card = new LayerCard(this, KisNodeSP());
    card->popupBesideRow(QRect(pos, QSize(1, 1)), this);
}

QAction *LayerBox::addMenuEntry(QMenu *menu, QAction *action, const QString &label, bool onlyIfEnabled)
{
    if (!action || (onlyIfEnabled && !action->isEnabled())) return nullptr;
    // Krita's Title Case ("Merge Down") the app's way
    QString text = KisSentenceCase::of(label.isEmpty() ? action->text() : label);
    if (!action->shortcut().isEmpty()) {
        text += QLatin1Char('\t') + action->shortcut().toString(QKeySequence::NativeText);
    }
    QAction *entry = new QAction(text, menu);
    entry->setEnabled(action->isEnabled());
    // shown as a key cap; editing the shortcut edits the action's
    entry->setProperty("kisShortcutTarget", QVariant::fromValue<QObject *>(action));
    entry->setCheckable(action->isCheckable());
    entry->setChecked(action->isChecked());
    QPointer<QAction> target(action);
    connect(entry, &QAction::triggered, this, [target]() {
        if (target) target->trigger();
    });
    menu->addAction(entry);
    return entry;
}

QAction *LayerBox::addMenuEntry(QMenu *menu, const QString &id, const QString &label, bool onlyIfEnabled)
{
    if (!m_canvas) return nullptr;
    return addMenuEntry(menu, m_canvas->viewManager()->actionManager()->actionByName(id), label, onlyIfEnabled);
}

void LayerBox::fillNewLayerMenu(QMenu *kinds, bool below)
{
    addMenuEntry(kinds, "add_new_paint_layer", i18nc("@action:inmenu", "Paint Layer"));
    if (below) {
        QAction *entry = kinds->addAction(i18nc("@action:inmenu", "Paint Layer Below"));
        connect(entry, &QAction::triggered, this, &LayerBox::addLayerBelow);
    }
    addMenuEntry(kinds, "add_new_group_layer", i18nc("@action:inmenu", "Group"));
    if (KisAction *vector = m_canvas ? m_canvas->viewManager()->actionManager()->actionByName("add_new_shape_layer") : nullptr) {
        if (vector->isVisible()) addMenuEntry(kinds, vector, i18nc("@action:inmenu", "Vector Layer"));
    }
    addMenuEntry(kinds, "add_new_adjustment_layer", i18nc("@action:inmenu", "Filter Layer…"));
    addMenuEntry(kinds, "add_new_fill_layer", i18nc("@action:inmenu", "Fill Layer…"));
    addMenuEntry(kinds, "add_new_file_layer", i18nc("@action:inmenu", "File Layer…"));
    addMenuEntry(kinds, "add_new_clone_layer", i18nc("@action:inmenu", "Clone"));
    addMenuEntry(kinds, "new_from_visible", i18nc("@action:inmenu", "From Visible"));
    kinds->addSeparator();
    addMenuEntry(kinds, "add_new_transparency_mask", i18nc("@action:inmenu", "Transparency Mask"));
    addMenuEntry(kinds, "add_new_filter_mask", i18nc("@action:inmenu", "Filter Mask…"));
    addMenuEntry(kinds, "add_new_fast_color_overlay_mask", i18nc("@action:inmenu", "Color Overlay Mask"));
    addMenuEntry(kinds, "add_new_colorize_mask", i18nc("@action:inmenu", "Colorize Mask"));
    addMenuEntry(kinds, "add_new_transform_mask", i18nc("@action:inmenu", "Transform Mask"));
    addMenuEntry(kinds, "add_new_selection_mask", i18nc("@action:inmenu", "Local Selection"));
}

void LayerBox::addLayerAbove(const QModelIndex &index)
{
    // new layers go above the current one: make it that row
    NodeView *view = m_wdgLayerBox->listLayers;
    view->setCurrentIndex(index);
    view->selectionModel()->select(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    slotAddLayerBnClicked();
}

void LayerBox::startFiltering(const QString &typed)
{
    layerFilterWidget->show();
    layerFilterWidget->startTextFilter(typed);
}

void LayerBox::placeRowControls()
{
    NodeView *view = m_wdgLayerBox->listLayers;
    const QModelIndex current = view->currentIndex();
    const QModelIndex main = current.isValid() ? current.sibling(current.row(), NodeView::DEFAULT_COL) : QModelIndex();
    const QRect row = main.isValid() ? view->visualRect(main) : QRect();
    if (!m_canvas || row.isEmpty() || !view->viewport()->rect().intersects(row)) {
        if (m_rowControls->isVisible()) m_rowControls->hide();
        return;
    }
    updateRowShown();
    auto *delegate = qobject_cast<NodeDelegate *>(view->itemDelegate());
    QRect rect = delegate ? delegate->inlineControlsRect(main, row, view->layoutDirection()) : QRect();
    // the blend mode where the controls begin (the second line's start in tall rows), the opacity after it
    const bool rtl = view->layoutDirection() == Qt::RightToLeft;
    if (!rect.isEmpty()) {
        rect = QRect(rtl ? rect.right() + 1 - m_modeWidth : rect.left(), rect.top(), m_modeWidth, rect.height());
        if (delegate && !delegate->isTall()) {
            const QRect opacity = delegate->opacityRect(main, row, view->layoutDirection());
            if (!opacity.isEmpty()) rect.moveLeft(rtl ? opacity.right() + 1 : opacity.left() - m_modeWidth);
        } else {
            // a tall row's line is as tall as its text: the box's margins go outside it, or "Multiply" loses its tails
            const QMargins margins = m_rowControls->layout()->contentsMargins();
            rect.adjust(0, -margins.top(), 0, margins.bottom());
        }
    }
    if (rect.isEmpty() || !view->property("rowModeShown").toBool()) {
        if (m_rowControls->isVisible()) m_rowControls->hide();
        return;
    }
    if (m_rowControls->geometry() != rect) m_rowControls->setGeometry(rect);
    if (!m_rowControls->isVisible()) m_rowControls->show();
}

void LayerBox::quietenMode()
{
    // quieter than the layer's name, from the list's own colors: set once, the box kept the theme it started with
    QComboBox *mode = m_wdgLayerBox->cmbComposite;
    QPalette palette = m_wdgLayerBox->listLayers->viewport()->palette();
    for (QPalette::ColorRole role : {QPalette::ButtonText, QPalette::Text, QPalette::WindowText}) {
        // nearly the name's own ink: over the current row's highlight and a color label any quieter faded away
        palette.setColor(role, KisModernStyle::mix(KisModernStyle::secondaryInk(palette.color(role)), palette.color(role), 0.8));
    }
    mode->setPalette(palette);
}

void LayerBox::updateRowShown()
{
    NodeView *view = m_wdgLayerBox->listLayers;
    auto *delegate = qobject_cast<NodeDelegate *>(view->itemDelegate());
    const QModelIndex current = view->currentIndex();
    // on hover, or always for fingers: the mode even when it is the usual one, the opacity even when full
    const bool hovered = KisTouchMode::isActive()
                         || (m_hoverRow.isValid() && current.isValid() && m_hoverRow.row() == current.row() && m_hoverRow.parent() == current.parent());
    bool usualMode = true;
    bool full = true;
    if (KisNodeSP node = m_activeNode) {
        const QString usual = node->inherits("KisAdjustmentLayer") ? COMPOSITE_COPY : node->inherits("KisColorizeMask") ? COMPOSITE_BEHIND : COMPOSITE_OVER;
        usualMode = node->compositeOpId() == usual;
        full = node->opacity() == OPACITY_OPAQUE_U8;
    }
    // a name being typed has the whole row
    const bool renaming = delegate && delegate->isRenaming();
    const bool mode = !renaming && (hovered || !usualMode);
    // a full opacity says nothing, and appearing on hover it pushed the mode aside: shown only when below full
    // (touch mode keeps it, a finger can't drag a row's opacity as precisely)
    const bool opacity = !renaming && (!full || KisTouchMode::isActive());
    const int width = (mode ? m_modeWidth : 0) + (opacity && delegate ? delegate->opacityWidth() : 0);
    if (view->property("rowModeShown").toBool() == mode && view->property("rowOpacityShown").toBool() == opacity
        && view->property("rowControlsWidth").toInt() == width && view->property("rowModeWidth").toInt() == m_modeWidth) {
        return;
    }
    view->setProperty("rowModeShown", mode);
    view->setProperty("rowOpacityShown", opacity);
    view->setProperty("rowModeWidth", m_modeWidth);
    view->setProperty("rowControlsWidth", width);
    view->viewport()->update();
}

void LayerBox::typeOpacity()
{
    NodeView *view = m_wdgLayerBox->listLayers;
    auto *delegate = qobject_cast<NodeDelegate *>(view->itemDelegate());
    const QModelIndex current = view->currentIndex();
    const QModelIndex main = current.isValid() ? current.sibling(current.row(), NodeView::DEFAULT_COL) : QModelIndex();
    KisNodeSP node = m_activeNode;
    if (!delegate || !main.isValid() || !node || !node->isEditable(false)) return;
    const QRect rect = delegate->opacityRect(main, view->visualRect(main), view->layoutDirection());
    if (rect.isEmpty()) return;
    const QString now = QString::number(qRound(node->opacity() * 100.0 / 255.0));
    KisNodeWSP edited = node;
    // the number written there gives way to the one typed
    view->setProperty("rowOpacityTyped", true);
    QLineEdit *editor = KisStudioInlineEdit::open(view->viewport(), rect, now, Qt::AlignRight | Qt::AlignVCenter, view->font(), [this, edited](const QString &typed) {
        bool ok = false;
        const double percent = QString(typed).remove(QLatin1Char('%')).trimmed().toDouble(&ok);
        if (!ok || !edited || !m_nodeManager) return;
        setRowOpacity(KisNodeSP(edited), convertOpacityToInt(qBound(0.0, percent, 100.0)));
    });
    QPointer<NodeView> shown = view;
    if (editor) {
        connect(editor, &QObject::destroyed, this, [shown]() {
            if (!shown) return;
            shown->setProperty("rowOpacityTyped", false);
            shown->viewport()->update();
        });
    }
    view->viewport()->update();
}

QModelIndex LayerBox::gapAt(const QPoint &pos, int *gapY) const
{
    NodeView *view = m_wdgLayerBox->listLayers;
    const QModelIndex at = static_cast<QAbstractItemView *>(view)->indexAt(pos);
    if (!at.isValid()) return QModelIndex();
    const QModelIndex main = at.sibling(at.row(), NodeView::DEFAULT_COL);
    const QRect row = view->visualRect(main);
    const int band = 3;
    if (pos.y() - row.top() <= band) {
        *gapY = row.top();
        return main;
    }
    if (row.bottom() - pos.y() <= band) {
        const QModelIndex below = view->indexBelow(main);
        if (below.isValid()) {
            *gapY = row.bottom() + 1;
            return below.sibling(below.row(), NodeView::DEFAULT_COL);
        }
    }
    return QModelIndex();
}

bool LayerBox::eventFilter(QObject *watched, QEvent *event)
{
    NodeView *view = m_wdgLayerBox->listLayers;
    if (watched == m_wdgLayerBox->cmbComposite) {
        // a press on the mode is a press on the row: dragged sideways it is the opacity, as anywhere on the row;
        // only a click opens the modes (a drag in them picked a mode by accident)
        const QEvent::Type type = event->type();
        // a right-click on the mode is a right-click on the row: the layer's menu
        if (type == QEvent::ContextMenu) {
            const QModelIndex current = view->currentIndex();
            if (current.isValid()) slotContextMenuRequested(static_cast<QContextMenuEvent *>(event)->globalPos(), current.sibling(current.row(), NodeView::DEFAULT_COL));
            return true;
        }
        if (type != QEvent::MouseButtonPress && type != QEvent::MouseMove && type != QEvent::MouseButtonRelease
            && type != QEvent::MouseButtonDblClick) {
            return QWidget::eventFilter(watched, event);
        }
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick) {
            if (mouse->button() != Qt::LeftButton) return QWidget::eventFilter(watched, event);
            m_modePressed = true;
            m_modePressAt = mouse->globalPos();
        } else if (!m_modePressed) {
            return QWidget::eventFilter(watched, event);
        }
        QWidget *viewport = view->viewport();
        QMouseEvent forwarded(type == QEvent::MouseButtonDblClick ? QEvent::MouseButtonPress : type, viewport->mapFromGlobal(mouse->globalPos()),
                              mouse->globalPos(), mouse->button(), mouse->buttons(), mouse->modifiers());
        QApplication::sendEvent(viewport, &forwarded);
        if (type == QEvent::MouseButtonRelease) {
            m_modePressed = false;
            if ((mouse->globalPos() - m_modePressAt).manhattanLength() <= KisModernStyle::dragDistance(mouse)) {
                QComboBox *mode = m_wdgLayerBox->cmbComposite;
                QTimer::singleShot(0, mode, [mode]() { mode->showPopup(); });
            }
        }
        return true;
    }
    if (watched == view->viewport()) {
        if (m_colorDrop && m_colorDrop->filter(event)) return true;
        switch (event->type()) {
        case QEvent::PaletteChange:
            // another theme
            quietenMode();
            break;
        case QEvent::Paint:
            // the controls follow the row when scrolled, resized or another layer is selected
            placeRowControls();
            break;
        case QEvent::MouseMove: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            const QModelIndex under = static_cast<QAbstractItemView *>(view)->indexAt(mouse->pos());
            if (QPersistentModelIndex(under) != m_hoverRow) {
                m_hoverRow = under;
                updateRowShown();
            }
            if (m_opacityPress.isValid() && (mouse->buttons() & Qt::LeftButton) && handleOpacityDrag(mouse->pos(), mouse->modifiers() & Qt::ShiftModifier)) {
                return true;
            }
            // a row pressed on that went away mid-press decides nothing
            if (!m_opacityPress.isValid() && !m_opacityScrubbing) view->setMoveWaits(false);
            // its release went elsewhere (a window that came up under the pointer): the drag is over
            if (!(mouse->buttons() & Qt::LeftButton) && (m_opacityScrubbing || m_opacityPress.isValid())) {
                m_opacityScrubbing = false;
                m_opacityPress = QModelIndex();
                view->setMoveWaits(false);
                m_opacityScrub->hide();
                view->viewport()->unsetCursor();
            }
            int y = 0;
            // a mouse only: touch adds layers from the strip or the menu
            const QModelIndex gap = (mouse->buttons() == Qt::NoButton && mouse->source() == Qt::MouseEventNotSynthesized)
                                        ? gapAt(mouse->pos(), &y) : QModelIndex();
            // "+" only once the pointer rests in the gap: passing through or a quick click picks the nearer row
            if (gap != QModelIndex(m_gapIndex)) {
                m_gapIndicator->hide();
                m_gapTimer->stop();
            }
            m_gapIndex = gap;
            if (gap.isValid()) {
                const QRect row = view->visualRect(gap);
                m_gapIndicator->setGeometry(row.left(), y - 6, view->viewport()->width() - row.left(), 12);
                if (!m_gapIndicator->isVisible()) m_gapTimer->start();
            } else {
                m_gapIndicator->hide();
                m_gapTimer->stop();
            }
            break;
        }
        case QEvent::Leave:
            m_gapIndicator->hide();
            m_gapTimer->stop();
            m_gapIndex = QModelIndex();
            m_hoverRow = QModelIndex();
            updateRowShown();
            break;
        case QEvent::MouseButtonDblClick:
        case QEvent::ContextMenu: {
            // on the opacity: a double-click types it (the current layer's), a right-click makes it full (any row's)
            auto *delegate = qobject_cast<NodeDelegate *>(view->itemDelegate());
            const QPoint pos = event->type() == QEvent::ContextMenu ? static_cast<QContextMenuEvent *>(event)->pos() : static_cast<QMouseEvent *>(event)->pos();
            const QModelIndex at = static_cast<QAbstractItemView *>(view)->indexAt(pos);
            const QModelIndex main = at.isValid() ? at.sibling(at.row(), NodeView::DEFAULT_COL) : QModelIndex();
            if (!delegate || !main.isValid()) break;
            const QRect row = view->visualRect(main);
            if (event->type() == QEvent::ContextMenu) {
                if (!delegate->shownOpacityRect(main, row, view->layoutDirection()).contains(pos)) break;
                KisNodeSP node = m_filteringModel ? m_filteringModel->nodeFromIndex(main) : KisNodeSP();
                if (node && node->isEditable(false) && m_nodeManager) setRowOpacity(node, OPACITY_OPAQUE_U8);
            } else {
                if (!delegate->opacityRect(main, row, view->layoutDirection()).contains(pos)) break;
                typeOpacity();
            }
            return true;
        }
        case QEvent::MouseButtonPress: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            view->setMoveWaits(false);
            int y = 0;
            if (mouse->button() == Qt::LeftButton && m_gapIndicator->isVisible() && m_gapIndex.isValid()
                && gapAt(mouse->pos(), &y).isValid()) {
                const QModelIndex gap = m_gapIndex;
                m_gapIndicator->hide();
                addLayerAbove(gap);
                return true;
            }
            // maybe the start of an opacity drag; not on the eye, whose drag shows or hides the rows passed
            const QModelIndex pressed = static_cast<QAbstractItemView *>(view)->indexAt(mouse->pos());
            m_opacityPress = mouse->button() == Qt::LeftButton && pressed.column() != NodeView::VISIBILITY_COL ? QPersistentModelIndex(pressed) : QPersistentModelIndex();
            m_opacityPressPos = mouse->pos();
            // further than a drag starts at: far enough to tell sideways from up or down, and before the list's own drag
            m_opacitySlop = 3 * KisModernStyle::dragDistance(mouse);
            m_opacityScrubbing = false;
            // the rows move only once this has decided the drag isn't the opacity
            view->setMoveWaits(m_opacityPress.isValid());
            break;
        }
        case QEvent::MouseButtonRelease:
            view->setMoveWaits(false);
            if (m_opacityScrubbing) {
                m_opacityScrubbing = false;
                m_opacityPress = QModelIndex();
                m_opacityScrub->hide();
                view->viewport()->unsetCursor();
                m_nodeOpacityCompressor.stop();
                if (qRound(m_newOpacity) == 0 && m_opacityNode && m_canvas && rowTargets(m_opacityNode).size() <= 1) {
                    // let go at nothing: hidden, keeping the opacity it had, however faint (the opacity steps undo
                    // each other, so hiding is the one step)
                    m_newOpacity = m_opacityOriginal;
                    m_changedOpacityNode = m_opacityNode;
                    slotOpacityChanged();
                    KisBaseNode::PropertyList props = m_opacityNode->sectionModelProperties();
                    for (KisBaseNode::Property &prop : props) {
                        if (prop.id == KisLayerPropertiesIcons::visible.id()) prop.state = false;
                    }
                    KisNodePropertyListCommand::setNodePropertiesAutoUndo(m_opacityNode, m_canvas->image(), props);
                } else {
                    // the last value now, not after the compressor's wait
                    slotOpacityChanged();
                }
                return true;
            }
            m_opacityPress = QModelIndex();
            break;
        case QEvent::Wheel: {
            // Ctrl+wheel sizes the rows
            auto *wheel = static_cast<QWheelEvent *>(event);
            if (wheel->modifiers() & Qt::ControlModifier) {
                const int steps = KisModernStyle::wheelSteps(wheel, watched);
                if (steps) thumbnailSizeSlider->setValue(thumbnailSizeSlider->value() + 5 * steps);
                return true;
            }
            break;
        }
        default:
            break;
        }
    } else if (watched == view && event->type() == QEvent::KeyPress) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_F && key->modifiers() == Qt::ControlModifier) {
            startFiltering(QString());
            return true;
        }
    } else if (event->type() == QEvent::KeyPress
               && (static_cast<QKeyEvent *>(event)->key() == Qt::Key_Return || static_cast<QKeyEvent *>(event)->key() == Qt::Key_Enter)
               && layerFilterWidget->isAncestorOf(qobject_cast<QWidget *>(watched))) {
        // the filter stays as typed; the keys go back to the canvas
        KisStudioTools::focusCanvas(this);
        return true;
    } else if (event->type() == QEvent::KeyPress && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape
               && layerFilterWidget->isAncestorOf(qobject_cast<QWidget *>(watched))) {
        layerFilterWidget->reset();
        layerFilterWidget->hide();
        view->setFocus();
        return true;
    }
    return QDockWidget::eventFilter(watched, event);
}

bool LayerBox::handleOpacityDrag(const QPoint &pos, bool fine)
{
    NodeView *view = m_wdgLayerBox->listLayers;
    if (m_opacityScrubbing && fine != m_opacityFine) {
        // continue from the current value at the other speed
        m_opacityStart = m_newOpacity;
        m_opacityPressPos = pos;
    }
    m_opacityFine = fine;
    const QPoint delta = pos - m_opacityPressPos;
    if (!m_opacityScrubbing) {
        if (delta.manhattanLength() < m_opacitySlop) {
            return false;
        }
        // mostly sideways; anything else is the list's (moving the layer, scrolling)
        KisNodeSP node = m_filteringModel ? m_filteringModel->nodeFromIndex(m_opacityPress) : KisNodeSP();
        if (qAbs(delta.x()) < 2 * qAbs(delta.y()) || !node || !node->isEditable(false)) {
            m_opacityPress = QModelIndex();
            view->setMoveWaits(false);
            return false;
        }
        m_opacityScrubbing = true;
        m_opacityNode = node;
        m_opacityStart = node->opacity() * 100.0 / 255.0;
        m_opacityOriginal = m_opacityStart;
        view->viewport()->setCursor(Qt::SizeHorCursor);
        // counted from here, so the value doesn't jump by the distance that made it a drag
        m_opacityPressPos = pos;
        return true;
    }
    if (!m_opacityNode) {
        return true;
    }
    // the row's width is the whole range
    const QRect row = view->visualRect(m_opacityPress);
    const qreal percent = qBound(0.0, m_opacityStart + (fine ? 0.25 : 1.0) * delta.x() * 100.0 / qMax(80, view->viewport()->width() - row.left()), 100.0);
    m_newOpacity = percent;
    m_changedOpacityNode = m_opacityNode;
    m_nodeOpacityCompressor.start();
    if (m_opacityNode == m_activeNode) {
        QSignalBlocker blocker(m_wdgLayerBox->doubleOpacity);
        m_wdgLayerBox->doubleOpacity->setValue(percent);
    }
    m_opacityScrub->setGeometry(row.left(), row.top(), view->viewport()->width() - row.left(), row.height());
    m_opacityScrub->setValue(percent);
    m_opacityScrub->show();
    m_opacityScrub->raise();
    return true;
}

void LayerBox::slotRmClicked()
{
    if (!m_canvas) return;
    m_nodeManager->removeNode();
}

void LayerBox::slotRaiseClicked()
{
    if (!m_canvas) return;
    m_nodeManager->raiseNode();
}

void LayerBox::slotLowerClicked()
{
    if (!m_canvas) return;
    m_nodeManager->lowerNode();
}

void LayerBox::slotPropertiesClicked()
{
    if (!m_canvas) return;
    if (KisNodeSP active = m_nodeManager->activeNode()) {
        // in the Studio, a layer whose properties are all on its row (and in Settings) shows its card; filter, fill and
        // file layers and masks keep their own editors
        QWidget *window = m_canvas->viewManager()->mainWindowAsQWidget();
        const bool studio = window && window->property("studioLayoutActive").toBool();
        const bool onRow = active->inherits("KisPaintLayer") || active->inherits("KisGroupLayer") || active->inherits("KisShapeLayer")
                           || active->inherits("KisCloneLayer");
        if (studio && onRow) {
            const QModelIndex index = m_filteringModel->indexFromNode(active);
            if (index.isValid()) showCard(index);
            return;
        }
        // an effect's settings open on the canvas
        if (studio && m_canvas->viewManager()->filterManager()->editInline(active)) return;
        m_nodeManager->nodeProperties(active);
    }
}

void LayerBox::showCard(const QModelIndex &index)
{
    KisNodeSP node = m_filteringModel->nodeFromIndex(index);
    if (!node) return;
    NodeView *view = m_wdgLayerBox->listLayers;
    if (view->currentIndex().sibling(view->currentIndex().row(), 0) != index.sibling(index.row(), 0)) view->setCurrentIndex(index);
    const QRect row = view->visualRect(index.sibling(index.row(), NodeView::DEFAULT_COL));
    auto *card = new LayerCard(this, node);
    card->popupBesideRow(QRect(view->viewport()->mapToGlobal(row.topLeft()), row.size()), this);
}

void LayerBox::slotChangeCloneSourceClicked()
{
    if (!m_canvas) return;
    m_nodeManager->changeCloneSource();
}

void LayerBox::slotCompositeOpChanged(int index)
{
    Q_UNUSED(index);
    if (!m_canvas) return;
    if (m_restorePending) restorePreview(true);

    QString compositeOp = m_wdgLayerBox->cmbComposite->selectedCompositeOp().id();
    setRowCompositeOp(m_activeNode, compositeOp);
}

void LayerBox::slotPreviewBlendMode(const QString &id)
{
    // shows the mode highlighted in the picker without undo commands; the original is restored
    // before a picked one is applied through slotCompositeOpChanged() as one undo step
    if (!id.isEmpty()) {
        if (!m_canvas || !m_activeNode || !m_activeNode->isEditable(false)) {
            return;
        }
        // a layer still waiting for its own mode back gets it first; the same layer just previews on
        if (m_restorePending && m_previewNode != m_activeNode) restorePreview(true);
        m_restorePending = false;
        if (!m_previewNode) {
            m_previewNode = m_activeNode;
            m_previewImage = m_image;
            m_previewOriginalOp = m_activeNode->compositeOpId();
        }
        // the merge threads read the op: change it only while they are stopped, retrying
        // shortly rather than waiting for a heavy update to finish
        KisImageSP image = m_previewImage;
        m_pendingPreviewOp.clear();
        if (m_previewNode->compositeOpId() != id && image) {
            if (image->tryBarrierLock()) {
                m_previewNode->setCompositeOpId(id);
                image->unlock();
                m_previewNode->setDirty();
            } else {
                m_pendingPreviewOp = id;
                QTimer::singleShot(KisFrameRate::frameMs(), this, [this, id]() {
                    if (m_pendingPreviewOp == id) slotPreviewBlendMode(id);
                });
            }
        }
    } else if (m_previewNode) {
        m_pendingPreviewOp.clear();
        restorePreview(false);
    }
}

void LayerBox::restorePreview(bool wait)
{
    KisImageSP image = m_previewImage;
    if (m_previewNode && image && m_previewNode->compositeOpId() != m_previewOriginalOp) {
        // closing the picker doesn't wait for a heavy update to finish; picking a mode does, so its undo step
        // starts from the real one
        if (wait) {
            image->barrierLock();
        } else if (!image->tryBarrierLock()) {
            m_restorePending = true;
            QTimer::singleShot(KisFrameRate::frameMs(), this, [this]() {
                if (m_restorePending) restorePreview(false);
            });
            return;
        }
        m_previewNode->setCompositeOpId(m_previewOriginalOp);
        image->unlock();
        m_previewNode->setDirty();
    }
    m_restorePending = false;
    m_previewNode = nullptr;
    m_previewImage = nullptr;
}

void LayerBox::slotOpacityChanged()
{
    if (!m_canvas) return;
    setRowOpacity(m_changedOpacityNode, convertOpacityToInt(m_newOpacity));
}

KisNodeList LayerBox::rowTargets(KisNodeSP node) const
{
    if (!node || !m_nodeManager) return KisNodeList();
    const KisNodeList chosen = m_nodeManager->selectedNodes();
    return chosen.size() > 1 && chosen.contains(node) ? chosen : KisNodeList{node};
}

void LayerBox::setRowOpacity(KisNodeSP node, quint8 opacity)
{
    const KisNodeList nodes = rowTargets(node);
    if (nodes.size() <= 1) {
        if (node) m_nodeManager->setNodeOpacity(node, opacity);
        return;
    }
    if (!m_image) return;
    // one step for all of them, merged with the next as one layer's are, so a drag is one undo
    KisProcessingApplicator applicator(m_image, nullptr, KisProcessingApplicator::NONE, KisImageSignalVector(),
                                       kundo2_i18n("Change opacity"), nullptr, KisCommandUtils::ChangeNodeOpacityId);
    for (KisNodeSP each : nodes) {
        if (each->isEditable(false)) applicator.applyCommand(new KisNodeOpacityCommand(each, opacity));
    }
    applicator.end();
}

void LayerBox::setRowCompositeOp(KisNodeSP node, const QString &id)
{
    const KisNodeList nodes = rowTargets(node);
    if (nodes.size() <= 1) {
        m_nodeManager->nodeCompositeOpChanged(m_nodeManager->activeColorSpace()->compositeOp(id));
        return;
    }
    if (!m_image) return;
    KisProcessingApplicator applicator(m_image, nullptr, KisProcessingApplicator::NONE, KisImageSignalVector(),
                                       kundo2_i18n("Change blend mode"), nullptr, KisCommandUtils::ChangeNodeCompositeOpId);
    for (KisNodeSP each : nodes) {
        if (each->isEditable(false)) applicator.applyCommand(new KisNodeCompositeOpCommand(each, id));
    }
    applicator.end();
}

void LayerBox::slotOpacitySliderMoved(qreal opacity)
{
    m_newOpacity = opacity;
    m_changedOpacityNode = m_activeNode;
    m_nodeOpacityCompressor.start();
}

void LayerBox::slotCollapsed(const QModelIndex &index)
{
    KisNodeSP node = m_filteringModel->nodeFromIndex(index);
    if (node) {
        node->setCollapsed(true);
    }
}

void LayerBox::slotExpanded(const QModelIndex &index)
{
    KisNodeSP node = m_filteringModel->nodeFromIndex(index);
    if (node) {
        node->setCollapsed(false);
    }
}

void LayerBox::slotSelectOpaque()
{
    if (!m_canvas) return;
    QAction *action = m_canvas->viewManager()->actionManager()->actionByName("selectopaque");
    if (action) {
        action->trigger();
    }
}

void LayerBox::slotNodeCollapsedChanged()
{
    if (m_nodeModel->hasDummiesFacade()) {
        expandNodesRecursively(m_image->rootLayer(), m_filteringModel, m_wdgLayerBox->listLayers);
    }
}

inline bool isSelectionMask(KisNodeSP node)
{
    return dynamic_cast<KisSelectionMask*>(node.data());
}

KisNodeSP LayerBox::findNonHidableNode(KisNodeSP startNode)
{
    if (KisNodeManager::isNodeHidden(startNode, true) &&
            startNode->parent() &&
            !startNode->parent()->parent()) {


        KisNodeSP node = startNode->prevSibling();
        while (node && KisNodeManager::isNodeHidden(node, true)) {
            node = node->prevSibling();
        }

        if (!node) {
            node = startNode->nextSibling();
            while (node && KisNodeManager::isNodeHidden(node, true)) {
                node = node->nextSibling();
            }
        }

        if (!node) {
            node = m_image->root()->lastChild();
            while (node && KisNodeManager::isNodeHidden(node, true)) {
                node = node->prevSibling();
            }
        }

        KIS_ASSERT_RECOVER_NOOP(node && "cannot activate any node!");
        startNode = node;
    }

    return startNode;
}

void LayerBox::slotEditGlobalSelection(bool showSelections)
{
    KisNodeSP lastActiveNode = m_nodeManager->activeNode();
    KisNodeSP activateNode = lastActiveNode;
    KisSelectionMaskSP globalSelectionMask;

    if (!showSelections) {
        activateNode =
            m_savedNodeBeforeEditSelectionMode ?
                KisNodeSP(m_savedNodeBeforeEditSelectionMode) :
                findNonHidableNode(activateNode);
    }

    m_nodeModel->setShowGlobalSelection(showSelections);

    globalSelectionMask = m_image->rootLayer()->selectionMask();

    // try to find deactivated, but visible masks
    if (!globalSelectionMask) {
        KoProperties properties;
        properties.setProperty("visible", true);
        QList<KisNodeSP> masks = m_image->rootLayer()->childNodes(QStringList("KisSelectionMask"), properties);
        if (!masks.isEmpty()) {
            globalSelectionMask = dynamic_cast<KisSelectionMask*>(masks.first().data());
        }
    }

    // try to find at least any selection mask
    if (!globalSelectionMask) {
        KoProperties properties;
        QList<KisNodeSP> masks = m_image->rootLayer()->childNodes(QStringList("KisSelectionMask"), properties);
        if (!masks.isEmpty()) {
            globalSelectionMask = dynamic_cast<KisSelectionMask*>(masks.first().data());
        }
    }

    if (globalSelectionMask) {
        if (showSelections) {
            activateNode = globalSelectionMask;
        }
    }

    if (activateNode != lastActiveNode) {
        m_nodeManager->slotNonUiActivatedNode(activateNode);
    } else if (lastActiveNode) {
        setCurrentNode(lastActiveNode);
    }

    if (showSelections && !globalSelectionMask) {
        KisProcessingApplicator applicator(m_image, 0,
                                           KisProcessingApplicator::NONE,
                                           KisImageSignalVector(),
                                           kundo2_i18n("Quick Selection Mask"));

        applicator.applyCommand(
            new KisLayerUtils::KeepNodesSelectedCommand(
                m_nodeManager->selectedNodes(), KisNodeList(),
                lastActiveNode, 0, m_image, false),
            KisStrokeJobData::SEQUENTIAL, KisStrokeJobData::EXCLUSIVE);
        applicator.applyCommand(new KisSetEmptyGlobalSelectionCommand(m_image),
                                KisStrokeJobData::SEQUENTIAL,
                                KisStrokeJobData::EXCLUSIVE);
        applicator.applyCommand(new KisLayerUtils::SelectGlobalSelectionMask(m_image),
                                KisStrokeJobData::SEQUENTIAL,
                                KisStrokeJobData::EXCLUSIVE);

        applicator.end();
    } else if (!showSelections &&
               globalSelectionMask &&
               globalSelectionMask->selection()->selectedRect().isEmpty()) {

        KisProcessingApplicator applicator(m_image, 0,
                                           KisProcessingApplicator::NONE,
                                           KisImageSignalVector(),
                                           kundo2_i18n("Cancel Quick Selection Mask"));
        applicator.applyCommand(new KisSetGlobalSelectionCommand(m_image, 0), KisStrokeJobData::SEQUENTIAL, KisStrokeJobData::EXCLUSIVE);
        applicator.end();
    }

    if (showSelections) {
        m_savedNodeBeforeEditSelectionMode = lastActiveNode;
    }
}

void LayerBox::selectionChanged(const QModelIndexList &selection)
{
    if (!m_nodeManager) return;

    /**
     * When the user clears the extended selection by clicking on the
     * empty area of the docker, the selection should be reset on to
     * the active layer, which might be even unselected(!).
     */
    if (selection.isEmpty() && m_nodeManager->activeNode()) {
        QModelIndex selectedIndex =
                m_filteringModel->indexFromNode(m_nodeManager->activeNode());

        m_wdgLayerBox->listLayers->selectionModel()->
                setCurrentIndex(selectedIndex, QItemSelectionModel::ClearAndSelect);
        return;
    }

    QList<KisNodeSP> selectedNodes;
    Q_FOREACH (const QModelIndex &idx, selection) {
        // Precaution because node manager doesn't like duplicates in that list.
        // NodeView Selection behavior is SelectRows, although currently only column 0 allows selections.
        if (idx.column() != 0) {
            continue;
        }
        selectedNodes << m_filteringModel->nodeFromIndex(idx);
    }

    m_nodeManager->slotSetSelectedNodes(selectedNodes);
    updateUI();
}

void LayerBox::slotAdjustCurrentBeforeRemoveRows(const QModelIndex &parent, int start, int end)
{
    /**
     * Qt has changed its behavior when deleting an item. Previously
     * the selection priority was on the next item in the list, and
     * now it has changed to the previous item. Here we just adjust
     * the selected item after the node removal.
     *
     * This method is called right before the Qt's beginRemoveRows()
     * is called, that is we make sure that Qt will never have to
     * adjust the position of the removed cursor.
     *
     * See bug: https://bugs.kde.org/show_bug.cgi?id=345601
     */

    QModelIndex currentIndex = m_wdgLayerBox->listLayers->currentIndex();
    QAbstractItemModel *model = m_filteringModel;

    if (currentIndex.isValid() && parent == currentIndex.parent()
            && currentIndex.row() >= start && currentIndex.row() <= end) {
        QModelIndex old = currentIndex;

        if (model && end < model->rowCount(parent) - 1) // there are rows left below the change
            currentIndex = model->index(end + 1, old.column(), parent);
        else if (model && start > 0) // there are rows left above the change
            currentIndex = model->index(start - 1, old.column(), parent);
        else // there are no rows left in the table
            currentIndex = QModelIndex();

        if (currentIndex.isValid() && currentIndex != old) {
            m_wdgLayerBox->listLayers->setCurrentIndex(currentIndex);
        }
    }
}

void LayerBox::slotNodeManagerChangedSelection(const KisNodeList &nodes)
{
    if (!m_nodeManager) return;

    QModelIndexList newSelection;
    Q_FOREACH(KisNodeSP node, nodes) {
        newSelection << m_filteringModel->indexFromNode(node);
    }

    QItemSelectionModel *model = m_wdgLayerBox->listLayers->selectionModel();

    if (KritaUtils::compareListsUnordered(newSelection, model->selectedRows())) {
        return;
    }

    QItemSelection selection;
    Q_FOREACH(const QModelIndex &idx, newSelection) {
        selection.select(idx, idx);
    }

    model->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
}

void LayerBox::slotRenameCurrentNode()
{
    m_wdgLayerBox->listLayers->edit(m_wdgLayerBox->listLayers->currentIndex());
}

void LayerBox::slotColorLabelChanged(int label)
{
    // only the layers picked: a group's label spreading to its layers couldn't be taken back with the group's
    Q_FOREACH (KisNodeSP selectedNode, m_nodeManager->selectedNodes()) {
        selectedNode->setColorLabelIndex(label);
    }
}

void LayerBox::updateAvailableLabels()
{
    if (!m_image) return;
    layerFilterWidget->updateColorLabels(m_image->root());
}

void LayerBox::updateLayerFiltering()
{
    m_filteringModel->setAcceptedLabels(layerFilterWidget->getActiveColors());
    m_filteringModel->setTextFilter(layerFilterWidget->getTextFilter());
}

void LayerBox::slotImageTimeChanged(int time)
{
    Q_UNUSED(time);
    updateUI();
}

void LayerBox::slotForgetAboutSavedNodeBeforeEditSelectionMode()
{
    m_savedNodeBeforeEditSelectionMode = 0;
}

void LayerBox::slotUpdateIcons() {
    m_wdgLayerBox->bnAdd->setIcon(KisIconUtils::loadIcon("addlayer"));
    m_wdgLayerBox->bnRaise->setIcon(KisIconUtils::loadIcon("arrowup"));
    m_wdgLayerBox->bnDelete->setIcon(KisIconUtils::loadIcon("deletelayer"));
    m_wdgLayerBox->bnLower->setIcon(KisIconUtils::loadIcon("arrowdown"));
    m_wdgLayerBox->bnProperties->setIcon(KisIconUtils::loadIcon("properties"));
    m_wdgLayerBox->bnDuplicate->setIcon(KisIconUtils::loadIcon("duplicatelayer"));
    m_wdgLayerBox->configureLayerDockerToolbar->setIcon(KisIconUtils::loadIcon("view-choose"));

    // call child function about needing to update icons
    m_wdgLayerBox->listLayers->slotUpdateIcons();
}

void LayerBox::toggleActiveLayerSolo() {
    NodeView* view = m_wdgLayerBox->listLayers;
    if (!view)
        return;

    KisNodeSP node = m_nodeManager->activeNode();
    if (!node)
        return;

    QModelIndex index = m_filteringModel->indexFromNode(node);
    if (!index.isValid())
        return;

    view->toggleSolo(index);
}

void LayerBox::slotUpdateThumbnailIconSize()
{
    KisConfig cfg(false);
    cfg.setLayerThumbnailSize(thumbnailSizeSlider->value());

    m_nodeModel->setPreferredThumnalSize(4 * int(thumbnailSizeSlider->value() * m_wdgLayerBox->listLayers->devicePixelRatioF()));
    m_wdgLayerBox->listLayers->slotConfigurationChanged();
}

void LayerBox::slotSyncThumbnailIconSize()
{
    m_nodeModel->setPreferredThumnalSize(4 * int(thumbnailSizeSlider->value() * m_wdgLayerBox->listLayers->devicePixelRatioF()));
}

void LayerBox::slotUpdateTreeIndentation()
{
    KisConfig cfg(false);
    if (indentationSlider->value() == cfg.layerTreeIndentation()) {
        return;
    }
    cfg.setLayerTreeIndentation(indentationSlider->value());
    m_wdgLayerBox->listLayers->slotConfigurationChanged();
}

void LayerBox::slotUpdateLayerInfoTextStyle()
{
    KisConfig cfg(false);
    if (infoTextCombobox->currentIndex() == cfg.layerInfoTextStyle()) {
        return;
    }
    cfg.setLayerInfoTextStyle((KisConfig::LayerInfoTextStyle)infoTextCombobox->currentIndex());
    m_wdgLayerBox->listLayers->slotConfigurationChanged();
    m_wdgLayerBox->listLayers->viewport()->update();
}


void LayerBox::slotUpdateUseLayerSelectionCheckbox()
{
    KisConfig cfg(false);
    if (layerSelectionCheckBox->isChecked() == cfg.useLayerSelectionCheckbox()) {
        return;
    }
    cfg.setUseLayerSelectionCheckbox(layerSelectionCheckBox->isChecked());
    m_wdgLayerBox->listLayers->slotConfigurationChanged();
    m_wdgLayerBox->listLayers->viewport()->update();
}

#include "moc_LayerBox.cpp"
