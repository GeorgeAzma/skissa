/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioToolRail.h"
#include "KisStudioRings.h"

#include <QMenu>

#include "KisStudioGuides.h"
#include "tool/kis_tool.h"
#include "KisStudioMouseKeys.h"

#include <QAction>
#include <QApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QShortcutEvent>
#include <QTabletEvent>
#include <QTimer>

#include <KConfigGroup>
#include <KSharedConfig>
#include <KoColorSpaceConstants.h>
#include <kactioncollection.h>
#include <klocalizedstring.h>

#include <kis_icon_utils.h>

#include "KisMainWindow.h"
#include "KisSettingsRegistry.h"
#include "KisStudioBrushPicker.h"
#include "KisStudioItemCard.h"
#include "KisStudioItems.h"
#include "KisViewManager.h"
#include "canvas/kis_canvas2.h"
#include "kis_config.h"
#include "kis_coordinates_converter.h"
#include "kis_image.h"
#include "kis_paint_device.h"
#include "kis_selection.h"

namespace
{

const QString mainKey = QStringLiteral("StudioRadialSlots");
/// The command that opens it, under the name its key is saved by
const QString actionName = QStringLiteral("studio_ring_main");
const QString recentPrefix = QStringLiteral("radial:recent:");
/// A place left free; an empty text there means its default, as saved by earlier versions
const QString freePlace = QStringLiteral("radial:none");
constexpr int aroundPlaces = 9;

/// Clockwise from the top, then the selection's commands over it
QStringList defaults()
{
    return {KisStudioRings::colorHere(),
            QStringLiteral("action:edit_redo"),
            recentPrefix + QStringLiteral("1"),
            recentPrefix + QStringLiteral("2"),
            recentPrefix + QStringLiteral("3"),
            recentPrefix + QStringLiteral("4"),
            recentPrefix + QStringLiteral("5"),
            QStringLiteral("action:erase_action"),
            QStringLiteral("action:edit_undo"),
            QStringLiteral("action:invert_selection"),
            QStringLiteral("action:deselect"),
            QStringLiteral("action:clear")};
}

/// Rings the artist made in earlier versions: what each holds becomes a group over the canvas
void keepOldRings()
{
    KConfigGroup config = KSharedConfig::openConfig()->group(QString());
    const QString ringsKey = QStringLiteral("StudioRings");
    config.deleteEntry(QStringLiteral("StudioRightClickRing"));
    if (!config.hasKey(ringsKey)) return;
    const QString groupsKey = QStringLiteral("StudioGroups");
    QJsonArray groups = QJsonDocument::fromJson(config.readEntry(groupsKey, QString()).toUtf8()).array();
    const int before = groups.size();
    Q_FOREACH (const QString &id, config.readEntry(ringsKey, QStringList())) {
        const QString itemsKey = QStringLiteral("StudioRing_") + id;
        QStringList items = config.readEntry(itemsKey, QStringList());
        items.removeAll(QString());
        // the color here and the recent brushes are the ring's alone
        items = items.filter(QRegularExpression(QStringLiteral("^(?!radial:)")));
        items.removeDuplicates();
        if (!items.isEmpty()) {
            groups << QJsonObject{{QStringLiteral("items"), QJsonArray::fromStringList(items)}, {QStringLiteral("columns"), 2},
                                  {QStringLiteral("x"), 0.5}, {QStringLiteral("y"), 0.4}};
        }
        config.deleteEntry(itemsKey);
        config.deleteEntry(QStringLiteral("StudioRingName_") + id);
    }
    if (groups.size() != before) config.writeEntry(groupsKey, QString::fromUtf8(QJsonDocument(groups).toJson(QJsonDocument::Compact)));
    config.deleteEntry(ringsKey);
}

} // namespace

struct KisStudioRings::Private
{
    KisMainWindow *mainWindow {nullptr};
    QPointer<KisStudioRing> ring;
    QPointer<QAction> action;
    /// The button of a pen press taken here: Windows sends a mouse press of its own after it, swallowed with its release
    Qt::MouseButton penPress {Qt::NoButton};
    QElapsedTimer penPressed;
    Qt::MouseButton eatRelease {Qt::NoButton};
};

