/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "widgets/KisPopupCloser.h"
#include "KisStudioBarButtons.h"

#include "KisStudioTiles.h"
#include "KisStudioTools.h"

#include "KisStudioBrushEditor.h"
#include "KisStudioControls.h"
#include "KisSettingsRegistry.h"
#include "KisViewManager.h"
#include "kis_canvas_resource_provider.h"
#include "kis_paintop_box.h"
#include "widgets/KisStudioValueRow.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QDrag>
#include <QElapsedTimer>
#include <QFrame>
#include <QHBoxLayout>
#include <QMimeData>
#include <QPointer>
#include <QSharedPointer>
#include <QTimer>

#include <KisModernStyle.h>
#include <KoCanvasController.h>
#include <KoToolManager.h>
#include <kactioncollection.h>
#include <KConfigGroup>
#include <KSharedConfig>
#include <brushengine/KisPaintOpPresetUpdateProxy.h>
#include <brushengine/kis_paintop_preset.h>
#include <utility>
#include <kis_config.h>
#include <kis_signal_auto_connection.h>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisStudioFind.h"
#include "KisStudioGlide.h"
#include "KisStudioGroups.h"
#include "KisStudioZoomButton.h"
#include "KisStudioItemButton.h"
#include "KisStudioItemCard.h"
#include "KisStudioItems.h"
#include "KisStudioStripLayout.h"
#include "KisStudioStayInside.h"
#include "KisStudioTints.h"
#include "KisStudioToolRail.h"
#include "kis_icon_utils.h"

namespace
{

const QString itemsKey = QStringLiteral("StudioBarItems");
const QString symmetryItem = KisStudioItems::symmetryKey();
const QString brushEditorItem = QStringLiteral("action:show_brush_editor");
const QString reloadItem = QStringLiteral("action:reload_preset_action");

QStringList defaultItems()
{
    // only what comes up by itself: what the brush does is in its editor (its chip, before these), the guides and the
    // view's looks under the zoom, what belongs to a layer in the layers panel; anything can be added
    return {reloadItem};
}

/// A look at the picture (flipped, in grays, blurred) shows as its \p button is pressed: let go quickly it stays, held it
/// was only a look
struct Look {
    QPointer<QAction> action;
    bool wasOn {true};
    QElapsedTimer held;

    static bool isLook(const QString &key)
    {
        static const QStringList looks = {QStringLiteral("action:mirror_canvas"), QStringLiteral("action:studio_value_view"), QStringLiteral("action:studio_squint")};
        return looks.contains(key);
    }

    static QSharedPointer<Look> of(QToolButton *button, QAction *action)
    {
        auto look = QSharedPointer<Look>::create();
        look->action = action;
        QObject::connect(button, &QToolButton::pressed, action, [look]() {
            look->wasOn = look->action->isChecked();
            look->held.start();
            if (!look->wasOn) look->action->setChecked(true);
        });
        // a click has turned it off again by now
        QObject::connect(button, &QToolButton::released, action, [look]() {
            if (look->wasOn) return;
            const bool clicked = !look->action->isChecked();
            look->action->setChecked(clicked && look->held.elapsed() < KisModernStyle::holdInterval());
        });
        return look;
    }

    /// The press became a drag: no look was meant
    void drop()
    {
        if (action && !wasOn) action->setChecked(false);
    }
};

/// The tools that paint with the brush, which are the ones symmetry and shapes apply to
bool brushTool(const QString &tool)
{
    static const QStringList tools = {QStringLiteral("KritaShape/KisToolBrush"), QStringLiteral("KritaShape/KisToolDyna"),
                                      QStringLiteral("KritaShape/KisToolMultiBrush"), QStringLiteral("KritaShape/KisToolLine"),
                                      QStringLiteral("KritaShape/KisToolRectangle"), QStringLiteral("KritaShape/KisToolEllipse"),
                                      QStringLiteral("KritaShape/KisToolSuperellipse"), QStringLiteral("KritaShape/KisToolCurveStroke"),
                                      QStringLiteral("KisToolPolygon"), QStringLiteral("KisToolPolyline"), QStringLiteral("KisToolPath"),
                                      QStringLiteral("KisToolPencil")};
    return tools.contains(tool);
}

/// The tools that paint, with a brush or by filling: eraser mode and alpha lock apply to them too
bool paints(const QString &tool)
{
    static const QStringList fills = {QStringLiteral("KritaFill/KisToolFill"), QStringLiteral("KritaFill/KisToolGradient"),
                                      QStringLiteral("KisToolEncloseAndFill")};
    return brushTool(tool) || fills.contains(tool);
}

const QString brushPrefix = QStringLiteral("brushsetting:");

} // namespace

struct KisStudioBarButtons::Private {
    KisMainWindow *mainWindow {nullptr};
    Place place {TopBar};
    /// A row, or a floating group's grid
    QLayout *layout {nullptr};
    QHBoxLayout *row {nullptr};
    KisStudioStripLayout *grid {nullptr};
    int columns {1};
    /// A tile's side in the grid
    int side {KisStudioToolRail::side};
    bool numbered {false};
    /// Where a press held in the space under the pointer adds a gap, or -1; that press, until it counts as held
    int hoverGap {-1};
    int heldGap {-1};
    QPoint heldAt;
    int heldReach {0};
    QTimer *gapHold {nullptr};
    QStringList items;
    /// The brush in use, followed for the button that puts it back
    KisSignalAutoConnectionsStore brushConnections;
    bool wasChanged {false};
    QList<QWidget *> widgets;
    QList<int> widgetItem;
    /// Where each item was before others came, went or moved, until they have been laid out
    QHash<QString, QPoint> from;
    /// The item in the hand; -1: none
    int lifted {-1};
    /// Paint in the hand stands where it is until it is held over the group
    int paint {-1};
    QFrame *indicator {nullptr};

    /// Items that couldn't be shown yet, since the actions behind them are made after the bar
    bool missing {false};

