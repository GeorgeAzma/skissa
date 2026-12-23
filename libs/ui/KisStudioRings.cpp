/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioRings.h"
#include "KisStudioMouseKeys.h"
#include <KisProfile.h>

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

const QString ringsKey = QStringLiteral("StudioRings");
QString itemsKey(const QString &id) { return QStringLiteral("StudioRing_") + id; }
QString nameKey(const QString &id) { return QStringLiteral("StudioRingName_") + id; }
QString actionName(const QString &id) { return QStringLiteral("studio_ring_") + id; }

const QString mainKey = QStringLiteral("StudioRadialSlots");
const QString mainId = QStringLiteral("main");
const QString recentPrefix = QStringLiteral("radial:recent:");
/// A place of the main ring left free; an empty text there means its default, as saved by earlier versions
const QString freePlace = QStringLiteral("radial:none");
constexpr int mainPlaces = 9;
constexpr int ownPlaces = 8;

/// The main ring clockwise from the top, then the selection's commands over it
QStringList mainDefaults()
{
    return {KisStudioRings::colorHere(),
            QStringLiteral("action:edit_redo"),
            recentPrefix + QStringLiteral("1"),
            recentPrefix + QStringLiteral("2"),
            recentPrefix + QStringLiteral("3"),
            recentPrefix + QStringLiteral("4"),
            recentPrefix + QStringLiteral("5"),
            QStringLiteral("slot:erase"),
            QStringLiteral("action:edit_undo"),
            QStringLiteral("action:invert_selection"),
            QStringLiteral("action:deselect"),
            QStringLiteral("action:clear")};
}

} // namespace

struct KisStudioRings::Private
{
    KisMainWindow *mainWindow {nullptr};
    QPointer<KisStudioRing> ring;
    QHash<QString, QPointer<QAction>> actions;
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
    makeAction(mainId);
    syncActions();
    // made, renamed, refilled or removed, or any of it taken back
    connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, this, [this](const QString &id) {
        if (id == QLatin1String("StudioRingsState")) syncActions();
    });
}

void KisStudioRings::syncActions()
{
    const QStringList ids = KisConfig(true).readEntry<QStringList>(ringsKey, QStringList());
    Q_FOREACH (const QString &id, d->actions.keys()) {
        if (ids.contains(id) || id == mainId) continue;
        if (QAction *action = d->actions.take(id)) {
            d->mainWindow->actionCollection()->takeAction(action);
            action->deleteLater();
        }
    }
    Q_FOREACH (const QString &id, ids) {
        if (QAction *action = d->actions.value(id)) action->setText(name(id));
        else makeAction(id);
    }
}

QString KisStudioRings::state()
{
    QJsonArray rings;
    KisConfig cfg(true);
    Q_FOREACH (const QString &id, cfg.readEntry<QStringList>(ringsKey, QStringList())) {
        QJsonObject ring;
        ring.insert(QStringLiteral("id"), id);
        ring.insert(QStringLiteral("name"), cfg.readEntry<QString>(nameKey(id), QString()));
        ring.insert(QStringLiteral("items"), QJsonArray::fromStringList(cfg.readEntry<QStringList>(itemsKey(id), QStringList())));
        rings << ring;
    }
    return QString::fromUtf8(QJsonDocument(rings).toJson(QJsonDocument::Compact));
}

void KisStudioRings::setState(const QString &state)
{
    KisConfig cfg(false);
    QStringList ids;
    Q_FOREACH (const QJsonValue &value, QJsonDocument::fromJson(state.toUtf8()).array()) {
        const QJsonObject ring = value.toObject();
        const QString id = ring.value(QStringLiteral("id")).toString();
        if (id.isEmpty()) continue;
        ids << id;
        cfg.writeEntry(nameKey(id), ring.value(QStringLiteral("name")).toString());
        QStringList items;
        Q_FOREACH (const QJsonValue &item, ring.value(QStringLiteral("items")).toArray()) items << item.toString();
        cfg.writeEntry(itemsKey(id), items);
    }
    KConfigGroup group = KSharedConfig::openConfig()->group(QString());
    Q_FOREACH (const QString &old, cfg.readEntry<QStringList>(ringsKey, QStringList())) {
        if (ids.contains(old)) continue;
        group.deleteEntry(itemsKey(old));
        group.deleteEntry(nameKey(old));
    }
    cfg.writeEntry(ringsKey, ids);
}