KisStudioRings::KisStudioRings(KisMainWindow *mainWindow)
    : QObject(mainWindow)
    , d(new Private)
{
    d->mainWindow = mainWindow;
    keepOldRings();
    auto *action = new QAction(KisIconUtils::loadIcon(QStringLiteral("studio_ring")), name(), mainWindow);
    action->setObjectName(actionName);
    action->setShortcutContext(Qt::WindowShortcut);
    // Open once per key press, not on auto-repeat
    action->setAutoRepeat(false);
    KisStudioShortcuts::restore(action);
    mainWindow->actionCollection()->addAction(actionName, action);
    connect(action, &QAction::triggered, this, [this]() { openRing(0); });
    action->installEventFilter(this);
    d->action = action;
}

KisStudioRings::~KisStudioRings() = default;

void KisStudioRings::setOnCanvas(bool on)
{
    qApp->removeEventFilter(this);
    if (on) qApp->installEventFilter(this);
}

bool KisStudioRings::eventFilter(QObject *watched, QEvent *event)
{
    const QEvent::Type type = event->type();
    // Opened by its shortcut (not a menu or Find): remember the key so releasing it can select
    if (type == QEvent::Shortcut && !static_cast<QShortcutEvent *>(event)->isAmbiguous()) {
        if (watched == d->action && d->action->isEnabled()) {
            const QKeySequence key = static_cast<QShortcutEvent *>(event)->key();
            openRing(key.isEmpty() ? 0 : key[0] & ~int(Qt::KeyboardModifierMask));
            return true;
        }
    }
    if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonRelease && type != QEvent::TabletPress && type != QEvent::MouseButtonDblClick) {
        return QObject::eventFilter(watched, event);
    }
    return rightClick(watched, event);
}

bool KisStudioRings::rightClick(QObject *watched, QEvent *event)
{
    const QEvent::Type type = event->type();
    if (type != QEvent::TabletPress) {
        const Qt::MouseButton button = static_cast<QMouseEvent *>(event)->button();
        if (type != QEvent::MouseButtonRelease && button == d->penPress) {
            d->penPress = Qt::NoButton;
            if (d->penPressed.elapsed() < QApplication::doubleClickInterval()) {
                d->eatRelease = button;
                return true;
            }
        }
        if (type == QEvent::MouseButtonRelease) {
            if (button != d->eatRelease) return false;
            d->eatRelease = Qt::NoButton;
            return true;
        }
    }

    KisViewManager *view = d->mainWindow->viewManager();
    KisCanvas2 *canvas = view ? view->canvasBase() : nullptr;
    QWidget *canvasWidget = canvas ? canvas->canvasWidget() : nullptr;
    if (!canvasWidget || watched != canvasWidget) return false;

    QPoint global;
    Qt::MouseButton button;
    Qt::MouseButtons buttons;
    Qt::KeyboardModifiers modifiers;
    if (type == QEvent::TabletPress) {
        auto *tablet = static_cast<QTabletEvent *>(event);
        global = tablet->globalPos();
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
        // held for something else: the ring comes with a tap (rightTap)
        if (KisStudioMouseKeys::takes(canvasWidget, mouse)) return false;
        global = mouse->globalPos();
        button = mouse->button();
        buttons = mouse->buttons();
        modifiers = mouse->modifiers();
    }
    // a right press with a painting tool, not while another button is down (painting)
    if (button != Qt::RightButton || buttons != Qt::RightButton || modifiers != Qt::NoModifier || !KisStudioBrushPicker::paintToolActive()) {
        return false;
    }
    // a guide's own commands come instead (KisPopupWidgetAction)
    if (KisStudioGuides::toolAt(canvas, canvas->coordinatesConverter()->widgetToDocument(QPointF(canvasWidget->mapFromGlobal(global))), true)) return false;
    if (type == QEvent::TabletPress) {
        d->penPress = button;
        d->penPressed.start();
    }
    show(global, here(global));
    d->ring->hold(0, type == QEvent::TabletPress);
    d->ring->buttonReleased = [this](bool pen) {
        if (!pen) d->eatRelease = Qt::NoButton;
    };
    return true;
}

void KisStudioRings::rightTap(const QPoint &global)
{
    KisViewManager *view = d->mainWindow->viewManager();
    KisCanvas2 *canvas = view ? view->canvasBase() : nullptr;
    if (canvas && canvas->canvasWidget()) {
        const QPointF at = canvas->coordinatesConverter()->widgetToDocument(QPointF(canvas->canvasWidget()->mapFromGlobal(global)));
        KisTool *guides = KisStudioGuides::toolAt(canvas, at, true);
        if (QMenu *menu = guides ? guides->popupActionsMenu() : nullptr) {
            menu->popup(global);
            return;
        }
    }
    show(global, here(global));
}

