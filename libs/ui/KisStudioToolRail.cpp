/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioToolRail.h"

#include <algorithm>
#include <functional>
#include <KisModernStyle.h>
#include "KisStudioTools.h"
#include "KisSuperellipse.h"

#include <KisSentenceCase.h>

#include "KisStudioBrushEditor.h"

#include <QAction>
#include <QApplication>
#include <QElapsedTimer>
#include <QLineEdit>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QTimer>

#include <KoCanvasController.h>
#include <KoToolFactoryBase.h>
#include <KoToolManager.h>
#include <KoToolRegistry.h>
#include <KisResourceModel.h>
#include <kactioncollection.h>
#include <kis_action_registry.h>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisModernStyle.h"
#include "KisResourceServerProvider.h"
#include "KisStudioBrushPicker.h"
#include "KisStudioFind.h"
#include "KisStudioBrushMemory.h"
#include "KisStudioItemCard.h"
#include "KisStudioMouseKeys.h"
#include "KisView.h"
#include "kis_canvas2.h"
#include "kis_coordinates_converter.h"
#include "kis_image.h"
#include "KisViewManager.h"
#include "kis_paintop_box.h"
#include "canvas/kis_canvas_controller.h"
#include "kis_canvas_resource_provider.h"
#include "KisStudioTints.h"
#include "widgets/KisStudioColorField.h"
#include "widgets/KisStudioPopup.h"
#include <QSharedPointer>
#include <KoColorSpaceRegistry.h>
#include <KoCompositeOpRegistry.h>
#include "KisSettingsRegistry.h"
#include "KisStudioItems.h"
#include "KisStudioItemButton.h"
#include "KisStudioGroups.h"
#include "KisStudioBarButtons.h"
#include "KisStudioSymmetryMenu.h"
#include "kis_config.h"
#include "kis_icon_utils.h"
#include "kis_paintop_preset.h"

namespace {

const QString brushToolId = QStringLiteral("KritaShape/KisToolBrush");
/// Not a variant of its own; the multibrush toggle in the top bar switches to it
const QString multiBrushToolId = QStringLiteral("KritaShape/KisToolMultiBrush");

const QString fillToolId = QStringLiteral("KritaFill/KisToolFill");
const QString gradientToolId = QStringLiteral("KritaFill/KisToolGradient");
const QString lassoToolId = QStringLiteral("KisToolSelectOutline");
const QString areaToolId = QStringLiteral("KisToolSelectContiguous");
const QString sameColorToolId = QStringLiteral("KisToolSelectSimilar");

/// The tool \p toolId is shown as: a gradient is what Fill fills with, a switch on the bar, and an area or a color is
/// what a tap of the lasso selects, none of them a tool to pick
QString shownAs(const QString &toolId)
{
    if (toolId == multiBrushToolId) return brushToolId;
    if (toolId == gradientToolId) return fillToolId;
    if (toolId == areaToolId || toolId == sameColorToolId) return lassoToolId;
    return toolId;
}

bool isBrushTool(const QString &toolId)
{
    return toolId == brushToolId || toolId == multiBrushToolId;
}

/// The tools before they were a group (see itemsBeforeGroups())
const QString itemsKey = QStringLiteral("StudioRailItems");
const QString hiddenKey = QStringLiteral("StudioHiddenVariants");
const QString slotPrefix = QStringLiteral("slot:");
const QString toolPrefix = QStringLiteral("tool:");
const QString spacePrefix = KisStudioItems::gapPrefix();
/// A paint color pinned, as its sRGB hex ("color:#d9377b")
const QString colorPrefix = KisStudioItems::colorPrefix();
const QString brushEditorItem = QStringLiteral("action:show_brush_editor");

QColor pinnedColor(const QString &key)
{
    return QColor(key.mid(colorPrefix.size()));
}

const QString effectsItem = QStringLiteral("action:studio_effects");
/// A pinned brush, by Find's key for it
const QString brushPrefix = QStringLiteral("brush:");
const QString shapeToolId = QStringLiteral("KritaShape/KisToolSuperellipse");
/// Set once the effects button has been added to an existing rail, so removing it sticks
const QString effectsOfferedKey = QStringLiteral("StudioRailEffectsOffered");
/// The transform tool's Push (liquify), one tap away
const QString pushItem = QStringLiteral("action:KisToolTransformLiquify");
const QString pushOfferedKey = QStringLiteral("StudioRailPushOffered");
const QString blendSlotBackKey = QStringLiteral("StudioRailBlendSlotBack");

enum class BrushMode {
    None,
    Paint,
    Blend,
    Erase,
};

struct ToolSlot {
    QString id;
    QString title;
    QString icon;
    BrushMode brush;
    QStringList tools; ///< the variants; the first is the default
};

QVector<ToolSlot> toolSlots()
{
    return {
        {QStringLiteral("paint"), i18nc("@info:tooltip tool slot", "Paint"), QStringLiteral("studio_paint"), BrushMode::Paint,
         {brushToolId, multiBrushToolId}},
        {QStringLiteral("blend"), i18nc("@info:tooltip tool slot", "Blend"), QStringLiteral("studio_blend"), BrushMode::Blend,
         {brushToolId}},
        {QStringLiteral("erase"), i18nc("@info:tooltip tool slot", "Erase"), QStringLiteral("studio_erase"), BrushMode::Erase,
         {brushToolId}},
        {QStringLiteral("select"), i18nc("@info:tooltip tool slot", "Select"), QStringLiteral("studio_select"), BrushMode::None,
         {QStringLiteral("KisToolSelectRectangular"), QStringLiteral("KisToolSelectElliptical"), lassoToolId,
          // a lasso's clicked corners move, and its lines take new ones where dragged: no curve tool
          areaToolId, sameColorToolId}},
        {QStringLiteral("move"), i18nc("@info:tooltip tool slot", "Transform"), QStringLiteral("studio_move"), BrushMode::None,
         {QStringLiteral("KritaTransform/KisToolMove"), QStringLiteral("KisToolTransform"), QStringLiteral("KisToolCrop"),
          QStringLiteral("InteractionTool")}},
        {QStringLiteral("fill"), i18nc("@info:tooltip tool slot", "Fill"), QStringLiteral("studio_fill"), BrushMode::None,
         {fillToolId, gradientToolId,
          QStringLiteral("KritaShape/KisToolLazyBrush")}},
        {QStringLiteral("shape"), i18nc("@info:tooltip tool slot", "Shape"), QStringLiteral("studio_shape"), BrushMode::None,
         // Line draws straight and bends (Krita's line, polyline and polygon are Line and Shape's Sides); Bezier is the
         // precise vector path
         {QStringLiteral("KritaShape/KisToolSuperellipse"), QStringLiteral("KritaShape/KisToolCurveStroke"), QStringLiteral("KisToolPath"),
          QStringLiteral("PathTool"), QStringLiteral("KritaShape/KisToolKnife")}},
        {QStringLiteral("text"), i18nc("@info:tooltip tool slot", "Text"), QStringLiteral("studio_text"), BrushMode::None,
         {QStringLiteral("SvgTextTool")}},
        {QStringLiteral("guides"), i18nc("@info:tooltip tool slot", "Guides"), QStringLiteral("studio_guides"), BrushMode::None,
         {QStringLiteral("KisAssistantTool")}},
    };
}

/// A smudging brush, for Blend's first use
QString blendingBrush()
{
    KisPaintOpPresetResourceServer *server = KisResourceServerProvider::instance()->paintOpPresetServer();
    KisResourceModel *model = server ? server->resourceModel() : nullptr;
    for (int row = 0; model && row < model->rowCount(); row++) {
        const QString candidate = model->index(row, 0).data(Qt::UserRole + KisAbstractResourceModel::Name).toString();
        if (candidate.contains(QStringLiteral("blend"), Qt::CaseInsensitive)
            || candidate.contains(QStringLiteral("smudge"), Qt::CaseInsensitive)
            || candidate.contains(QStringLiteral("smear"), Qt::CaseInsensitive)) {
            return candidate;
        }
    }
    return QString();
}

/// Held longer than this, a tool's key picks the tool only while held
constexpr int springHoldMs = 350;

/// Watches the whole application's events through \c filter
class EventWatcher : public QObject
{
public:
    using QObject::QObject;
    std::function<bool(QEvent *)> filter;

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        return filter && filter(event);
    }
};