namespace
{
/// The rings as saved, to change one and write them back
QJsonArray savedRings()
{
    return QJsonDocument::fromJson(KisStudioRings::state().toUtf8()).array();
}

int ringIndex(const QJsonArray &rings, const QString &id)
{
    for (int i = 0; i < rings.size(); i++) {
        if (rings[i].toObject().value(QStringLiteral("id")).toString() == id) return i;
    }
    return -1;
}

/// One step of the undo history
void writeRings(const QJsonArray &rings)
{
    KisSettingsRegistry::instance()->setValue(QStringLiteral("StudioRingsState"), QString::fromUtf8(QJsonDocument(rings).toJson(QJsonDocument::Compact)));
}
} // namespace

KisStudioRings::~KisStudioRings() = default;

QAction *KisStudioRings::makeAction(const QString &id)
{
    auto *action = new QAction(KisIconUtils::loadIcon(QStringLiteral("studio_ring")), name(id), d->mainWindow);
    action->setObjectName(actionName(id));
    action->setShortcutContext(Qt::WindowShortcut);
    // Open once per key press, not on auto-repeat
    action->setAutoRepeat(false);
    KisStudioShortcuts::restore(action);
    d->mainWindow->actionCollection()->addAction(action->objectName(), action);
    connect(action, &QAction::triggered, this, [this, id]() { open(id); });
    action->installEventFilter(this);
    d->actions.insert(id, action);
    return action;
}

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
        auto *action = qobject_cast<QAction *>(watched);
        const QString id = action ? d->actions.key(action) : QString();
        if (!id.isEmpty() && action->isEnabled()) {
            const QKeySequence key = static_cast<QShortcutEvent *>(event)->key();
            openRing(id, key.isEmpty() ? 0 : key[0] & ~int(Qt::KeyboardModifierMask));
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
    if (type == QEvent::TabletPress) {
        d->penPress = button;
        d->penPressed.start();
    }
    show(rightClickRing(), global, here(global));
    d->ring->hold(0, type == QEvent::TabletPress);
    d->ring->buttonReleased = [this](bool pen) {
        if (!pen) d->eatRelease = Qt::NoButton;
    };
    return true;
}

