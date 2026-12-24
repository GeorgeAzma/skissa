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
#include <KoToolBase.h>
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
#include "KisStudioMaskColors.h"
#include "KisStudioItemButton.h"
#include "KisStudioGroups.h"
#include "KisStudioBarButtons.h"
#include "KisStudioGuides.h"
#include "KisStudioPaint.h"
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
const QString transformToolId = QStringLiteral("KisToolTransform");
const QString pushOfferedKey = QStringLiteral("StudioRailPushOffered");
/// The brush; named so since it was one of three, with Blend and Erase
const QString brushSlotId = QStringLiteral("paint");

struct ToolSlot {
    QString id;
    QString title;
    QString icon;
    bool brush;
    QStringList tools; ///< the variants; the first is the default
};

QVector<ToolSlot> toolSlots()
{
    return {
        {brushSlotId, i18nc("@info:tooltip tool slot", "Brush"), QStringLiteral("studio_paint"), true, {brushToolId, multiBrushToolId}},
        {QStringLiteral("select"), i18nc("@info:tooltip tool slot", "Select"), QStringLiteral("studio_select"), false,
         // the lasso cleans up a rough rectangle or ellipse, its clicked corners move, and its lines take new ones where
         // dragged: Krita's other selection tools are found by name and by key
         {lassoToolId, areaToolId, sameColorToolId}},
        {QStringLiteral("move"), i18nc("@info:tooltip tool slot", "Move"), QStringLiteral("studio_move"), false,
         {transformToolId}},
        {QStringLiteral("fill"), i18nc("@info:tooltip tool slot", "Fill"), QStringLiteral("studio_fill"), false,
         {fillToolId, gradientToolId}},
        {QStringLiteral("shape"), i18nc("@info:tooltip tool slot", "Shape"), QStringLiteral("studio_shape"), false,
         // Line draws straight and bends (Krita's line, polyline and polygon are Line and Shape's Sides). Vector paths
         // (Bezier, Edit shapes), the knife and the colorize mask are found by name and by key
         {QStringLiteral("KritaShape/KisToolSuperellipse"), QStringLiteral("KritaShape/KisToolCurveStroke")}},
        {QStringLiteral("text"), i18nc("@info:tooltip tool slot", "Text"), QStringLiteral("studio_text"), false,
         {QStringLiteral("SvgTextTool")}},
    };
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
    bool springErasing {false};
    QElapsedTimer springHeld;
    /// The rail's number keys, and the one whose press went to the rail, not the canvas
    QVector<QPointer<QAction>> railKeys;
    int eatenKey {0};
    QString brushSlot;                     ///< the brush button or a pinned brush, whichever the current brush belongs to
    bool loadingPreset {false};
    /// The current color, and the last one a stroke was made with
    KoColor color;
    std::optional<KoColor> painted;
    /// A mask has two colors of its own, which leave these as they are
    QPointer<KisStudioMaskColors> maskColors;
    /// Whether the eraser is in use, as chosen (its key, the transparent color), not as the brush in use says
    bool erasing {false};
    /// setErasing() is turning the eraser switch itself
    bool swappingEraser {false};
    /// The tool in use before the one being switched to
    QString settledTool;
    KisStudioToolRail *q {nullptr};

    KisStudioGroups *groups() const { return KisStudioGroups::of(mainWindow); }

    /// Whether the tools can be reached by their keys: not on the start page, nor with only the canvas
    bool keysWork() const { return groups() && groups()->isShown(); }

    /// Whether Push is the tool in use: Krita's transform tool in its liquify mode
    bool pushing() const
    {
        if (KisStudioTools::activeToolId(mainWindow) != transformToolId) return false;
        const QObject *tool = transformTool();
        // KisToolTransform::LiquifyTransformMode
        return tool && tool->property("transformMode").toInt() == 3;
    }

    QObject *transformTool() const
    {
        KoToolManager *tools = KisStudioTools::manager(mainWindow);
        KoCanvasController *controller = tools ? tools->activeCanvasController() : nullptr;
        return controller && controller->canvas() ? tools->toolById(controller->canvas(), transformToolId) : nullptr;
    }

    QAction *eraseAction() const
    {
        return mainWindow->actionCollection()->action(QStringLiteral("erase_action"));
    }

    KisCanvasResourceProvider *resources() const
    {
        return mainWindow->viewManager() ? mainWindow->viewManager()->canvasResourceProvider() : nullptr;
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
     * The action behind a slot's shortcut: the brush tool (B) for the brush, and for the rest an action of the slot's
     * own, which goes back to the tool it was left on.
     */
    QAction *slotAction(const QString &slotId)
    {
        if (slots.value(slotId).brush) return toolAction(currentTool.value(slotId));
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
    // it moves, sizes, turns and bends what is under the pen
    if (factory->id() == transformToolId) return i18nc("the tool that moves, sizes and turns the picture", "Move");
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
                const bool ours = key->key() == d->springKey && d->keysWork()
                    && (d->activeSlot != d->springFrom || d->erasing != d->springErasing || key->key() == d->eatenKey);
                if (ours) key->accept();
                return ours;
            }
            QWidget *focus = QApplication::focusWidget();
            if (!d->keysWork() || (focus && typingInto(focus))) return false;
            if (plain) {
                d->springKey = key->key();
                d->springFrom = d->activeSlot;
                d->springErasing = d->erasing;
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
        if (d->springHeld.elapsed() < springHoldMs || back.isEmpty()) return eaten;
        if (back == d->activeSlot) {
            if (d->erasing != d->springErasing) setErasing(d->springErasing);
            return eaten;
        }
        if (back.startsWith(brushPrefix)) activatePin(back);
        else if (back == pushItem) KisStudioItems::run(d->mainWindow, back);
        else if (back.startsWith(toolPrefix)) KisStudioTools::switchTo(back.mid(toolPrefix.size()));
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
            if (QObject *transform = KisStudioTools::activeToolId(d->mainWindow) == transformToolId ? d->transformTool() : nullptr) {
                connect(transform, SIGNAL(transformModeChanged()), this, SLOT(updateActiveSlot()), Qt::UniqueConnection);
                // pixels taken in hand while selecting: put down, the selection tool comes back
                if (d->settledTool != transformToolId) {
                    transform->setProperty("skissaSelectingTool", d->settledTool.startsWith(QLatin1String("KisToolSelect")) ? d->settledTool : QString());
                }
            }
            updateActiveSlot();
            // once what switched it is through
            QTimer::singleShot(0, this, [this]() { d->settledTool = KisStudioTools::activeToolId(); });
        });
    }
    if (QAction *erase = d->eraseAction()) {
        // drawn solid while it is on
        erase->setIcon(KisIconUtils::loadIcon(QStringLiteral("studio_erase_mode")));
        d->erasing = erase->isChecked();
        connect(erase, &QAction::toggled, this, &KisStudioToolRail::updateActiveSlot);
        // its key: into or out of erasing, with each side's brush
        connect(erase, &QAction::triggered, this, [this](bool on) { setErasing(on); });
        // a brush picked brings its own erasing with it (Krita's): what was chosen stays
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
    // Krita's Move tool is a part of Transform here: its key takes that one (held, it still moves for the while)
    if (QAction *move = d->toolAction(QStringLiteral("KritaTransform/KisToolMove"))) {
        connect(move, &QAction::triggered, this, [this]() { activateTool(QStringLiteral("move"), transformToolId); });
    }
    if (KisCanvasResourceProvider *resources = d->resources()) {
        d->maskColors = KisStudioMaskColors::of(mainWindow);
        connect(resources, &KisCanvasResourceProvider::sigPaintOpPresetChanged, this, &KisStudioToolRail::rememberPreset);
        // erasing is painting with the transparent color: any color picked, the one there was too, takes its place
        connect(resources->resourceManager(), &KoCanvasResourceProvider::canvasResourceChangeAttempted, this, [this](int key) {
            const bool color = key == KoCanvasResource::ForegroundColor && !d->maskColors->isSwapping();
            if ((color || key == KisStudioPaint::resourceKey) && d->erasing) setErasing(false);
            // and a pattern's or a gradient's place
            if (!color || !d->resources()) return;
            KoCanvasResourceProvider *manager = d->resources()->resourceManager();
            if (KisStudioPaint::kind(manager) != KisStudioPaint::Color) KisStudioPaint::setKind(manager, KisStudioPaint::Color);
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
            if (d->maskColors->isOn() || d->maskColors->isSwapping()) return;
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

    d->brushSlot = brushSlotId;
    rememberPreset();
    updateActiveSlot();
}

KisStudioToolRail::~KisStudioToolRail() = default;

QString KisStudioToolRail::brushItem()
{
    return slotPrefix + brushSlotId;
}

QString KisStudioToolRail::slotNow(const QString &key)
{
    // guides are laid from their button, with no tool of their own
    if (key == slotPrefix + QLatin1String("guides") || key == toolPrefix + QLatin1String("KisAssistantTool")) return KisStudioItems::symmetryKey();
    // Transform moves too
    if (key == toolPrefix + QLatin1String("KritaTransform/KisToolMove")) return toolPrefix + transformToolId;
    return key == slotPrefix + QLatin1String("blend") || key == slotPrefix + QLatin1String("erase") ? brushItem() : key;
}

QString KisStudioToolRail::keyNow(const QString &key)
{
    return key == slotPrefix + QLatin1String("erase") ? QStringLiteral("action:erase_action") : slotNow(key);
}

QStringList KisStudioToolRail::defaultItems()
{
    return {brushItem(), pushItem,
            slotPrefix + QStringLiteral("select"), slotPrefix + QStringLiteral("move"), slotPrefix + QStringLiteral("fill"),
            slotPrefix + QStringLiteral("shape"), effectsItem};
}

QStringList KisStudioToolRail::untouchedNow(const QStringList &items)
{
    QStringList before = defaultItems();
    before.insert(before.size() - 1, slotPrefix + QStringLiteral("text"));
    before.insert(before.size() - 1, slotNow(slotPrefix + QStringLiteral("guides")));
    // Push stood after a gap for a while
    QStringList tools;
    for (const QString &item : items) {
        if (!item.startsWith(spacePrefix)) tools << item;
    }
    return tools == before ? defaultItems() : items;
}

QStringList KisStudioToolRail::itemsBeforeGroups()
{
    KisConfig cfg(true);
    QStringList items = cfg.readEntry<QStringList>(itemsKey, QStringList());
    if (items.isEmpty()) return defaultItems();
    // what came later and was never taken off: the effects button, and Push first among the tools
    if (!cfg.readEntry<bool>(effectsOfferedKey, false) && !items.contains(effectsItem)) items << effectsItem;
    if (!cfg.readEntry<bool>(pushOfferedKey, false) && !items.contains(pushItem)) {
        int at = 0;
        while (at < items.size() && !items[at].startsWith(spacePrefix)) at++;
        items.insert(at < items.size() ? at + 1 : 0, pushItem);
    }
    items.removeAll(KisStudioItems::colorsKey());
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
    for (auto it = d->slots.constBegin(); it != d->slots.constEnd(); ++it) {
        if (it->tools.first() == key.mid(toolPrefix.size())) return slotPrefix + it.key();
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
    if (!d->hidden.remove(toolId)) return;
    KisSettingsRegistry::writeLater(hiddenKey, QStringList(d->hidden.values()));
    refresh();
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
    bringBack(toolId);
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
    if (key.startsWith(slotPrefix)) {
        const QString id = key.mid(slotPrefix.size());
        button->setChecked(id == d->activeSlot);
        button->shortcutAction = d->slotAction(id);
        QString tip = d->slots.value(id).title;
        // the brush in hand erases: its button shows the eraser, and a press paints again
        if (d->slots.value(id).brush) button->setIcon(KisIconUtils::loadIcon(d->erasing ? QStringLiteral("studio_erase") : d->slots[id].icon));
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
        button->setToolTip(button->accessibleName());
    } else {
        QAction *action = button->shortcutAction;
        if (key.startsWith(brushPrefix) || KisSuperellipse::lookOf(key, nullptr)) {
            button->setChecked(key == d->activeSlot);
        } else if (key.startsWith(QLatin1String("action:"))) {
            // the brush editor's action is checkable, but it only opens the editor
            button->setChecked(key == d->activeSlot || (action && action->isCheckable() && action->isChecked() && key != brushEditorItem));
        } else {
            button->setChecked(key == d->activeSlot);
        }
        button->setToolTip(button->accessibleName());
    }
    button->update();
}

void KisStudioToolRail::runItem(const QString &key, KisStudioItemButton *button, Qt::Edge edge)
{
    if (key.startsWith(slotPrefix)) {
        const QString slotId = key.mid(slotPrefix.size());
        const bool brush = d->slots.value(slotId).brush;
        if (slotId == d->activeSlot && brush && !d->erasing) {
            // clicking the brush in use again opens the brush's settings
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
        if (key == d->activeSlot && !d->erasing) {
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
    } else if (key == KisStudioItems::symmetryKey()) {
        KisStudioGuides::open(d->mainWindow, button, edge);
    } else {
        KisStudioItems::run(d->mainWindow, key);
    }
    updateActiveSlot();
}

void KisStudioToolRail::showItemCard(const QString &key, QWidget *anchor, const Place &place)
{
    // its modes and their settings
    if (key == KisStudioItems::symmetryKey()) {
        KisStudioGuides::open(d->mainWindow, anchor);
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
    if (s.brush) {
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
    } else if (toolId == transformToolId && d->pushing()) {
        // the same tool of Krita's: back from Push to its box
        KisStudioItems::run(d->mainWindow, QStringLiteral("action:KisToolTransformFree"));
    } else {
        KisStudioTools::switchTo(toolId);
    }
    updateActiveSlot();
}

bool KisStudioToolRail::pushing() const
{
    return d->pushing();
}

bool KisStudioToolRail::isInUse(const QString &key) const
{
    const QString toolId = KisStudioTools::activeToolId();
    if (key.startsWith(toolPrefix)) return key.mid(toolPrefix.size()) == toolId;
    if (!key.startsWith(slotPrefix)) return false;
    const QString id = key.mid(slotPrefix.size());
    const ToolSlot slot = d->slots.value(id);
    return slot.tools.contains(toolId) && (!slot.brush || !isBrushTool(toolId) || d->brushSlot == id);
}

void KisStudioToolRail::updateActiveSlot()
{
    const QString toolId = KisStudioTools::activeToolId();
    KisStudioGuides::sync(d->mainWindow);
    const QStringList all = d->allItems();
    // a pinned brush taken away leaves its brush to the brush button
    if (d->brushSlot.startsWith(brushPrefix) && !all.contains(d->brushSlot)) {
        d->brushSlot = brushSlotId;
    }
    QString active;
    if (isBrushTool(toolId)) {
        active = d->brushSlot;
    } else if (d->pushing()) {
        active = pushItem;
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
        // a button of its own goes before the slot the tool is in
        if (active.isEmpty() && all.contains(toolPrefix + toolId)) active = toolPrefix + toolId;
        // prefer a non-brush slot in a strip that has the tool, then fall back to the brush
        Q_FOREACH (const QString &key, all) {
            if (!active.isEmpty()) break;
            const QString id = key.mid(slotPrefix.size());
            if (key.startsWith(slotPrefix) && d->slots.contains(id) && !d->slots[id].brush
                && d->slots[id].tools.contains(toolId)) {
                active = id;
                break;
            }
        }
        if (active.isEmpty()) {
            active = d->slots.value(brushSlotId).tools.contains(toolId) ? brushSlotId : toolPrefix + toolId;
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

    // a pinned brush lights its own button, and the brush button keeps the brush it had
    if (d->allItems().contains(brushPrefix + name)) {
        if (d->brushSlot != brushPrefix + name) {
            d->brushSlot = brushPrefix + name;
            updateActiveSlot();
        }
        return;
    }
    if (d->brushSlot.startsWith(brushPrefix)) {
        d->brushSlot = brushSlotId;
        updateActiveSlot();
    }

    QAction *erase = d->eraseAction();
    if (!isBrushTool(KisStudioTools::activeToolId()) || (erase && erase->isChecked()) || d->brushSlot.isEmpty()) {
        return;
    }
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

    const QString name = KisConfig(true).readEntry<QString>(QStringLiteral("StudioBrushPreset_") + slotId);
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