/// A key that types: no tool key means anything while text is being written
bool typingInto(QWidget *widget)
{
    return qobject_cast<QLineEdit *>(widget) || widget->inherits("QTextEdit") || widget->inherits("QPlainTextEdit")
        || widget->inherits("QAbstractSpinBox") || widget->inherits("QQuickWidget");
}

} // namespace

struct KisStudioToolRail::Private
{
    KisMainWindow *mainWindow {nullptr};
    QHash<QString, ToolSlot> slots;        ///< the built-in slots available in this build, by id
    QHash<QString, QString> currentTool;   ///< slot id -> its current variant
    QSet<QString> hidden;                  ///< variants hidden from their slot's card

    QHash<QString, QPointer<QAction>> ownActions; ///< hold the shortcuts of items that have no action

    QString activeSlot;
    /// A key held to use a tool for a while: the key, the slot it was pressed in, since when
    int springKey {0};
    QString springFrom;
    QElapsedTimer springHeld;
    /// The rail's number keys, and the one whose press went to the rail, not the canvas
    QVector<QPointer<QAction>> railKeys;
    int eatenKey {0};
    QString brushSlot;                     ///< Paint, Blend or a pinned brush, whichever the current brush belongs to
    bool loadingPreset {false};
    /// The current color, and the last one a stroke was made with
    KoColor color;
    std::optional<KoColor> painted;
    /// Whether the eraser is in use, as chosen (the Erase slot, its key), not as the brush in use says
    bool erasing {false};
    /// setErasing() is turning the eraser switch itself
    bool swappingEraser {false};
    /// The tool in use before the one being switched to
    QString settledTool;
    KisStudioToolRail *q {nullptr};

    KisStudioGroups *groups() const { return KisStudioGroups::of(mainWindow); }

    /// Whether the tools can be reached by their keys: not on the start page, nor with only the canvas
    bool keysWork() const { return groups() && groups()->isShown(); }

    QAction *eraseAction() const
    {
        return mainWindow->actionCollection()->action(QStringLiteral("erase_action"));
    }

    KisCanvasResourceProvider *resources() const
    {
        return mainWindow->viewManager() ? mainWindow->viewManager()->canvasResourceProvider() : nullptr;
    }

    QString slotWithMode(BrushMode mode) const
    {
        for (auto it = slots.constBegin(); it != slots.constEnd(); ++it) {
            if (it->brush == mode) return it.key();
        }
        return QString();
    }

    QStringList visibleVariants(const QString &slotId) const
    {
        QStringList visible;
        Q_FOREACH (const QString &tool, slots.value(slotId).tools) {
            if (!hidden.contains(tool) && shownAs(tool) == tool) visible << tool;
        }
        if (visible.isEmpty() && !slots.value(slotId).tools.isEmpty()) {
            visible << slots.value(slotId).tools.first();
        }
        return visible;
    }

    QAction *toolAction(const QString &toolId) const
    {
        return mainWindow->actionCollection()->action(toolId);
    }

    /// An action that holds an item's shortcut, saved like any other
    QAction *ownAction(const QString &key, const QString &name, const QString &title, std::function<void()> run,
                       const QKeySequence &defaultKey = QKeySequence())
    {
        QPointer<QAction> &own = ownActions[key];
        if (!own) {
            own = new QAction(title, mainWindow);
            own->setObjectName(name);
            own->setShortcutContext(Qt::WindowShortcut);
            own->setShortcut(defaultKey);
            own->setProperty("defaultShortcuts", QVariant::fromValue(defaultKey.isEmpty() ? QList<QKeySequence>() : QList<QKeySequence>{defaultKey}));
            KisStudioShortcuts::restore(own);
            // a default key someone already gave a command of their own stays theirs: two on one key and neither works
            if (!defaultKey.isEmpty() && own->shortcut() == defaultKey
                && !KisStudioShortcuts::savedShortcutsHave(own->objectName())) {
                Q_FOREACH (QAction *other, KisStudioShortcuts::allActions(mainWindow)) {
                    if (other != own && other->shortcuts().contains(defaultKey) && KisStudioShortcuts::toolsOf(other).isEmpty()) {
                        own->setShortcut(QKeySequence());
                        break;
                    }
                }
            }
            mainWindow->addAction(own);
            QObject::connect(own, &QAction::triggered, mainWindow, std::move(run));
        }
        return own;
    }

    /**
     * The action behind a slot's shortcut: the eraser toggle (E) for Erase, the brush tool (B) for Paint,
     * and for the rest an action of the slot's own, which goes back to the tool it was left on.
     */
    QAction *slotAction(const QString &slotId)
    {
        const BrushMode mode = slots.value(slotId).brush;
        if (mode == BrushMode::Erase) {
            return eraseAction();
        }
        if (mode == BrushMode::Paint) {
            return toolAction(currentTool.value(slotId));
        }
        return ownAction(slotPrefix + slotId, QStringLiteral("studio_slot_") + slotId, slots.value(slotId).title,
                         [this, slotId]() { q->activateSlot(slotId); }, QKeySequence());
    }