    /// The tool rail, which knows the tools, brushes and colors in every strip; null before it is made
    KisStudioToolRail *rail() const
    {
        return mainWindow->findChild<KisStudioToolRail *>();
    }

    /// Whether \p key can have a button here
    bool takes(const QString &key) const
    {
        KisStudioFind::Item item;
        return KisStudioToolRail::isTool(key) || key == symmetryItem || key.startsWith(KisStudioItems::gapPrefix()) || resolve(key, &item);
    }

    KisPaintOpPresetSP brush() const
    {
        KisViewManager *view = mainWindow->viewManager();
        return view && view->canvasResourceProvider() ? view->canvasResourceProvider()->currentPreset() : KisPaintOpPresetSP();
    }

    /// Whether the brush differs from how it was saved
    bool brushChanged() const
    {
        const KisPaintOpPresetSP preset = brush();
        return preset && preset->isDirty();
    }

    int iconSide() const { return grid ? side * 22 / KisStudioToolRail::side : 20; }
    /// How thick the grid is, \p across tiles wide
    int thicknessOf(int across) const { return across * (side + KisModernStyle::space1) - KisModernStyle::space1; }

    /// What adding \p key puts here (see KisStudioToolRail::itemOf())
    QString itemOf(const QString &key) const { return rail() ? rail()->itemOf(key) : key; }

    QStringList defaults() const { return place == TopBar ? defaultItems() : QStringList(); }

    /// The place in the layout of the item at \p index, or of the first after it
    int layoutIndex(int index) const
    {
        int at = 0;
        while (at < widgetItem.size() && widgetItem[at] < index) at++;
        return at;
    }

    /// What a button needs for \p key: a window action directly, anything else through Find
    bool resolve(const QString &key, KisStudioFind::Item *item) const
    {
        if (key.startsWith(QLatin1String("action:"))) {
            const QString name = key.mid(7);
            Q_FOREACH (QAction *action, KisStudioShortcuts::allActions(mainWindow)) {
                if (action->objectName() != name) continue;
                item->key = key;
                item->title = KisStudioShortcuts::plainText(action->text());
                // the brush editor's action has no icon of its own; its button had one
                item->icon = action->icon().isNull() && name == QLatin1String("show_brush_editor")
                    ? KisIconUtils::loadIcon(QStringLiteral("paintop_settings_02")) : action->icon();
                item->action = action;
                return true;
            }
        }
        if (KisStudioControls::isControl(key)) {
            item->key = key;
            item->title = key.mid(key.indexOf(QLatin1Char(':')) + 1);
            return true;
        }
        KisStudioFind *find = mainWindow->studioFind();
        return find && find->item(key, item);
    }
};

KisStudioBarButtons::KisStudioBarButtons(KisMainWindow *mainWindow, QWidget *parent, Place place)
    : QWidget(parent)
    , d(new Private)
{
    d->mainWindow = mainWindow;
    d->place = place;
    setObjectName(place == TopBar ? QStringLiteral("studioBarButtons") : QStringLiteral("studioGroupButtons"));
    setAcceptDrops(true);
    KisPopupCloser::markDragSource(this);
    if (place == Floating) {
        d->layout = d->grid = new KisStudioStripLayout();
        setLayout(d->grid);
        setMouseTracking(true);
        d->gapHold = new QTimer(this);
        d->gapHold->setSingleShot(true);
        connect(d->gapHold, &QTimer::timeout, this, [this]() {
            // still held where it was pressed: not let go, nor the group dragged away
            if (KisModernStyle::pointerHeld() && (QCursor::pos() - d->heldAt).manhattanLength() <= d->heldReach) insertGap(d->heldGap);
        });
    } else {
        d->layout = d->row = new QHBoxLayout(this);
        d->row->setContentsMargins(0, 0, 0, 0);
        setProperty(tiledProperty, true);
    }
    d->layout->setSpacing(d->grid ? KisModernStyle::space1 : tiledSpacing);

    d->indicator = new QFrame(this);
    d->indicator->setAutoFillBackground(true);
    d->indicator->setBackgroundRole(QPalette::Highlight);
    d->indicator->hide();
    d->indicator->setProperty("dropMark", true);

    if (place != Floating) d->items = KisConfig(true).readEntry<QStringList>(itemsKey, d->defaults());
    d->items.removeAll(KisStudioItems::colorsKey());
    // the brush's chip opens the brush editor: a bar saved with the editor's button loses it once, and keeps it if put back
    if (place == TopBar && !KisConfig(true).readEntry("StudioBarBrushEditorRetired", false)) {
        KisConfig cfg(false);
        cfg.writeEntry("StudioBarBrushEditorRetired", true);
        if (d->items.removeAll(brushEditorItem) && cfg.readEntry(itemsKey, QString()).size()) cfg.writeEntry(itemsKey, d->items);
    }
    // clipping (a layer's, in the layers panel) and shapes (in the brush editor, Stroke) leave a saved bar once, and
    // stay if put back
    if (place == TopBar && !KisConfig(true).readEntry("StudioBarSimplified", false)) {
        KisConfig cfg(false);
        cfg.writeEntry("StudioBarSimplified", true);
        const int removed = d->items.removeAll(QStringLiteral("action:studio_clip_below")) + d->items.removeAll(QStringLiteral("action:stroke_shapes"));
        if (removed && cfg.readEntry(itemsKey, QString()).size()) cfg.writeEntry(itemsKey, d->items);
    }
    // the eraser is a color, and alpha lock is one of the two things Stay inside keeps to: once, and stay if put back
    if (place == TopBar && !KisConfig(true).readEntry("StudioBarStayInside", false)) {
        KisConfig cfg(false);
        cfg.writeEntry("StudioBarStayInside", true);
        if (cfg.readEntry(itemsKey, QString()).size()) {
            d->items.removeAll(QStringLiteral("action:erase_action"));
            const int lock = d->items.indexOf(QStringLiteral("action:preserve_alpha"));
            if (lock >= 0) d->items[lock] = KisStudioStayInside::itemKey();
            cfg.writeEntry(itemsKey, d->items);
        }
    }
    // the bar as it came before it was made quieter, untouched, becomes the one it comes with now
    if (place == TopBar && !KisConfig(true).readEntry("StudioBarQuiet", false)) {
        KisConfig cfg(false);
        cfg.writeEntry("StudioBarQuiet", true);
        if (d->items == QStringList{symmetryItem, KisStudioStayInside::itemKey(), reloadItem} && cfg.readEntry(itemsKey, QString()).size()) {
            d->items = d->defaults();
            cfg.writeEntry(itemsKey, d->items);
        }
    }
    // an undo or redo of the buttons
    connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, this, [this](const QString &id) {
        if (d->grid || id != itemsKey) return;
        QStringList items = KisConfig(true).readEntry<QStringList>(itemsKey, d->defaults());
        items.removeAll(KisStudioItems::colorsKey());
        if (items == d->items) return;
        d->items = items;
        changed();
    });
    // a color given to an item, or a new theme's icons
    connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, this, [this](const QString &id) {
        if (id == KisStudioTints::settingId()) rebuild();
    });
    connect(mainWindow, &KisMainWindow::themeChanged, this, [this]() { QTimer::singleShot(0, this, &KisStudioBarButtons::rebuild); });
    if (KoToolManager *tools = KisStudioTools::manager(mainWindow)) {
        connect(tools, &KoToolManager::changedTool, this, &KisStudioBarButtons::updateForTool);
    }
    if (KisViewManager *view = place == TopBar ? mainWindow->viewManager() : nullptr) {
        connect(view->canvasResourceProvider(), &KisCanvasResourceProvider::sigPaintOpPresetChanged, this,
                [this]() { QTimer::singleShot(0, this, &KisStudioBarButtons::followBrush); });
        // put back, the brush says nothing of it
        if (QAction *reload = mainWindow->actionCollection()->action(QStringLiteral("reload_preset_action"))) {
            connect(reload, &QAction::triggered, this, [this]() { QTimer::singleShot(0, this, &KisStudioBarButtons::followBrush); });
        }
        followBrush();
    }
    if (KisPaintopBox *box = mainWindow->viewManager() ? mainWindow->viewManager()->paintOpBox() : nullptr) {
        connect(box, &KisPaintopBox::sigOptionWidgetChanged, this, [this]() {
            Q_FOREACH (const QString &key, d->items) {
                if (key.startsWith(brushPrefix)) {
                    rebuild();
                    return;
                }
            }
        });
    }
    rebuild();
}