KisStudioRing::Here KisStudioRings::here(const QPoint &global) const
{
    KisStudioRing::Here here;
    KisViewManager *view = d->mainWindow->viewManager();
    KisCanvas2 *canvas = view ? view->canvasBase() : nullptr;
    if (!canvas || !canvas->canvasWidget()) return here;
    // the image's color under the pointer, as it shows
    if (KisImageSP image = canvas->image()) {
        const QPoint pixel = canvas->coordinatesConverter()->widgetToImage(QPointF(canvas->canvasWidget()->mapFromGlobal(global))).toPoint();
        if (image->bounds().contains(pixel)) {
            image->projection()->pixel(pixel.x(), pixel.y(), &here.color);
            here.color.setOpacity(OPACITY_OPAQUE_U8);
            here.hasColor = true;
        }
    }
    const KisSelectionSP selection = view->selection();
    here.selection = selection && !selection->selectedExactRect().isEmpty();
    return here;
}

void KisStudioRings::show(const QPoint &global, const KisStudioRing::Here &here)
{
    if (d->ring) d->ring->close();
    KisViewManager *view = d->mainWindow->viewManager();
    KisCanvas2 *canvas = view ? view->canvasBase() : nullptr;
    d->ring = new KisStudioRing(this, d->mainWindow);
    d->ring->openAt(global, here, canvas ? canvas->canvasWidget() : nullptr);
}

void KisStudioRings::reopen(const QPoint &global, const KisStudioRing::Here &here)
{
    // once Find, which gave the item, is gone
    QTimer::singleShot(0, this, [this, global, here]() { show(global, here); });
}

QString KisStudioRings::colorHere() { return QStringLiteral("radial:color"); }

bool KisStudioRings::isSetting(const QString &id)
{
    return id == mainKey;
}

int KisStudioRings::recentBrush(const QString &key)
{
    return key.startsWith(recentPrefix) ? qMax(0, key.mid(recentPrefix.size()).toInt() - 1) : -1;
}

QString KisStudioRings::defaultItem(int index)
{
    return defaults().value(index);
}

QString KisStudioRings::titleOf(const QString &key) const
{
    if (key == colorHere()) return i18nc("@info the ring's color slot: the color under the pointer", "Color here");
    const int recent = recentBrush(key);
    if (recent >= 0) return i18nc("@info a brush used lately, 1 the last", "Recent brush %1", recent + 1);
    KisStudioFind::Item item;
    return KisStudioItems::find(d->mainWindow, key, &item) ? item.title : key.section(QLatin1Char(':'), 1);
}

QAction *KisStudioRings::action() const
{
    return d->action;
}

int KisStudioRings::places() const
{
    return aroundPlaces;
}

QStringList KisStudioRings::items() const
{
    QStringList items = defaults();
    const QStringList saved = KSharedConfig::openConfig()->group(QString()).readEntry(mainKey, QStringList());
    for (int i = 0; i < qMin(saved.size(), items.size()); i++) {
        if (!saved[i].isEmpty()) items[i] = saved[i] == freePlace ? QString() : KisStudioToolRail::keyNow(saved[i]);
    }
    return items;
}

void KisStudioRings::setItems(const QStringList &items)
{
    QStringList kept = items;
    kept.replaceInStrings(QRegularExpression(QStringLiteral("^$")), freePlace);
    KisSettingsRegistry::writeItems(mainKey, kept);
}

void KisStudioRings::put(int index, const QString &key)
{
    QStringList ring = items();
    if (index < 0 || index >= ring.size()) return;
    const int already = key.isEmpty() ? -1 : ring.indexOf(key);
    if (already >= 0) ring.swapItemsAt(index, already);
    else ring[index] = key;
    setItems(ring);
}

QString KisStudioRings::name() const
{
    return i18nc("@title the ring of items the right button opens", "Ring");
}

void KisStudioRings::openRing(int heldKey)
{
    if (d->ring && d->ring->isVisible()) {
        d->ring->close();
        return;
    }
    const QPoint global = QCursor::pos();
    show(global, here(global));
    if (heldKey) d->ring->hold(heldKey, false);
}