    /// The action whose shortcut a button shows and the card edits
    QAction *shortcutActionFor(const QString &key)
    {
        if (key.startsWith(slotPrefix)) {
            return slotAction(key.mid(slotPrefix.size()));
        }
        KisStudioFind::Item item;
        if (key.startsWith(brushPrefix)) {
            if (mainWindow->studioFind()) mainWindow->studioFind()->item(key, &item);
            return ownAction(key, QStringLiteral("studio_item_") + key, item.title.isEmpty() ? key : item.title,
                             [this, key]() { q->activatePin(key); });
        }
        if (mainWindow->studioFind() && mainWindow->studioFind()->item(key, &item) && item.action) {
            return item.action;
        }
        // items with no action of their own: brushes, blend modes and the like
        return ownAction(key, QStringLiteral("studio_item_") + key, item.title.isEmpty() ? key : item.title, [this, key]() {
            if (mainWindow->studioFind()) mainWindow->studioFind()->run(key);
        });
    }

    /// The items of every strip: a tool, brush or key works wherever its button is
    QStringList allItems() const
    {
        return KisStudioBarButtons::shown(mainWindow);
    }

    /// Drops the shortcut actions of items no longer in any strip; a slot's stays, its key working without a button too
    void dropUnusedKeys()
    {
        const QStringList all = allItems();
        for (auto it = ownActions.begin(); it != ownActions.end();) {
            const bool used = all.contains(it.key()) || it.key().startsWith(slotPrefix);
            if (!used && it.value()) it.value()->deleteLater();
            it = used ? std::next(it) : ownActions.erase(it);
        }
    }
};

bool KisStudioToolRail::isOwnController(KisMainWindow *mainWindow, KoCanvasController *controller)
{
    KisView *active = mainWindow->activeView();
    if (!controller || !active) return true;
    return static_cast<KoCanvasController *>(active->canvasController()) == controller;
}

QString KisStudioToolRail::toolName(KoToolFactoryBase *factory)
{
    // the name painters know it by
    if (factory->id() == QLatin1String("KisToolSelectOutline")) return i18nc("the freehand selection tool", "Lasso");
    // the action's text is a short name, the tooltip may be a sentence
    QString name;
    if (KisActionRegistry::instance()->hasAction(factory->id())) {
        name = KisActionRegistry::instance()->getActionProperty(factory->id(), QStringLiteral("text"));
    }
    if (name.isEmpty()) {
        name = factory->toolTip();
    }
    name.remove(QLatin1Char('&'));
    if (name.endsWith(QStringLiteral(" Tool"))) {
        name.chop(5);
    }
    return KisSentenceCase::of(name);
}