KisStudioBarButtons::~KisStudioBarButtons() = default;

QStringList KisStudioBarButtons::items() const
{
    return d->items;
}

void KisStudioBarButtons::setItems(const QStringList &items)
{
    QStringList unique;
    Q_FOREACH (const QString &item, items) {
        if (item.startsWith(KisStudioItems::gapPrefix()) || !unique.contains(item)) unique << item;
    }
    notePlaces();
    d->items = unique;
    d->lifted = -1;
    if (store) store(d->items);
    else KisSettingsRegistry::writeItems(itemsKey, d->items);
    changed();
}

void KisStudioBarButtons::show(const QStringList &items, int columns, int side)
{
    columns = qMax(1, columns);
    if (side <= 0) side = d->side;
    if (items == d->items && columns == d->columns && side == d->side) return;
    d->side = side;
    const bool others = items != d->items;
    if (others) notePlaces();
    d->items = items;
    d->columns = columns;
    // what others show of it (the rail, the panels) follows
    if (others) changed();
    else rebuild();
}

int KisStudioBarButtons::columns() const
{
    return d->columns;
}

void KisStudioBarButtons::setNumbered(bool numbered)
{
    if (d->numbered == numbered) return;
    d->numbered = numbered;
    rebuild();
}

void KisStudioBarButtons::pick(int n)
{
    KisStudioToolRail *rail = d->rail();
    int seen = 0;
    for (int w = 0; w < d->widgets.size(); w++) {
        auto *button = dynamic_cast<KisStudioItemButton *>(d->widgets[w]);
        if (!button || ++seen != n) continue;
        const QString key = d->items.value(d->widgetItem[w]);
        // a tool already in use: its key held or pressed again changes nothing (a click would open its settings)
        if (!KisStudioToolRail::isTool(key)) button->click();
        else if (rail && !button->isChecked()) rail->runItem(key, button, Qt::RightEdge);
        return;
    }
}

bool KisStudioBarButtons::showMissing()
{
    if (!d->missing) return false;
    rebuild();
    return true;
}

int KisStudioBarButtons::fitWidth(int width)
{
    show(d->items, (width + KisModernStyle::space1) / (d->side + KisModernStyle::space1), d->side);
    return d->layout->sizeHint().height();
}

bool KisStudioBarButtons::paintsWithBrush(const QString &tool)
{
    return brushTool(tool);
}

void KisStudioBarButtons::notePlaces()
{
    d->from.clear();
    if (!isVisible()) return;
    for (int w = 0; w < d->widgets.size(); w++) {
        // what is let go of comes from the hand, not from where it was
        if (d->widgetItem[w] != d->lifted) d->from.insert(d->items.value(d->widgetItem[w]), d->widgets[w]->pos());
    }
}