void KisStudioRings::rightTap(const QPoint &global)
{
    show(rightClickRing(), global, here(global));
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

void KisStudioRings::show(const QString &id, const QPoint &global, const KisStudioRing::Here &here)
{
    if (d->ring) d->ring->close();
    KisViewManager *view = d->mainWindow->viewManager();
    KisCanvas2 *canvas = view ? view->canvasBase() : nullptr;
    d->ring = new KisStudioRing(this, d->mainWindow, id);
    d->ring->openAt(global, here, canvas ? canvas->canvasWidget() : nullptr);
}

void KisStudioRings::reopen(const QString &id, const QPoint &global, const KisStudioRing::Here &here)
{
    // once Find, which gave the item, is gone
    QTimer::singleShot(0, this, [this, id, global, here]() { show(id, global, here); });
}

QString KisStudioRings::mainRing() { return mainId; }
QString KisStudioRings::rightClickKey() { return QStringLiteral("StudioRightClickRing"); }
QString KisStudioRings::colorHere() { return QStringLiteral("radial:color"); }

bool KisStudioRings::isSetting(const QString &id)
{
    return id == QLatin1String("StudioRingsState") || id == mainKey || id == rightClickKey();
}

int KisStudioRings::recentBrush(const QString &key)
{
    return key.startsWith(recentPrefix) ? qMax(0, key.mid(recentPrefix.size()).toInt() - 1) : -1;
}

QString KisStudioRings::defaultItem(const QString &id, int index)
{
    return id == mainId ? mainDefaults().value(index) : QString();
}

QString KisStudioRings::titleOf(const QString &key) const
{
    if (key == colorHere()) return i18nc("@info the ring's color slot: the color under the pointer", "Color here");
    const int recent = recentBrush(key);
    if (recent >= 0) return i18nc("@info a brush used lately, 1 the last", "Recent brush %1", recent + 1);
    KisStudioFind::Item item;
    return KisStudioItems::find(d->mainWindow, key, &item) ? item.title : key.section(QLatin1Char(':'), 1);
}

QAction *KisStudioRings::action(const QString &id) const
{
    return d->actions.value(id);
}

int KisStudioRings::places(const QString &id) const
{
    return id == mainId ? mainPlaces : ownPlaces;
}

QString KisStudioRings::rightClickRing() const
{
    const QString id = KisSettingsRegistry::instance()->value(rightClickKey()).toString();
    // one removed since leaves the button to the main ring
    return d->actions.contains(id) ? id : mainId;
}

void KisStudioRings::setRightClickRing(const QString &id)
{
    KisSettingsRegistry::instance()->setValue(rightClickKey(), id == mainId ? QString() : id);
}

QAction *KisStudioRings::createRing()
{
    QJsonArray rings = savedRings();
    int number = 1;
    while (ringIndex(rings, QString::number(number)) >= 0) number++;
    const QString id = QString::number(number);
    // a new ring has no key, whatever a ring of this number had before
    KConfigGroup shortcuts(KSharedConfig::openConfig(KisProfile::configFile(QStringLiteral("kritashortcutsrc"))), QStringLiteral("Shortcuts"));
    shortcuts.deleteEntry(actionName(id));
    if (KisSettingsRegistry::instance()->value(rightClickKey()).toString() == id) setRightClickRing(mainId);
    QJsonObject ring;
    ring.insert(QStringLiteral("id"), id);
    ring.insert(QStringLiteral("name"), i18nc("a ring of commands, numbered", "Ring %1", number));
    ring.insert(QStringLiteral("items"), QJsonArray());
    rings << ring;
    writeRings(rings);
    // made by valueChanged, unless the registry wrote nothing
    return d->actions.contains(id) ? d->actions.value(id).data() : makeAction(id);
}

QStringList KisStudioRings::items(const QString &id) const
{
    if (id != mainId) {
        QStringList items = KisConfig(true).readEntry<QStringList>(itemsKey(id), QStringList()).mid(0, ownPlaces);
        while (items.size() < ownPlaces) items << QString();
        return items;
    }
    QStringList items = mainDefaults();
    const QStringList saved = KSharedConfig::openConfig()->group(QString()).readEntry(mainKey, QStringList());
    for (int i = 0; i < qMin(saved.size(), items.size()); i++) {
        if (!saved[i].isEmpty()) items[i] = saved[i] == freePlace ? QString() : saved[i];
    }
    return items;
}

void KisStudioRings::setItems(const QString &id, const QStringList &items)
{
    QStringList kept = items;
    if (id == mainId) {
        kept.replaceInStrings(QRegularExpression(QStringLiteral("^$")), freePlace);
        KisSettingsRegistry::writeItems(mainKey, kept);
        return;
    }
    // places in between stay where they are; those free at the end needn't be kept
    while (!kept.isEmpty() && kept.last().isEmpty()) kept.removeLast();
    QJsonArray rings = savedRings();
    const int at = ringIndex(rings, id);
    if (at < 0) return;
    QJsonObject ring = rings[at].toObject();
    ring.insert(QStringLiteral("items"), QJsonArray::fromStringList(kept.mid(0, ownPlaces)));
    rings[at] = ring;
    writeRings(rings);
}

void KisStudioRings::put(const QString &id, int index, const QString &key)
{
    QStringList ring = items(id);
    if (index < 0 || index >= ring.size()) return;
    const int already = key.isEmpty() ? -1 : ring.indexOf(key);
    if (already >= 0) ring.swapItemsAt(index, already);
    else ring[index] = key;
    setItems(id, ring);
}

QString KisStudioRings::name(const QString &id) const
{
    if (id == mainId) return i18nc("@title the ring of items the right button opens at first", "Main ring");
    return KisConfig(true).readEntry<QString>(nameKey(id), i18nc("a ring of commands, numbered", "Ring %1", id));
}

void KisStudioRings::rename(const QString &id, const QString &name)
{
    QJsonArray rings = savedRings();
    const int at = ringIndex(rings, id);
    if (at < 0) return;
    QJsonObject ring = rings[at].toObject();
    ring.insert(QStringLiteral("name"), name);
    rings[at] = ring;
    writeRings(rings);
}

void KisStudioRings::remove(const QString &id)
{
    // its key is kept, so taking the removal back brings the key too; a new ring of this number drops it
    QJsonArray rings = savedRings();
    const int at = ringIndex(rings, id);
    if (at < 0) return;
    rings.removeAt(at);
    writeRings(rings);
}

void KisStudioRings::open(const QString &id)
{
    openRing(id, 0);
}

void KisStudioRings::openRing(const QString &id, int heldKey)
{
    if (d->ring && d->ring->isVisible() && d->ring->id() == id) {
        d->ring->close();
        return;
    }
    const QPoint global = QCursor::pos();
    show(id, global, here(global));
    if (heldKey) d->ring->hold(heldKey, false);
}