KisStudioToolRail::KisStudioToolRail(KisMainWindow *mainWindow, QObject *parent)
    : QObject(parent)
    , d(new Private)
{
    d->mainWindow = mainWindow;
    // the number keys pick the tools group's buttons in order, whatever they hold
    for (int n = 1; n <= 9; n++) {
        const QString name = QStringLiteral("studio_rail_%1").arg(n);
        QAction *action = mainWindow->actionCollection()->action(name);
        if (!action) {
            action = new QAction(i18nc("@action a button on the tools rail, by its place", "Tool %1", n), mainWindow);
            action->setObjectName(name);
            action->setShortcut(QKeySequence(Qt::Key_0 + n));
            KisStudioShortcuts::restore(action);
            mainWindow->actionCollection()->addAction(name, action);
            mainWindow->addAction(action);
        }
        d->railKeys << action;
        connect(action, &QAction::triggered, this, [this, n]() {
            if (KisStudioBarButtons *tools = d->groups() ? d->groups()->toolButtons() : nullptr) tools->pick(n);
        });
    }

    // A tool's key held picks it only while held: let go, the tool before comes back. A tap switches as before.
    // The rail's number keys go before the canvas's own (1 to 6 zoom and turn it in Krita).
    auto *springs = new EventWatcher(this);
    springs->filter = [this](QEvent *event) {
        if (event->type() != QEvent::ShortcutOverride && event->type() != QEvent::KeyRelease) return false;
        auto *key = static_cast<QKeyEvent *>(event);
        const bool plain = !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
        if (event->type() == QEvent::ShortcutOverride) {
            // held, the key repeats: the tool is picked once
            if (key->isAutoRepeat()) {
                const bool ours = key->key() == d->springKey && d->keysWork() && (d->activeSlot != d->springFrom || key->key() == d->eatenKey);
                if (ours) key->accept();
                return ours;
            }
            QWidget *focus = QApplication::focusWidget();
            if (!d->keysWork() || (focus && typingInto(focus))) return false;
            if (plain) {
                d->springKey = key->key();
                d->springFrom = d->activeSlot;
                d->springHeld.start();
            }
            const QKeySequence pressed(int(key->modifiers() & ~Qt::KeypadModifier) | key->key());
            for (const QPointer<QAction> &action : qAsConst(d->railKeys)) {
                if (!action || action->shortcut() != pressed) continue;
                key->accept();
                d->eatenKey = key->key();
                action->trigger();
                return true;
            }
            return false;
        }
        if (key->isAutoRepeat()) return key->key() == d->eatenKey;
        const bool eaten = key->key() == d->eatenKey;
        if (eaten) d->eatenKey = 0;
        if (key->key() != d->springKey) return eaten;
        d->springKey = 0;
        if (KisStudioMouseKeys::keyUsed()) return eaten;
        const QString back = d->springFrom;
        if (d->springHeld.elapsed() < springHoldMs || back.isEmpty() || back == d->activeSlot) return eaten;
        if (back.startsWith(brushPrefix)) activatePin(back);
        else activateSlot(back);
        return eaten;
    };
    qApp->installEventFilter(springs);

    KisConfig cfg(true);
    Q_FOREACH (const ToolSlot &slot, toolSlots()) {
        // keep only the variants available in this build
        ToolSlot available = slot;
        available.tools.clear();
        Q_FOREACH (const QString &tool, slot.tools) {
            if (KoToolRegistry::instance()->value(tool)) {
                available.tools << tool;
            }
        }
        if (available.tools.isEmpty()) {
            continue;
        }
        d->slots.insert(slot.id, available);
        const QString remembered = cfg.readEntry<QString>(QStringLiteral("StudioToolSlot_") + slot.id, available.tools.first());
        d->currentTool.insert(slot.id, available.tools.contains(remembered) && remembered != multiBrushToolId ? remembered : available.tools.first());
    }

    const QStringList hidden = cfg.readEntry<QStringList>(hiddenKey, QStringList());
    d->hidden = QSet<QString>(hidden.begin(), hidden.end());
    d->q = this;
    // every slot's key works, on the rail or not (T for Transform, F for Fill: their tools lost their own)
    for (auto it = d->slots.constBegin(); it != d->slots.constEnd(); ++it) d->slotAction(it.key());

    // the shape tool's look lights the shape pinned with it
    connect(KisSuperellipse::Watch::instance(), &KisSuperellipse::Watch::changed, this, &KisStudioToolRail::updateActiveSlot);

    if (KoToolManager *tools = KisStudioTools::manager(d->mainWindow)) {
        connect(tools, &KoToolManager::changedTool, this, [this](KoCanvasController *controller) {
            if (!isOwnController(d->mainWindow, controller)) return;
            updateActiveSlot();
            // once what switched it is through
            QTimer::singleShot(0, this, [this]() { d->settledTool = KisStudioTools::activeToolId(); });
        });
    }
    if (QAction *erase = d->eraseAction()) {
        d->erasing = erase->isChecked();
        connect(erase, &QAction::toggled, this, &KisStudioToolRail::updateActiveSlot);
        // its key: into or out of erasing, with each side's brush
        connect(erase, &QAction::triggered, this, [this](bool on) { setErasing(on); });
        // a brush picked brings its own erasing with it (Krita's): the eraser keeps erasing, Paint keeps painting
        QPointer<QAction> action = erase;
        connect(erase, &QAction::toggled, this, [this, action](bool on) {
            if (d->swappingEraser || on == d->erasing) return;
            QTimer::singleShot(0, this, [this, action]() {
                if (action && action->isChecked() != d->erasing) action->setChecked(d->erasing);
            });
        });
    }
    // the brush tool's key (B) while erasing with the brush: back to painting; from another tool the transparent color stays
    if (QAction *brush = d->toolAction(brushToolId)) {
        connect(brush, &QAction::triggered, this, [this]() {
            if (!d->erasing || !isBrushTool(d->settledTool)) return;
            QAction *erase = d->eraseAction();
            if (erase && erase->isChecked()) erase->setChecked(false);
            setErasing(false);
        });
    }
    if (KisCanvasResourceProvider *resources = d->resources()) {
        connect(resources, &KisCanvasResourceProvider::sigPaintOpPresetChanged, this, &KisStudioToolRail::rememberPreset);
        // erasing is painting with the transparent color: any color picked, the one there was too, takes its place
        connect(resources->resourceManager(), &KoCanvasResourceProvider::canvasResourceChangeAttempted, this, [this](int key) {
            if (key == KoCanvasResource::ForegroundColor && d->erasing) setErasing(false);
        });
        // one pair of colors: Krita's background color is the one last painted with before the current. A color only
        // looked at on the way to another doesn't push it out.
        d->color = resources->fgColor();
        connect(resources, &KisCanvasResourceProvider::sigFGColorPainted, this, [this, resources](const KoColor &color) {
            // erasing doesn't use the color
            if (!resources->eraserMode() && resources->currentCompositeOp() != COMPOSITE_ERASE) d->painted = color;
        });
        connect(resources, &KisCanvasResourceProvider::sigFGColorChanged, this, [this, resources](const KoColor &color) {
            const KoColor left = d->color;
            d->color = color;
            const QRgb leftRgb = left.toQColor().rgb();
            if (leftRgb != color.toQColor().rgb() && d->painted && d->painted->toQColor().rgb() == leftRgb) resources->setBGColor(left);
        });
        // black over white, whatever was painted with before
        if (QAction *reset = mainWindow->actionCollection()->action(QStringLiteral("reset_fg_bg"))) {
            connect(reset, &QAction::triggered, this, [resources]() {
                resources->setBGColor(KoColor(Qt::white, resources->fgColor().colorSpace()));
            });
        }
    }

    // the current brush decides between Paint and Blend, see rememberPreset()
    d->brushSlot = d->slotWithMode(BrushMode::Paint);
    rememberPreset();
    updateActiveSlot();
}

KisStudioToolRail::~KisStudioToolRail() = default;

QStringList KisStudioToolRail::defaultItems()
{
    return {slotPrefix + QStringLiteral("paint"), slotPrefix + QStringLiteral("blend"), slotPrefix + QStringLiteral("erase"),
            spacePrefix, pushItem,
            slotPrefix + QStringLiteral("select"), slotPrefix + QStringLiteral("move"), slotPrefix + QStringLiteral("fill"),
            slotPrefix + QStringLiteral("shape"), slotPrefix + QStringLiteral("text"), slotPrefix + QStringLiteral("guides"),
            effectsItem};
}

QStringList KisStudioToolRail::itemsBeforeGroups()
{
    KisConfig cfg(true);
    QStringList items = cfg.readEntry<QStringList>(itemsKey, QStringList());
    if (items.isEmpty()) return defaultItems();
    // the blending brush a first start used to pin goes back to being the Blend slot
    if (!cfg.readEntry<bool>(blendSlotBackKey, false)) {
        const int at = items.indexOf(brushPrefix + blendingBrush());
        if (at >= 0 && !items.contains(slotPrefix + QStringLiteral("blend"))) items[at] = slotPrefix + QStringLiteral("blend");
    }
    // what came later and was never taken off: the effects button, and Push first among the tools
    if (!cfg.readEntry<bool>(effectsOfferedKey, false) && !items.contains(effectsItem)) items << effectsItem;
    if (!cfg.readEntry<bool>(pushOfferedKey, false) && !items.contains(pushItem)) {
        int at = 0;
        while (at < items.size() && !items[at].startsWith(spacePrefix)) at++;
        items.insert(at < items.size() ? at + 1 : 0, pushItem);
    }
    // the colors were always at its foot
    if (!items.contains(KisStudioItems::colorsKey())) items << KisStudioItems::colorsKey();
    return items;
}

QVector<QPointer<QAction>> KisStudioToolRail::numberKeys() const
{
    return d->railKeys;
}

void KisStudioToolRail::showEveryVariant()
{
    if (d->hidden.isEmpty()) return;
    d->hidden.clear();
    KisSettingsRegistry::writeLater(hiddenKey, QStringList());
    refresh();
}

void KisStudioToolRail::makeSmallDrop(KisStudioItemButton *button, int side)
{
    const int drop = (side - KisModernStyle::space1) / 2;
    button->setFixedSize(drop, drop);
    button->setIconSize(QSize(drop + 4, drop + 4));
    button->showsKey = false;
}

void KisStudioToolRail::refresh()
{
    updateActiveSlot();
    Q_EMIT looksChanged();
}