bool KisStudioBarButtons::event(QEvent *event)
{
    const bool handled = QWidget::event(event);
    if (event->type() != QEvent::LayoutRequest || d->from.isEmpty()) return handled;
    const QHash<QString, QPoint> from = std::exchange(d->from, {});
    // the layout shows new ones only after this, and leaves them out until then
    for (QWidget *widget : qAsConst(d->widgets)) {
        if (!widget->testAttribute(Qt::WA_WState_ExplicitShowHide)) widget->show();
    }
    d->layout->invalidate();
    d->layout->activate();
    for (int w = 0; w < d->widgets.size(); w++) {
        QWidget *widget = d->widgets[w];
        if (widget->isHidden()) continue;
        const auto was = from.constFind(d->items.value(d->widgetItem[w]));
        const QRect place = widget->geometry();
        if (was == from.constEnd() || *was == place.topLeft()) continue;
        KisStudioGlide *glide = KisStudioGlide::of(widget);
        glide->stepped = [this, glide]() {
            // its tile is the group's to paint; and laid out meanwhile, its place may be another
            if (parentWidget()) parentWidget()->update();
            if (!glide->isRunning()) d->layout->update();
        };
        widget->move(*was);
        glide->goTo(place);
    }
    return handled;
}

void KisStudioBarButtons::changed()
{
    rebuild();
    if (KisStudioToolRail *rail = d->rail()) rail->barsChanged();
    Q_EMIT sigItemsChanged();
}

void KisStudioBarButtons::showInUse()
{
    KisStudioToolRail *rail = d->rail();
    if (!rail) return;
    for (int w = 0; w < d->widgets.size(); w++) {
        const QString key = d->items.value(d->widgetItem[w]);
        auto *button = dynamic_cast<KisStudioItemButton *>(d->widgets[w]);
        if (button && (KisStudioToolRail::isTool(key) || key == symmetryItem)) rail->light(button, key);
    }
}

void KisStudioBarButtons::rebuild()
{
    while (QLayoutItem *item = d->layout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }
    d->widgets.clear();
    d->widgetItem.clear();

    d->hoverGap = -1;
    d->missing = false;
    KisStudioToolRail *rail = d->rail();
    if (rail) {
        connect(rail, &KisStudioToolRail::toolInUseChanged, this, &KisStudioBarButtons::showInUse, Qt::UniqueConnection);
        connect(rail, &KisStudioToolRail::looksChanged, this, &KisStudioBarButtons::rebuild, Qt::UniqueConnection);
    }
    const QVector<QPointer<QAction>> numbers = rail && d->numbered ? rail->numberKeys() : QVector<QPointer<QAction>>();
    int buttons = 0;
    // a grid is no wider than what is in it, unless something fills a line
    const int columns = hasWide() ? d->columns : qBound(1, d->columns, qMax(1, int(d->items.size())));
    const int thickness = d->thicknessOf(columns);
    if (d->grid) {
        d->grid->close();
        d->grid->setThickness(thickness);
    }
    const QString prefix = d->grid ? QStringLiteral("studio_group_") : QStringLiteral("studio_bar_");
    for (int i = 0; i < d->items.size(); i++) {
        const QString key = d->items[i];
        const int index = i;
        if (KisStudioControls::isControl(key)) {
            // a setting pinned here (a brush's, if this brush has it)
            KisStudioValueRow *value = KisStudioControls::create(d->mainWindow, key, this);
            if (!value) continue;
            if (d->grid && columns < KisStudioToolRail::sliderColumns) {
                value->setUpright(true);
                value->setFixedSize(d->side, d->side);
            } else {
                value->setCompact(true);
                if (d->grid) value->setFixedSize(thickness, value->sizeHint().height() * qMax(d->side, KisStudioToolRail::side) / KisStudioToolRail::side);
                else value->setFixedWidth(qMax(132, value->sizeHint().width() + 24));
            }
            value->setPinnable(true, true);
            value->setPinOnHoverOnly(true);
            // a right click resets it; Find's card doesn't take it
            value->setProperty("ownContextMenu", true);
            value->setObjectName(prefix + QString(key).replace(QLatin1Char(':'), QLatin1Char('_')));
            connect(value, &KisStudioValueRow::pinClicked, this, [this, key]() {
                QTimer::singleShot(0, this, [this, key]() {
                    QStringList items = d->items;
                    if (items.removeAll(key)) setItems(items);
                });
            });
            connect(value, &KisStudioValueRow::pulledOut, this, [this, index, value]() { startDrag(index, value); });
            d->layout->addWidget(value);
            d->widgets << value;
            d->widgetItem << i;
            continue;
        }
        if (key.startsWith(KisStudioItems::gapPrefix())) {
            auto *gap = new KisStudioGap(key.mid(KisStudioItems::gapPrefix().size()), !d->grid, d->grid ? thickness : d->iconSide() + 8, this);
            gap->onRename = [this, index](const QString &name) {
                QStringList items = d->items;
                if (index < items.size()) items[index] = KisStudioItems::gapPrefix() + name;
                QTimer::singleShot(0, this, [this, items]() { setItems(items); });
            };
            gap->onDrag = [this, index, gap]() { startDrag(index, gap); };
            d->layout->addWidget(gap);
            d->widgets << gap;
            d->widgetItem << i;
            continue;
        }
        const bool zoom = key == KisStudioItems::zoomKey();
        QSharedPointer<Look> look;
        auto *button = zoom ? new KisStudioZoomButton(d->mainWindow, this) : new KisStudioItemButton(this);
        button->setIconSize(QSize(d->iconSide(), d->iconSide()));
        if (d->grid) button->setFixedSize(d->side, d->side);
        else button->setMinimumSize(tiledSide, tiledSide);
        // the small buttons have no room for a key
        if (!d->grid || d->side < KisStudioToolRail::side) button->showsKey = false;
        if (zoom && d->grid) {
            QFont font = button->font();
            font.setPointSizeF(font.pointSizeF() * qBound(0.8, qreal(d->side) / KisStudioToolRail::side, 1.6));
            button->setFont(font);
        }
        // named by its item, so Find knows the button and its shortcut
        if (!zoom) button->setObjectName(prefix + QString(key).replace(QLatin1Char(':'), QLatin1Char('_')));

        if (zoom) {
            button->tint = KisStudioTints::of(key);
        } else if (KisStudioToolRail::isTool(key) || key == symmetryItem) {
            if (!rail || !rail->dress(button, key, d->iconSide() + (d->grid ? 6 : 4))) {
                d->missing = true;
                delete button;
                continue;
            }
            connect(button, &QToolButton::clicked, this, [this, key, button]() {
                if (KisStudioToolRail *rail = d->rail()) rail->runItem(key, button, d->grid ? Qt::RightEdge : Qt::BottomEdge);
            });
            if (d->grid && KisStudioItems::inPalette(d->items, i)) KisStudioToolRail::makeSmallDrop(button, d->side);
        } else {
            KisStudioFind::Item item;
            if (!d->resolve(key, &item)) {
                d->missing = true;
                delete button;
                continue;
            }
            QAction *action = item.action;
            // the brush editor's action is checkable, but it only opens the editor
            if (action && action->isCheckable() && key != brushEditorItem) {
                // the action keeps the button's state (and icon) in step, whatever changes it
                button->setDefaultAction(action);
                if (Look::isLook(key)) look = Look::of(button, action);
                button->setToolButtonStyle(Qt::ToolButtonIconOnly);
            } else {
                button->setIcon(item.icon.isNull() ? KisIconUtils::loadIcon(QStringLiteral("studio_more")) : item.icon);
                button->setToolTip(item.title);
                connect(button, &QToolButton::clicked, this, [this, key, action, button]() {
                    if (key == brushEditorItem) {
                        KisStudioBrushEditor::toggle(d->mainWindow, button, Qt::BottomEdge);
                    } else if (action) {
                        action->trigger();
                    } else if (KisStudioFind *find = d->mainWindow->studioFind()) {
                        find->run(key);
                    }
                });
            }
            button->tint = KisStudioTints::of(key);
        }
        // a number key shows the picture of the button it picks (on the Keys page and in Find)
        if (buttons < numbers.size()) {
            const QPointer<QAction> number = numbers[buttons];
            button->placeAction = [number]() { return number.data(); };
            if (number) number->setIcon(button->icon());
        }
        buttons++;
        button->onCard = [this, index](bool touch) { showCard(index, touch); };
        button->onDrag = [this, index, button, look, key]() {
            if (look) look->drop();
            startDrag(index, button, key.startsWith(KisStudioItems::colorPrefix()) ? QColor(key.mid(KisStudioItems::colorPrefix().size())) : QColor());
        };
        d->layout->addWidget(button);
        d->widgets << button;
        d->widgetItem << i;
    }

    for (int i = buttons; i < numbers.size(); i++) {
        if (numbers[i]) numbers[i]->setIcon(QIcon());
    }
    // moving from a space onto an item sends the group no move or leave event
    if (d->grid) {
        for (QWidget *widget : qAsConst(d->widgets)) widget->installEventFilter(this);
    }

    // with nothing on it, a "+" to bring buttons back
    if (d->widgets.isEmpty() && d->place == TopBar) {
        auto *plus = new KisStudioItemButton(this);
        plus->setIconSize(QSize(d->iconSide(), d->iconSide()));
        plus->setIcon(KisIconUtils::loadIcon(QStringLiteral("list-add")));
        connect(plus, &QToolButton::clicked, this, [this, plus]() { showRestoreCard(plus->mapToGlobal(plus->rect().bottomLeft())); });
        d->layout->addWidget(plus);
    }
    showInUse();
    updateForTool();
    if (d->lifted >= 0) lift(d->lifted);
    updateGeometry();
    Q_EMIT remade();
}