QString KisStudioToolRail::itemOf(const QString &key)
{
    if (!key.startsWith(toolPrefix)) return key;
    const QString toolId = key.mid(toolPrefix.size());
    Q_FOREACH (const ToolSlot &slot, toolSlots()) {
        if (!d->slots.value(slot.id).tools.contains(toolId)) continue;
        if (d->allItems().contains(slotPrefix + slot.id) || d->slots.value(slot.id).tools.size() < 2) break;
        d->currentTool.insert(slot.id, toolId);
        return slotPrefix + slot.id;
    }
    return key;
}

void KisStudioToolRail::addItem(const QString &key)
{
    const QString item = itemOf(key);
    KisStudioGroups *groups = d->groups();
    if (groups && !groups->tools().contains(item)) groups->setTools(groups->tools() + QStringList{item});
}

void KisStudioToolRail::bringBack(const QString &toolId)
{
    const QStringList all = d->allItems();
    bool reachable = all.contains(toolPrefix + toolId);
    bool inSlot = false;
    for (auto it = d->slots.constBegin(); it != d->slots.constEnd(); ++it) {
        if (!it->tools.contains(toolId)) continue;
        inSlot = true;
        reachable = reachable || all.contains(slotPrefix + it.key());
    }
    if (!inSlot) return;
    if (d->hidden.remove(toolId)) {
        KisSettingsRegistry::writeLater(hiddenKey, QStringList(d->hidden.values()));
        if (reachable) refresh();
    }
    if (!reachable) addItem(toolPrefix + toolId);
}

QVector<KisStudioToolRail::SlotEntry> KisStudioToolRail::slotEntries() const
{
    QVector<SlotEntry> entries;
    Q_FOREACH (const ToolSlot &slot, toolSlots()) {
        if (d->slots.contains(slot.id)) entries.append({slot.id, slot.title, KisIconUtils::loadIcon(slot.icon)});
    }
    return entries;
}

void KisStudioToolRail::pickSlot(const QString &slotId)
{
    if (!d->slots.contains(slotId)) return;
    const QString toolId = d->currentTool.value(slotId);
    if (d->hidden.remove(toolId)) KisSettingsRegistry::writeLater(hiddenKey, QStringList(d->hidden.values()));
    if (!d->allItems().contains(slotPrefix + slotId)) {
        addItem(slotPrefix + slotId);
    } else {
        refresh();
    }
    activateTool(slotId, toolId);
}

bool KisStudioToolRail::hasItem(const QString &key) const
{
    return d->groups() && d->groups()->tools().contains(key);
}

void KisStudioToolRail::removeItem(const QString &key)
{
    KisStudioGroups *groups = d->groups();
    if (!groups) return;
    QStringList items = groups->tools();
    if (items.removeAll(key)) groups->setTools(items);
}

void KisStudioItems::pinColors(const QVector<QColor> &colors)
{
    constexpr int most = 12;
    QStringList items;
    int place = -1;
    for (const QString &item : KisStudioGroups::savedTools()) {
        if (!item.startsWith(colorPrefix())) items << item;
        else if (place < 0) place = items.size();
    }
    if (place < 0) place = items.size();
    const int count = qMin(int(colors.size()), most);
    for (int i = 0; i < count; i++) {
        const QString item = colorPrefix() + colors[i * colors.size() / count].name();
        if (!items.contains(item)) items.insert(place++, item);
    }
    KisStudioGroups::saveTools(items);
}

QVector<QColor> KisStudioItems::pinnedColors()
{
    QVector<QColor> colors;
    for (const QString &item : KisStudioGroups::savedTools()) {
        if (!item.startsWith(colorPrefix())) continue;
        const QColor color = pinnedColor(item);
        if (color.isValid()) colors << color;
    }
    return colors;
}

void KisStudioToolRail::barsChanged()
{
    d->dropUnusedKeys();
    updateActiveSlot();
}

bool KisStudioToolRail::isTool(const QString &key)
{
    return key.startsWith(slotPrefix) || key.startsWith(toolPrefix) || key.startsWith(brushPrefix) || KisStudioItems::isPicked(key)
        || KisSuperellipse::lookOf(key, nullptr);
}

bool KisStudioToolRail::dress(KisStudioItemButton *button, const QString &key, int pictureSide)
{
    QIcon icon;
    QString title;
    const bool color = key.startsWith(colorPrefix);
    if (key.startsWith(slotPrefix)) {
        const QString slotId = key.mid(slotPrefix.size());
        if (!d->slots.contains(slotId)) return false;
        icon = KisIconUtils::loadIcon(d->slots[slotId].icon);
        title = d->slots[slotId].title;
        button->hasVariants = d->visibleVariants(slotId).size() > 1;
        if (button->hasVariants) {
            // scrolling steps through the variants
            button->onWheel = [this, slotId](int steps) {
                const QStringList visible = d->visibleVariants(slotId);
                const int at = qMax(0, visible.indexOf(shownAs(d->currentTool.value(slotId))));
                const int next = ((at + steps) % visible.size() + visible.size()) % visible.size();
                activateTool(slotId, visible[next]);
            };
        }
    } else {
        KisStudioFind::Item item;
        if (!KisStudioItems::find(d->mainWindow, key, &item)) return false;
        icon = color ? KisStudioItems::dropIcon(pinnedColor(key))
                     : item.icon.isNull() ? KisIconUtils::loadIcon(QStringLiteral("studio_more")) : item.icon;
        title = item.title;
    }
    // pictures of their own show larger
    button->picture = KisStudioItems::hasPicture(key);
    if (button->picture) icon = KisStudioItems::tileIcon(icon, pictureSide);
    if (button->picture || color) button->setIconSize(QSize(pictureSide, pictureSide));
    button->tint = KisStudioTints::of(key);
    if (key.startsWith(brushPrefix)) {
        const QString name = key.mid(brushPrefix.size());
        button->tweaked = [name]() {
            KisPaintOpPresetResourceServer *server = KisResourceServerProvider::instance()->paintOpPresetServer();
            KisPaintOpPresetSP preset = server ? server->resource(QString(), QString(), name) : KisPaintOpPresetSP();
            return preset && preset->isDirty();
        };
    }
    // picked, not a place to be in: it never stays lit
    button->setCheckable(!KisStudioItems::isPicked(key));
    button->setIcon(icon);
    button->setAccessibleName(title);
    if (key != KisStudioItems::symmetryKey()) button->shortcutAction = d->shortcutActionFor(key);
    if (key.startsWith(QLatin1String("action:")) && button->shortcutAction) {
        // a command whose picture tells its state (record and pause) changes with it, and a switch that is on is lit
        QPointer<QAction> action = button->shortcutAction;
        connect(action, &QAction::changed, button, [this, button, key, action]() {
            if (action && !action->icon().isNull()) button->setIcon(action->icon());
            light(button, key);
        });
    }
    if (key == KisStudioItems::symmetryKey()) {
        for (const char *name : {"hmirror_action", "vmirror_action"}) {
            if (QAction *mirror = d->mainWindow->actionCollection()->action(QLatin1String(name))) {
                connect(mirror, &QAction::toggled, button, [this, button, key]() { light(button, key); });
            }
        }
    }
    return true;
}

void KisStudioToolRail::light(KisStudioItemButton *button, const QString &key)
{
    const QString toolId = KisStudioTools::activeToolId();
    if (key.startsWith(slotPrefix)) {
        const QString id = key.mid(slotPrefix.size());
        button->setChecked(id == d->activeSlot);
        button->shortcutAction = d->slotAction(id);
        QString tip = d->slots.value(id).title;
        if (d->visibleVariants(id).size() > 1) {
            // "Guides · Guides" says nothing more
            KoToolFactoryBase *factory = KoToolRegistry::instance()->value(d->currentTool.value(id));
            if (factory && toolName(factory).compare(tip, Qt::CaseInsensitive) != 0) {
                tip = QStringLiteral("%1 · %2").arg(tip, toolName(factory));
            }
        }
        button->setToolTip(tip);
    } else if (key.startsWith(colorPrefix)) {
        button->setToolTip(button->accessibleName()
                           + i18nc("@info:tooltip a color pinned to the tools, after its name", "\nDrag onto the image: fill\nRight-click: change it"));
    } else if (key == KisStudioItems::symmetryKey()) {
        button->setChecked(KisStudioItems::isOn(d->mainWindow, {key, QString(), QIcon(), nullptr, {}}));
        button->setToolTip(i18nc("@info:tooltip", "Symmetry\nRight-click: modes"));
    } else {
        QAction *action = button->shortcutAction;
        if (key.startsWith(brushPrefix) || KisSuperellipse::lookOf(key, nullptr)) {
            button->setChecked(key == d->activeSlot);
        } else if (key.startsWith(QLatin1String("action:"))) {
            // the brush editor's action is checkable, but it only opens the editor
            button->setChecked(action && action->isCheckable() && action->isChecked() && key != brushEditorItem);
        } else {
            button->setChecked(key == toolPrefix + toolId && !d->allItems().contains(slotPrefix + d->activeSlot));
        }
        button->setToolTip(button->accessibleName());
    }
    button->update();
}

void KisStudioToolRail::runItem(const QString &key, KisStudioItemButton *button, Qt::Edge edge)
{
    if (key.startsWith(slotPrefix)) {
        const QString slotId = key.mid(slotPrefix.size());
        const BrushMode brush = d->slots.value(slotId).brush;
        if (slotId == d->activeSlot && brush != BrushMode::None) {
            // clicking the active brush slot again opens the brush's settings
            KisStudioBrushEditor::toggle(d->mainWindow, button, edge);
            updateActiveSlot();
        } else if (slotId == d->activeSlot && d->visibleVariants(slotId).size() > 1) {
            // clicking another active slot again shows its variants
            if (button && button->onCard) button->onCard(false);
            updateActiveSlot();
        } else {
            activateSlot(slotId);
        }
        return;
    }
    if (key.startsWith(brushPrefix)) {
        if (key == d->activeSlot) {
            KisStudioBrushEditor::toggle(d->mainWindow, button, edge);
            updateActiveSlot();
        } else {
            activatePin(key);
        }
        return;
    }
    if (key.startsWith(toolPrefix)) {
        KisStudioTools::switchTo(key.mid(toolPrefix.size()));
    } else if (key == brushEditorItem) {
        KisStudioBrushEditor::toggle(d->mainWindow, button, edge);
    } else {
        KisStudioItems::run(d->mainWindow, key);
    }
    updateActiveSlot();
}