bool KisStudioBarButtons::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Enter && d->hoverGap >= 0) clearGap();
    return QWidget::eventFilter(watched, event);
}

int KisStudioBarButtons::gapAt(const QPoint &pos) const
{
    if (!d->grid) return -1;
    for (int w = 1; w < d->widgets.size(); w++) {
        const QRect before = d->widgets[w - 1]->geometry();
        const QRect after = d->widgets[w]->geometry();
        const int from = before.bottom();
        const int to = after.top();
        // side by side in a grid: no line between them
        if (to > from && pos.y() > from - 1 && pos.y() < to + 1) return d->widgetItem[w];
    }
    return -1;
}

void KisStudioBarButtons::clearGap()
{
    if (d->hoverGap < 0) return;
    d->hoverGap = -1;
    d->indicator->hide();
    setToolTip(QString());
}

void KisStudioBarButtons::insertGap(int index)
{
    if (index < 0 || index > d->items.size()) return;
    QStringList items = d->items;
    items.insert(index, KisStudioItems::gapPrefix());
    clearGap();
    setItems(items);
}

void KisStudioBarButtons::mouseMoveEvent(QMouseEvent *event)
{
    // a press held between two lines adds a gap there
    const int gap = event->buttons() ? -1 : gapAt(event->pos());
    if (gap < 0) {
        clearGap();
    } else if (gap != d->hoverGap) {
        d->hoverGap = gap;
        KisStudioGlide::of(d->indicator)->goTo(d->grid->markBefore(d->layoutIndex(gap), 1), true);
        d->indicator->show();
        d->indicator->raise();
        setToolTip(i18nc("@info:tooltip a press held between two tools", "Hold: add gap"));
    }
    QWidget::mouseMoveEvent(event);
}

void KisStudioBarButtons::mousePressEvent(QMouseEvent *event)
{
    // a plain press there still grabs the group, which gets it too
    if (event->button() == Qt::LeftButton && d->hoverGap >= 0) {
        d->heldGap = d->hoverGap;
        d->heldAt = event->globalPos();
        d->heldReach = KisModernStyle::dragDistance(event);
        d->gapHold->start(KisModernStyle::holdInterval());
    }
    QWidget::mousePressEvent(event);
}

void KisStudioBarButtons::leaveEvent(QEvent *event)
{
    clearGap();
    QWidget::leaveEvent(event);
}

void KisStudioBarButtons::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (d->missing) {
        QTimer::singleShot(0, this, &KisStudioBarButtons::rebuild);
    }
}