void KisStudioToolRail::showItemCard(const QString &key, QWidget *anchor, const Place &place)
{
    // its modes and their settings
    if (key == KisStudioItems::symmetryKey()) {
        KisStudioSymmetryMenu::of(d->mainWindow)->popup(anchor->mapToGlobal(QPoint(0, anchor->height())));
        return;
    }
    KisStudioItemCard *card = nullptr;
    // the strip's own child, so remaking its buttons leaves a color picker opened here alone
    QWidget *strip = anchor->parentWidget();

    // a pinned color: its picker, the pin taking the color chosen (dragged off the rail, it goes)
    if (key.startsWith(colorPrefix)) {
        auto *field = new KisStudioColorField(strip);
        field->setGeometry(anchor->geometry());
        field->hide();
        field->setColor(pinnedColor(key));
        // the pin takes the color once the picker rests: one step, not one for every move of a drag
        auto pinned = QSharedPointer<QString>::create(key);
        auto *settle = new QTimer(field);
        settle->setSingleShot(true);
        settle->setInterval(250);
        connect(field, &KisStudioColorField::colorChanged, settle, qOverload<>(&QTimer::start));
        auto take = [field, pinned, become = place.become]() {
            const QString next = colorPrefix + field->color().name();
            if (next != *pinned && become(*pinned, next)) *pinned = next;
        };
        connect(settle, &QTimer::timeout, field, take);
        field->openPicker();
        // the picker closed: what it last showed is taken, and the field goes
        if (auto *popup = field->findChild<KisStudioPopup *>()) {
            connect(popup, &QObject::destroyed, field, [field, settle, take]() {
                if (settle->isActive()) take();
                field->deleteLater();
            });
        }
        return;
    }

    if (key.startsWith(slotPrefix)) {
        const QString slotId = key.mid(slotPrefix.size());
        const ToolSlot slot = d->slots.value(slotId);
        card = new KisStudioItemCard(d->mainWindow, KisIconUtils::loadIcon(slot.icon), slot.title, d->slotAction(slotId));
        const QStringList variants = d->visibleVariants(slotId);
        if (variants.size() > 1) {
            QVector<KisStudioItemCard::Choice> choices;
            Q_FOREACH (const QString &toolId, variants) {
                KoToolFactoryBase *factory = KoToolRegistry::instance()->value(toolId);
                if (!factory) continue;
                KisStudioItemCard::Choice choice;
                choice.key = toolPrefix + toolId;
                choice.icon = KisIconUtils::loadIcon(factory->iconName());
                choice.title = toolName(factory);
                choice.action = d->toolAction(toolId);
                choice.current = toolId == shownAs(d->currentTool.value(slotId));
                choice.pick = [this, slotId, toolId]() { activateTool(slotId, toolId); };
                choice.hide = [this, toolId]() {
                    d->hidden.insert(toolId);
                    KisSettingsRegistry::writeLater(hiddenKey, QStringList(d->hidden.values()));
                    QTimer::singleShot(0, this, &KisStudioToolRail::refresh);
                };
                choices << choice;
            }
            card->setChoices(choices);
        }
        QStringList hiddenHere;
        Q_FOREACH (const QString &toolId, slot.tools) {
            if (d->hidden.contains(toolId) && shownAs(toolId) == toolId) hiddenHere << toolId;
        }
        if (!hiddenHere.isEmpty()) {
            card->addCommand({KisIconUtils::loadIcon(QStringLiteral("visible")),
                              i18nc("@info:tooltip", "%1 more", hiddenHere.size()),
                              [this, hiddenHere]() {
                                  Q_FOREACH (const QString &toolId, hiddenHere) d->hidden.remove(toolId);
                                  KisSettingsRegistry::writeLater(hiddenKey, QStringList(d->hidden.values()));
                                  refresh();
                              }});
        }
    } else {
        KisStudioFind::Item item;
        if (d->mainWindow->studioFind()) d->mainWindow->studioFind()->item(key, &item);
        card = new KisStudioItemCard(d->mainWindow, key.startsWith(brushPrefix) ? KisStudioItems::tileIcon(item.icon, 28) : item.icon, item.title,
                                     d->shortcutActionFor(key));
        // a brush changed since it was saved goes back
        KisPaintOpPresetResourceServer *server = KisResourceServerProvider::instance()->paintOpPresetServer();
        const KisPaintOpPresetSP brush = key.startsWith(brushPrefix) && server ? server->resource(QString(), QString(), key.mid(brushPrefix.size())) : nullptr;
        if (KisStudioBrushMemory::isChanged(brush)) {
            card->addHeaderCommand({KisIconUtils::loadIcon(QStringLiteral("studio_reload")), i18nc("@action drop the brush's unsaved changes", "Back to the saved brush"),
                                    [window = d->mainWindow, brush]() { KisStudioBrushMemory::reset(window, brush); }});
        }
    }

    // a color of its own, to know it at a glance (a color dropped on it does the same); + picks any other
    {
        const QColor tint = KisStudioTints::of(key);
        QPointer<KisStudioItemCard> closing = card;
        card->addRow(KisStudioTints::makeRow(card, key, [closing]() { if (closing) closing->close(); },
                                             [this, key, anchor = QPointer<QWidget>(anchor), tint]() { if (anchor) pickTint(key, anchor, tint); }));
    }
    if (place.extra) place.extra(card);
    KisStudioGroups::addNewGroup(card, d->mainWindow, key, strip);
    card->addHeaderCommand({KisIconUtils::loadIcon(QStringLiteral("edit-delete")),
                      i18nc("@info:tooltip", "Remove"),
                      [remove = place.remove, key]() { remove(key); }});
    // repaint the shortcut badges, which the card may have changed
    connect(card, &QObject::destroyed, strip, [strip]() { strip->update(); });
    card->popupBeside(anchor);
}

void KisStudioToolRail::pickTint(const QString &key, QWidget *anchor, const QColor &now)
{
    // the strip's own child, so remaking its buttons leaves the open picker alone
    auto *field = new KisStudioColorField(anchor->parentWidget());
    field->setGeometry(anchor->geometry());
    field->hide();
    const QColor start = now.isValid() ? now : QColor(120, 170, 255);
    field->setColor(start);
    // taken once the picker rests: one step, not one for every move of a drag
    auto *settle = new QTimer(field);
    settle->setSingleShot(true);
    settle->setInterval(250);
    // only a color picked counts: opening the picker gives nothing
    auto take = [field, key, start]() {
        if (field->color().name() != start.name()) KisStudioTints::set(key, field->color());
    };
    connect(settle, &QTimer::timeout, field, take);
    field->openPicker();
    connect(field, &KisStudioColorField::colorChanged, settle, qOverload<>(&QTimer::start));
    if (auto *popup = field->findChild<KisStudioPopup *>()) {
        connect(popup, &QObject::destroyed, field, [field, settle, take]() {
            if (settle->isActive()) take();
            field->deleteLater();
        });
    }
}

void KisStudioToolRail::activateSlot(const QString &slotId)
{
    activateTool(slotId, d->currentTool.value(slotId));
}

void KisStudioToolRail::activateTool(const QString &slotId, const QString &toolId)
{
    if (toolId.isEmpty()) {
        return;
    }
    const ToolSlot s = d->slots.value(slotId);
    d->currentTool[slotId] = toolId;
    KisSettingsRegistry::writeLater(QStringLiteral("StudioToolSlot_") + slotId, toolId);

    QAction *erase = d->eraseAction();
    if (s.brush == BrushMode::Erase) {
        KisStudioTools::switchTo(toolId);
        if (erase && !erase->isChecked()) {
            erase->setChecked(true);
        }
        setErasing(true);
    } else if (s.brush == BrushMode::Paint || s.brush == BrushMode::Blend) {
        // from another tool the transparent color stays, as any color does; from the brush this is back to painting
        const bool erasingOn = d->erasing && !isBrushTool(KisStudioTools::activeToolId());
        if (d->erasing && !erasingOn) {
            if (erase && erase->isChecked()) erase->setChecked(false);
            setErasing(false);
        }
        const bool switchingBrush = d->brushSlot != slotId;
        KisCanvasResourceProvider *resources = d->resources();
        if (switchingBrush && resources && resources->currentPreset() && d->slots.contains(d->brushSlot)) {
            // the slot being left remembers its brush
            KisSettingsRegistry::writeLater(QStringLiteral("StudioBrushPreset_") + d->brushSlot, resources->currentPreset()->name());
        }
        d->brushSlot = slotId;
        if (erase && erase->isChecked() && !erasingOn) {
            erase->setChecked(false);
        }
        KisStudioTools::switchTo(toolId);
        if (switchingBrush) {
            loadPresetForSlot(slotId);
        }
    } else {
        KisStudioTools::switchTo(toolId);
    }
    updateActiveSlot();
}

bool KisStudioToolRail::isInUse(const QString &key) const
{
    const QString toolId = KisStudioTools::activeToolId();
    if (key.startsWith(toolPrefix)) return key.mid(toolPrefix.size()) == toolId;
    if (!key.startsWith(slotPrefix)) return false;
    const QString id = key.mid(slotPrefix.size());
    const ToolSlot slot = d->slots.value(id);
    if (slot.brush == BrushMode::None || !isBrushTool(toolId)) return slot.tools.contains(toolId);
    QAction *erase = d->eraseAction();
    const bool erasing = erase && erase->isChecked();
    return slot.brush == BrushMode::Erase ? erasing : !erasing && d->brushSlot == id;
}

void KisStudioToolRail::updateActiveSlot()
{
    const QString toolId = KisStudioTools::activeToolId();
    QAction *erase = d->eraseAction();
    const bool erasing = erase && erase->isChecked();

    const QStringList all = d->allItems();
    // a pinned brush taken away leaves its brush to Paint
    if (d->brushSlot.startsWith(brushPrefix) && !all.contains(d->brushSlot)) {
        d->brushSlot = d->slotWithMode(BrushMode::Paint);
    }
    QString active;
    if (isBrushTool(toolId)) {
        active = erasing ? d->slotWithMode(BrushMode::Erase) : d->brushSlot;
    } else {
        // a shape pinned with the look the shape tool draws now is lit in place of its slot
        if (toolId == shapeToolId) {
            const KisSuperellipse::Look now = KisSuperellipse::current();
            Q_FOREACH (const QString &key, all) {
                KisSuperellipse::Look look;
                if (KisSuperellipse::lookOf(key, &look) && look == now) {
                    active = key;
                    break;
                }
            }
        }
        // prefer a non-brush slot in a strip that has the tool, then fall back to Paint
        Q_FOREACH (const QString &key, all) {
            if (!active.isEmpty()) break;
            const QString id = key.mid(slotPrefix.size());
            if (key.startsWith(slotPrefix) && d->slots.contains(id) && d->slots[id].brush == BrushMode::None
                && d->slots[id].tools.contains(toolId)) {
                active = id;
                break;
            }
        }
        if (active.isEmpty()) {
            const QString paint = d->slotWithMode(BrushMode::Paint);
            if (!paint.isEmpty() && d->slots[paint].tools.contains(toolId)) {
                active = paint;
            }
        }
    }
    // the multibrush is a toggle on the brush, not a variant to return to
    if (!active.isEmpty() && toolId != multiBrushToolId && d->slots.value(active).tools.contains(toolId)) {
        d->currentTool[active] = toolId;
    }
    d->activeSlot = active;

    Q_EMIT toolInUseChanged();
}

void KisStudioToolRail::rememberPreset()
{
    KisCanvasResourceProvider *resources = d->resources();
    if (d->loadingPreset || !resources || !resources->currentPreset()) {
        return;
    }
    const QString name = resources->currentPreset()->name();
    KisStudioBrushPicker::recordUse(name);

    // a pinned brush lights its own button, and Paint keeps the brush it had
    if (d->allItems().contains(brushPrefix + name)) {
        if (d->brushSlot != brushPrefix + name) {
            d->brushSlot = brushPrefix + name;
            updateActiveSlot();
        }
        return;
    }
    if (d->brushSlot.startsWith(brushPrefix)) {
        d->brushSlot = d->slotWithMode(BrushMode::Paint);
        updateActiveSlot();
    }

    // a brush remembered by a slot selects that slot, so the highlight matches the brush (e.g. after a restart)
    KisConfig cfg(true);
    for (auto it = d->slots.constBegin(); it != d->slots.constEnd(); ++it) {
        if ((it->brush == BrushMode::Paint || it->brush == BrushMode::Blend)
            && cfg.readEntry<QString>(QStringLiteral("StudioBrushPreset_") + it.key()) == name) {
            if (d->brushSlot != it.key()) {
                d->brushSlot = it.key();
                updateActiveSlot();
            }
            return;
        }
    }

    QAction *erase = d->eraseAction();
    if (!isBrushTool(KisStudioTools::activeToolId()) || (erase && erase->isChecked()) || d->brushSlot.isEmpty()) {
        return;
    }
    // a brush picked in Paint or Blend becomes that slot's brush
    KisSettingsRegistry::writeLater(QStringLiteral("StudioBrushPreset_") + d->brushSlot, name);
}

void KisStudioToolRail::setErasing(bool on)
{
    // the eraser is a switch on the brush in hand: no brush of its own
    KisCanvasResourceProvider *resources = d->resources();
    d->erasing = on;
    if (!resources || d->swappingEraser) return;
    d->swappingEraser = true;
    if (resources->eraserMode() != on) resources->setEraserMode(on);
    d->swappingEraser = false;
    updateActiveSlot();
}

void KisStudioToolRail::activatePin(const QString &key)
{
    KisCanvasResourceProvider *resources = d->resources();
    KisPaintOpPresetResourceServer *server = KisResourceServerProvider::instance()->paintOpPresetServer();
    const QString name = key.mid(brushPrefix.size());
    KisPaintOpPresetSP preset = server ? server->resource(QString(), QString(), name) : KisPaintOpPresetSP();
    if (!resources || !preset) {
        return;
    }
    QAction *erase = d->eraseAction();
    if (d->erasing) {
        if (erase && erase->isChecked()) erase->setChecked(false);
        setErasing(false);
    } else if (erase && erase->isChecked()) {
        erase->setChecked(false);
    }
    d->brushSlot = key;
    KisStudioTools::switchTo(brushToolId);
    if (!resources->currentPreset() || resources->currentPreset()->name() != name) {
        d->loadingPreset = true;
        if (KisPaintopBox *box = d->mainWindow->viewManager() ? d->mainWindow->viewManager()->paintOpBox() : nullptr) {
            box->resourceSelected(preset);
        } else {
            resources->setPaintOpPreset(preset);
        }
        d->loadingPreset = false;
    }
    updateActiveSlot();
}

void KisStudioToolRail::loadPresetForSlot(const QString &slotId)
{
    KisCanvasResourceProvider *resources = d->resources();
    KisPaintOpPresetResourceServer *server = KisResourceServerProvider::instance()->paintOpPresetServer();
    if (!resources || !server) {
        return;
    }

    QString name = KisConfig(true).readEntry<QString>(QStringLiteral("StudioBrushPreset_") + slotId);
    if (name.isEmpty() && d->slots.value(slotId).brush == BrushMode::Blend) {
        name = blendingBrush();
    }
    if (name.isEmpty() || (resources->currentPreset() && resources->currentPreset()->name() == name)) {
        return;
    }

    KisPaintOpPresetSP preset = server->resource(QString(), QString(), name);
    if (preset) {
        d->loadingPreset = true;
        // through the paintop box, which switches the editors to the brush's engine
        if (KisPaintopBox *box = d->mainWindow->viewManager() ? d->mainWindow->viewManager()->paintOpBox() : nullptr) {
            box->resourceSelected(preset);
        } else {
            resources->setPaintOpPreset(preset);
        }
        d->loadingPreset = false;
        KisSettingsRegistry::writeLater(QStringLiteral("StudioBrushPreset_") + slotId, name);
    }
}