void KisStudioBarButtons::followBrush()
{
    d->brushConnections.clear();
    const KisPaintOpPresetSP preset = d->brush();
    auto show = [this]() {
        // told at every step of a dragged value: only the first one changes anything here
        if (d->brushChanged() != d->wasChanged) updateForTool();
    };
    if (preset && preset->updateProxy()) {
        d->brushConnections.addConnection(preset->updateProxy(), &KisPaintOpPresetUpdateProxy::sigSettingsChanged, this, show);
    }
    show();
}

void KisStudioBarButtons::updateForTool()
{
    d->wasChanged = d->brushChanged();
    // a group shows all it holds: what is hidden would leave holes in the grid
    if (d->grid) return;
    // the brush's own buttons only with the tools they apply to; anything added stays
    const QString tool = KisStudioTools::activeToolId();
    const QStringList brushOnly = {QStringLiteral("action:erase_action"), QStringLiteral("action:stroke_shapes"), brushEditorItem, reloadItem};
    const QStringList painting = {KisStudioStayInside::itemKey(), QStringLiteral("action:preserve_alpha"), QStringLiteral("action:studio_clip_below")};
    for (int w = 0; w < d->widgets.size(); w++) {
        const QString key = d->items.value(d->widgetItem[w]);
        const bool brush = brushOnly.contains(key) || key.startsWith(brushPrefix);
        // nothing to bring back while the brush is as it was saved
        const bool idle = key == reloadItem && !d->brushChanged();
        d->widgets[w]->setVisible(!idle && (brush ? brushTool(tool) : painting.contains(key) ? paints(tool) : true));
    }
    // a toolbar shrunk while nothing here applied hides this widget, whose changes then don't reach it
    if (parentWidget()) QApplication::postEvent(parentWidget(), new QEvent(QEvent::LayoutRequest));
}

void KisStudioBarButtons::showCard(int index, bool touch)
{
    const int widgetIndex = d->widgetItem.indexOf(index);
    if (widgetIndex < 0) {
        return;
    }
    const QString key = d->items.value(index);
    auto remove = [this, index](const QString &key) {
        QStringList items = d->items;
        if (index < items.size() && items[index] == key) items.removeAt(index);
        QTimer::singleShot(0, this, [this, items]() { setItems(items); });
    };
    KisStudioToolRail *rail = d->rail();
    if (rail && (KisStudioToolRail::isTool(key) || key == symmetryItem)) {
        KisStudioToolRail::Place place;
        place.remove = remove;
        place.become = [this](const QString &from, const QString &to) {
            QStringList items = d->items;
            const int at = items.indexOf(from);
            if (at < 0) return false;
            items[at] = to;
            setItems(items);
            return true;
        };
        // as holding between two buttons, for touch where the space is hard to hit
        if (touch && d->grid) {
            place.extra = [this, index](KisStudioItemCard *card) {
                card->addCommand({KisIconUtils::loadIcon(QStringLiteral("list-add")), i18nc("@info:tooltip", "Add gap above"),
                                  [this, index]() { QTimer::singleShot(0, this, [this, index]() { insertGap(index); }); }});
            };
        }
        rail->showItemCard(key, d->widgets[widgetIndex], place);
        return;
    }
    KisStudioFind::Item item;
    d->resolve(key, &item);
    auto *card = new KisStudioItemCard(d->mainWindow, item.icon, item.title, item.action);
    if (key == KisStudioStayInside::itemKey()) card->addRow(KisStudioStayInside::makeChoices(d->mainWindow, card));
    if (rail) rail->addTintRow(card, key, d->widgets[widgetIndex]);
    KisStudioGroups::addNewGroup(card, d->mainWindow, key, this);
    card->addHeaderCommand({KisIconUtils::loadIcon(QStringLiteral("edit-delete")), i18nc("@info:tooltip", "Remove"),
                      [remove, key]() { remove(key); }});
    card->popupBeside(d->widgets[widgetIndex]);
}

void KisStudioBarButtons::showRestoreCard(const QPoint &globalPos, const QList<std::function<void(KisStudioItemCard *)>> &extra)
{
    auto *card = new KisStudioItemCard(d->mainWindow, KisIconUtils::loadIcon(QStringLiteral("studio_more")),
                                       d->numbered ? i18nc("@title the group of tools", "Tools")
                                               : d->grid ? i18nc("@title a group of tools, brushes and colors over the canvas", "Group")
                                               : i18nc("@title the top bar's buttons", "Buttons"), nullptr);
    QVector<KisStudioItemCard::Choice> choices;
    Q_FOREACH (const QString &key, d->defaults()) {
        if (d->items.contains(key)) continue;
        KisStudioItemCard::Choice choice;
        choice.key = key;
        KisStudioFind::Item item;
        if (key == symmetryItem ? !KisStudioItems::find(d->mainWindow, key, &item) : !d->resolve(key, &item)) continue;
        choice.icon = item.icon;
        choice.title = item.title;
        choice.action = item.action;
        choice.pick = [this, key]() { setItems(d->items + QStringList{key}); };
        choices << choice;
    }
    // the tools taken off
    if (KisStudioToolRail *rail = d->numbered ? d->rail() : nullptr) {
        auto offer = [&](const QString &key, const QIcon &icon, const QString &title) {
            if (d->items.contains(key)) return;
            KisStudioItemCard::Choice choice;
            choice.key = key;
            choice.icon = icon;
            choice.title = title;
            choice.pick = [this, key]() { setItems(d->items + QStringList{key}); };
            choices << choice;
        };
        for (const KisStudioToolRail::SlotEntry &slot : rail->slotEntries()) offer(QStringLiteral("slot:") + slot.id, slot.icon, slot.title);
    }
    if (!choices.isEmpty()) {
        card->setChoices(choices);
    }
    if (!d->grid) {
        card->addCommand({KisIconUtils::loadIcon(QStringLiteral("list-add")), i18nc("@info:tooltip", "Add a button"),
                          [this]() {
                              if (KisStudioFind *find = d->mainWindow->studioFind()) {
                                  find->pick(i18nc("@info:placeholder", "Add to the bar"),
                                             [this](const QString &picked) { setItems(d->items + QStringList{d->itemOf(picked)}); });
                              }
                          }});
        card->addCommand({KisIconUtils::loadIcon(QStringLiteral("view-refresh")), i18nc("@info:tooltip", "Reset buttons"),
                          [this]() { setItems(d->defaults()); }});
    }
    for (const auto &add : extra) add(card);
    // an invisible anchor at the click
    auto *anchor = new QWidget(this);
    anchor->setGeometry(QRect(mapFromGlobal(globalPos), QSize(1, 1)));
    card->popupBeside(anchor);
    anchor->deleteLater();
}

void KisStudioBarButtons::contextMenuEvent(QContextMenuEvent *event)
{
    // a group's card has its own commands too
    if (d->place != TopBar) {
        // a long press between two items (by Krita's long press, which takes the press itself) adds a gap
        const bool longPress = QDateTime::currentMSecsSinceEpoch() - qApp->property("longPressAt").toLongLong() < 1000;
        const int gap = longPress ? gapAt(event->pos()) : -1;
        if (gap >= 0) {
            insertGap(gap);
            return;
        }
        event->ignore();
        return;
    }
    showRestoreCard(event->globalPos());
}

KisStudioBarButtons *KisStudioBarButtons::of(KisMainWindow *mainWindow)
{
    return mainWindow ? mainWindow->findChild<KisStudioBarButtons *>(QStringLiteral("studioBarButtons")) : nullptr;
}

QStringList KisStudioBarButtons::shown(KisMainWindow *mainWindow)
{
    QStringList items;
    for (KisStudioBarButtons *bar : mainWindow->findChildren<KisStudioBarButtons *>()) items << bar->d->items;
    return items;
}

bool KisStudioBarButtons::has(KisMainWindow *mainWindow, const QString &key)
{
    KisStudioBarButtons *bar = of(mainWindow);
    return bar && bar->d->items.contains(key);
}

void KisStudioBarButtons::toggle(KisMainWindow *mainWindow, const QString &key)
{
    KisStudioBarButtons *bar = of(mainWindow);
    if (!bar) return;
    QStringList items = bar->d->items;
    if (items.contains(key)) {
        items.removeAll(key);
    } else {
        // after the other pinned settings, before the buttons
        int at = 0;
        while (at < items.size() && KisStudioControls::isControl(items[at])) at++;
        items.insert(at, key);
    }
    bar->setItems(items);
}

Qt::DropAction KisStudioBarButtons::dragItem(const QString &key, QWidget *source)
{
    // the source may be rebuilt while the drag runs (a brush picked meanwhile): the drag isn't its child
    auto *drag = new QDrag(qApp);
    auto *mime = new QMimeData();
    mime->setData(KisStudioShortcuts::itemMimeType(), key.toUtf8());
    drag->setMimeData(mime);
    drag->setPixmap(KisStudioItems::lifted(source));
    // held where it was taken
    const QPoint at = source->mapFromGlobal(QCursor::pos());
    drag->setHotSpot(QPoint(qBound(0, at.x(), source->width()), qBound(0, at.y(), source->height())));
    const Qt::DropAction done = drag->exec(Qt::CopyAction);
    drag->deleteLater();
    return done;
}

void KisStudioBarButtons::lift(int index)
{
    d->lifted = index;
    const int w = d->widgetItem.indexOf(index);
    if (w < 0) return;
    if (d->grid) {
        d->grid->setLifted(w);
        // its room stays until it is carried away
        d->grid->open(w, d->widgets[w]->size(), d->grid->thickness());
    }
    d->widgets[w]->hide();
    if (d->row && parentWidget()) QApplication::postEvent(parentWidget(), new QEvent(QEvent::LayoutRequest));
}

void KisStudioBarButtons::startDrag(int index, QWidget *source, const QColor &paint)
{
    const QString dragged = d->items.value(index);
    auto *drag = new QDrag(qApp);
    auto *mime = new QMimeData();
    mime->setData(KisStudioShortcuts::itemMimeType(), dragged.toUtf8());
    drag->setMimeData(mime);
    if (paint.isValid()) {
        // over the picture it is a drop of paint, which fills as a swatch does; its place is empty only once it is held
        // over a strip
        mime->setColorData(paint);
        const QPixmap drop = KisStudioItems::dropIcon(paint).pixmap(32, 32);
        drag->setPixmap(drop);
        drag->setHotSpot(QPoint(drop.width(), drop.height()) / (2 * drop.devicePixelRatio()));
        d->paint = index;
    } else {
        // the control itself leaves its place and follows the pointer
        drag->setPixmap(KisStudioItems::lifted(source));
        drag->setHotSpot(source->rect().center());
        lift(index);
    }
    KisStudioItems::carried() = {this, index, nullptr, false};
    const Qt::DropAction done = KisStudioItems::carry(drag);
    drag->deleteLater();
    const bool goes = KisStudioItems::leaves(this, done);
    const bool moved = KisStudioItems::carried().landed == this;
    KisStudioItems::carried() = {};
    d->paint = -1;
    // moved within the strip, its new place comes with the items as dropped
    if (moved) return;
    QStringList items = d->items;
    if (goes && index < items.size() && items[index] == dragged) items.removeAt(index);
    QTimer::singleShot(0, this, [this, items]() {
        if (items != d->items) {
            setItems(items);
            return;
        }
        d->lifted = -1;
        rebuild();
        if (parentWidget()) QApplication::postEvent(parentWidget(), new QEvent(QEvent::LayoutRequest));
    });
}

void KisStudioBarButtons::setColumns(int columns)
{
    d->columns = qMax(1, columns);
}

void KisStudioBarButtons::open(int index, int columns, const QString &key)
{
    if (!d->grid) return;
    if (d->paint >= 0 && d->lifted < 0) {
        const int w = d->widgetItem.indexOf(d->paint);
        d->lifted = d->paint;
        d->grid->setLifted(w);
        if (w >= 0) d->widgets[w]->hide();
    }
    const bool wide = KisStudioControls::isControl(key) || key.startsWith(KisStudioItems::gapPrefix());
    if (!wide && !hasWide()) columns = qBound(1, columns, standing() + 1);
    const int thickness = d->thicknessOf(columns);
    d->grid->open(d->layoutIndex(index), QSize(wide ? thickness : d->side, d->side), thickness);
    updateGeometry();
    d->grid->activate();
}

void KisStudioBarButtons::close()
{
    if (!d->grid || !d->grid->isOpen()) return;
    d->grid->close();
    if (d->paint >= 0 && d->lifted >= 0) {
        const int w = d->widgetItem.indexOf(d->lifted);
        d->lifted = -1;
        d->grid->setLifted(-1);
        if (w >= 0) d->widgets[w]->show();
    }
    updateGeometry();
    d->grid->activate();
}

QRect KisStudioBarButtons::room() const
{
    return d->grid ? d->grid->room() : QRect();
}

QSize KisStudioBarButtons::closedSize() const
{
    return d->grid ? d->grid->closedSize() : size();
}

int KisStudioBarButtons::standing() const
{
    return d->widgets.size() - (d->widgetItem.contains(d->lifted) ? 1 : 0);
}

bool KisStudioBarButtons::hasWide() const
{
    return std::any_of(d->items.cbegin(), d->items.cend(), [](const QString &key) {
        return KisStudioControls::isControl(key) || key.startsWith(KisStudioItems::gapPrefix());
    });
}

bool KisStudioBarButtons::takes(const QString &key) const
{
    return !key.isEmpty() && d->takes(key);
}

bool KisStudioBarButtons::colors(const QMimeData *mime, const QPoint &pos) const
{
    return KisStudioItems::isPaint(mime) && tintTargetAt(pos) >= 0;
}

void KisStudioBarButtons::color(const QMimeData *mime, const QPoint &pos)
{
    const QString item = d->items.value(tintTargetAt(pos));
    const QColor color(KisStudioItems::keyOf(mime).mid(KisStudioItems::colorPrefix().size()));
    // deferred: the dragged widget is still in use by its drag
    QTimer::singleShot(0, this, [item, color]() { KisStudioTints::set(item, color); });
}

int KisStudioBarButtons::tintTargetAt(const QPoint &pos) const
{
    for (int w = 0; w < d->widgets.size(); w++) {
        const QRect r = d->widgets[w]->geometry();
        const QString key = d->items.value(d->widgetItem[w]);
        if (d->widgets[w]->isVisible() && dynamic_cast<KisStudioItemButton *>(d->widgets[w]) && !key.startsWith(KisStudioItems::colorPrefix())
            && r.adjusted(r.width() / 4, 0, -r.width() / 4, 0).contains(pos)) {
            return d->widgetItem[w];
        }
    }
    return -1;
}

int KisStudioBarButtons::dropIndex(const QPoint &pos) const
{
    if (d->grid) return d->widgetItem.value(d->grid->indexAt(pos), d->items.size());
    for (int w = 0; w < d->widgets.size(); w++) {
        if (d->widgets[w]->isVisible() && pos.x() < d->widgets[w]->geometry().center().x()) {
            return d->widgetItem[w];
        }
    }
    return d->items.size();
}

void KisStudioBarButtons::dragEnterEvent(QDragEnterEvent *event)
{
    if (!KisStudioItems::keyOf(event->mimeData()).isEmpty()) {
        event->acceptProposedAction();
    }
}

void KisStudioBarButtons::dragMoveEvent(QDragMoveEvent *event)
{
    if (!d->takes(KisStudioItems::keyOf(event->mimeData()))) {
        event->ignore();
        return;
    }
    event->acceptProposedAction();
    // a color over a button colors it; between buttons it is pinned
    if (colors(event->mimeData(), event->pos())) {
        d->indicator->hide();
        return;
    }
    showDropMark(event->pos());
}

void KisStudioBarButtons::showDropMark(const QPoint &pos)
{
    // from place to place it glides
    auto mark = [this](const QRect &at) { KisStudioGlide::of(d->indicator)->goTo(at, !d->indicator->isVisible()); };
    if (d->grid) {
        mark(d->grid->markBefore(d->grid->indexAt(pos), KisModernStyle::hairline));
        d->indicator->show();
        d->indicator->raise();
        return;
    }
    const int index = dropIndex(pos);
    int x = width() - KisModernStyle::space1;
    for (int w = 0; w < d->widgets.size(); w++) {
        if (d->widgets[w]->isVisible() && d->widgetItem[w] >= index) {
            x = d->widgets[w]->geometry().left() - 1;
            break;
        }
    }
    mark(QRect(x - 1, 4, 2, height() - 8));
    d->indicator->show();
    d->indicator->raise();
}

void KisStudioBarButtons::hideDropMark()
{
    d->indicator->hide();
}

void KisStudioBarButtons::takeIn(const QStringList &items, const QPoint &pos)
{
    hideDropMark();
    setItems(KisStudioItems::joined(d->items, items, dropIndex(pos)));
}

void KisStudioBarButtons::dragLeaveEvent(QDragLeaveEvent *)
{
    hideDropMark();
}

void KisStudioBarButtons::dropEvent(QDropEvent *event)
{
    d->indicator->hide();
    const QString key = KisStudioItems::keyOf(event->mimeData());
    if (!d->takes(key)) return;
    if (colors(event->mimeData(), event->pos())) {
        event->setDropAction(Qt::CopyAction);
        event->accept();
        color(event->mimeData(), event->pos());
        return;
    }
    const QStringList items = KisStudioItems::dropped(this, d->items, key, dropIndex(event->pos()), event);
    // deferred: the dragged widget is still in use by its drag
    QTimer::singleShot(0, this, [this, items]() { setItems(items); });
}
