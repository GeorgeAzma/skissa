/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioKeySets.h"

#include <QAction>
#include <QApplication>
#include <QHash>
#include <QMap>
#include <QPointer>
#include <QTimer>

#include <KConfigGroup>
#include <KSharedConfig>
#include <kactioncollection.h>
#include <klocalizedstring.h>

#include <KisProfile.h>
#include <kis_action_registry.h>

#include "KisClipStudioKeys.h"
#include "KisMainWindow.h"
#include "KisPart.h"
#include "KisSettingsRegistry.h"
#include "KisStudioItemCard.h"
#include "input/kis_abstract_input_action.h"
#include "input/kis_input_profile.h"
#include "input/kis_input_profile_manager.h"
#include "input/kis_rotate_canvas_action.h"
#include "input/kis_shortcut_configuration.h"

namespace
{

using Keys = QMap<QString, QString>;

struct KeySet {
    QString id;
    QString title;
    /// Commands and the keys that program has them on, only where Skissa's differ
    QVector<QPair<QString, QString>> keys;
    /// Held for the brush size instead of Shift
    QList<Qt::Key> sizeKeys;
    /// Held for a straight line instead of V, to pick a layer instead of R, and to turn the canvas
    Qt::Key straight {Qt::Key_unknown};
    Qt::Key pickLayer {Qt::Key_unknown};
    Qt::Key rotate {Qt::Key_unknown};
};

const QVector<KeySet> &sets()
{
    static const KisClipStudioKeys clipStudio = KisClipStudioKeys::read();
    static const QVector<KeySet> all = {
        {QStringLiteral("clipstudio"), QStringLiteral("Clip Studio"), clipStudio.commands,
         {Qt::Key_Control, Qt::Key_Alt}, Qt::Key_Shift, clipStudio.pickLayer, clipStudio.rotate},
        {QStringLiteral("photoshop"), QStringLiteral("Photoshop"),
         {
             {QStringLiteral("KritaShape/KisToolBrush"), QStringLiteral("B")},
             {QStringLiteral("KritaTransform/KisToolMove"), QStringLiteral("V")},
             {QStringLiteral("KisToolSelectRectangular"), QStringLiteral("M")},
             {QStringLiteral("KisToolSelectOutline"), QStringLiteral("L")},
             {QStringLiteral("KisToolSelectContiguous"), QStringLiteral("W")},
             {QStringLiteral("KisToolCrop"), QStringLiteral("C")},
             {QStringLiteral("KritaSelected/KisToolColorSampler"), QStringLiteral("I")},
             {QStringLiteral("KritaFill/KisToolGradient"), QStringLiteral("G")},
             {QStringLiteral("KritaFill/KisToolFill"), QStringLiteral("Shift+G")},
             {QStringLiteral("SvgTextTool"), QStringLiteral("T")},
             {QStringLiteral("KritaShape/KisToolRectangle"), QStringLiteral("U")},
             {QStringLiteral("PanTool"), QStringLiteral("H")},
             {QStringLiteral("ZoomTool"), QStringLiteral("Z")},
             {QStringLiteral("reset_fg_bg"), QStringLiteral("D")},
             {QStringLiteral("add_new_paint_layer"), QStringLiteral("Ctrl+Shift+N")},
             {QStringLiteral("move_layer_up"), QStringLiteral("Ctrl+]")},
             {QStringLiteral("move_layer_down"), QStringLiteral("Ctrl+[")},
             {QStringLiteral("create_quick_clipping_group"), QStringLiteral("Ctrl+Alt+G")},
             {QStringLiteral("fill_selection_foreground_color"), QStringLiteral("Alt+Backspace")},
             {QStringLiteral("fill_selection_background_color"), QStringLiteral("Ctrl+Backspace")},
             {QStringLiteral("toggle_display_selection"), QStringLiteral("Ctrl+H")},
             {QStringLiteral("imagesize"), QStringLiteral("Ctrl+Alt+I")},
             {QStringLiteral("canvassize"), QStringLiteral("Ctrl+Alt+C")},
             {QStringLiteral("view_zoom_in"), QStringLiteral("Ctrl++")},
             {QStringLiteral("view_zoom_out"), QStringLiteral("Ctrl+-")},
             {QStringLiteral("studio_fit_view"), QStringLiteral("Ctrl+0")},
             {QStringLiteral("zoom_to_100pct"), QStringLiteral("Ctrl+1")},
         },
         {}},
        {QStringLiteral("sai"), QStringLiteral("SAI"),
         {
             {QStringLiteral("KritaShape/KisToolBrush"), QStringLiteral("B; N")},
             {QStringLiteral("studio_slot_blend"), QStringLiteral("C")},
             {QStringLiteral("mirror_canvas"), QStringLiteral("H")},
             {QStringLiteral("clear"), QStringLiteral("D")},
             {QStringLiteral("studio_fit_view"), QStringLiteral("Home")},
             {QStringLiteral("rotate_canvas_left"), QStringLiteral("Del")},
             {QStringLiteral("rotate_canvas_right"), QStringLiteral("End")},
             {QStringLiteral("view_zoom_in"), QStringLiteral("PgUp")},
             {QStringLiteral("view_zoom_out"), QStringLiteral("PgDown")},
         },
         {Qt::Key_Control, Qt::Key_Alt}},
    };
    return all;
}

const KeySet *setOf(const QString &id)
{
    for (const KeySet &set : sets()) {
        if (set.id == id) return &set;
    }
    return nullptr;
}

/// The brushes' own keys share a name and are kept elsewhere (KisStudioBrushKeys)
const QString brushKey = QStringLiteral("studio_brush_key");
const QString noKeys = QStringLiteral("none");
/// In a set's changes: the key the command has by itself
const QString byItself = QStringLiteral("default");

KSharedConfigPtr config()
{
    return KSharedConfig::openConfig(KisProfile::configFile(QStringLiteral("kritashortcutsrc")));
}

KConfigGroup group(const QString &name)
{
    return KConfigGroup(config(), name);
}

/// Which set the keys in use were made with, and the profile of held keys to go back to
KConfigGroup state() { return group(QStringLiteral("Key set")); }
const QString inUse = QStringLiteral("Shortcuts");
const QString own = QStringLiteral("Own shortcuts");
const QString given = QStringLiteral("Key set shortcuts");
QString changesIn(const QString &set) { return QStringLiteral("Changes in ") + set; }

Keys read(const QString &name)
{
    return group(name).entryMap();
}

void write(const QString &name, const Keys &keys)
{
    group(name).deleteGroup();
    KConfigGroup into = group(name);
    for (auto it = keys.constBegin(); it != keys.constEnd(); ++it) into.writeEntry(it.key(), it.value());
}

QString textOf(const QList<QKeySequence> &keys)
{
    return keys.isEmpty() ? noKeys : QKeySequence::listToString(keys, QKeySequence::PortableText);
}

QList<QKeySequence> keysOf(const QString &text)
{
    return text == noKeys ? QList<QKeySequence>() : QKeySequence::listFromString(text, QKeySequence::PortableText);
}

QList<KisMainWindow *> windows()
{
    QList<KisMainWindow *> all;
    for (const QPointer<KisMainWindow> &window : KisPart::instance()->mainWindows()) {
        if (window) all << window;
    }
    return all;
}

/// Every command's keys as they are now, and what giving some of them a key changes
class Commands
{
public:
    explicit Commands(KisMainWindow *window)
    {
        Q_FOREACH (QAction *action, KisStudioShortcuts::allActions(window)) {
            const QString id = action->objectName();
            if (id.isEmpty() || id == brushKey || m_commands.contains(id)) continue;
            Command command;
            command.keys = action->shortcuts();
            command.tools = KisStudioShortcuts::toolsOf(action);
            const QVariant byDefault = action->property("defaultShortcuts");
            command.knowsDefault = KisActionRegistry::instance()->hasAction(id) || byDefault.isValid();
            command.byDefault = byDefault.value<QList<QKeySequence>>();
            m_commands.insert(id, command);
        }
    }

    bool has(const QString &id) const { return m_commands.contains(id); }
    QList<QKeySequence> keys(const QString &id) const { return m_commands.value(id).keys; }
    QList<QKeySequence> byDefault(const QString &id) const { return m_commands.value(id).byDefault; }
    bool knowsDefault(const QString &id) const { return m_commands.value(id).knowsDefault; }

    /// Gives \p id these \p keys, taken from the commands that have them in the same place
    void give(const QString &id, const QList<QKeySequence> &keys)
    {
        Command &to = m_commands[id];
        for (auto it = m_commands.begin(); it != m_commands.end(); ++it) {
            if (it.key() == id || !KisStudioShortcuts::shareContext(to.tools, it->tools)) continue;
            Q_FOREACH (const QKeySequence &key, keys) {
                if (it->keys.removeAll(key)) m_changed << it.key();
            }
        }
        to.keys = keys;
        m_changed << id;
    }

    const QSet<QString> &changed() const { return m_changed; }

private:
    struct Command {
        QList<QKeySequence> keys;
        QList<QKeySequence> byDefault;
        QStringList tools;
        bool knowsDefault {false};
    };
    QHash<QString, Command> m_commands;
    QSet<QString> m_changed;
};

/// Puts the saved keys on every window's commands
void show()
{
    KisActionRegistry *registry = KisActionRegistry::instance();
    registry->loadCustomShortcuts();
    const Keys saved = read(inUse);
    Q_FOREACH (KisMainWindow *window, windows()) {
        Q_FOREACH (QAction *action, KisStudioShortcuts::allActions(window)) {
            const QString id = action->objectName();
            if (id.isEmpty() || id == brushKey) continue;
            if (saved.contains(id)) {
                action->setShortcuts(keysOf(saved.value(id)));
            } else if (registry->hasAction(id)) {
                registry->updateShortcut(id, action);
            } else {
                const QVariant byDefault = action->property("defaultShortcuts");
                if (byDefault.isValid()) action->setShortcuts(byDefault.value<QList<QKeySequence>>());
            }
        }
    }
}

QString profileName(const KeySet &set)
{
    return QStringLiteral("Skissa ") + set.title;
}

/// The keys held on the canvas while \p set is on: the artist's own with Alt picking a color, in a profile of its own
void holdKeysOf(const KeySet &set)
{
    KisInputProfileManager *manager = KisInputProfileManager::instance();
    KisInputProfile *current = manager->currentProfile();
    if (!current) return;
    const QString name = profileName(set);
    if (current->name() == name) return;
    state().writeEntry("Profile", current->name());
    KisInputProfile *profile = manager->profile(name);
    if (!profile) {
        manager->duplicateProfile(current->name(), name);
        profile = manager->profile(name);
        if (!profile) return;
        Q_FOREACH (KisShortcutConfiguration *held, profile->allShortcuts()) {
            if (!held->action() || KisStudioKeySets::adaptHeld(set.id, held->action()->id(), held)) continue;
            profile->removeShortcut(held);
            delete held;
        }
        Q_FOREACH (KisAbstractInputAction *action, manager->actions()) {
            Q_FOREACH (const KisShortcutConfiguration &held, KisStudioKeySets::heldBesides(set.id, action->id())) {
                auto *added = new KisShortcutConfiguration(held);
                added->setAction(action);
                profile->addShortcut(added);
            }
        }
    }
    manager->setCurrentProfile(profile);
    manager->saveProfiles();
}

void holdOwnKeys()
{
    KisInputProfileManager *manager = KisInputProfileManager::instance();
    KisInputProfile *before = manager->profile(state().readEntry("Profile", QString()));
    state().deleteEntry("Profile");
    if (!before) return;
    manager->setCurrentProfile(before);
    manager->saveProfiles();
}

void takeOff(const QString &id)
{
    write(changesIn(id), KisStudioKeySets::changes(id));
    write(inUse, read(own));
    group(own).deleteGroup();
    group(given).deleteGroup();
    state().deleteEntry("On");
    show();
    holdOwnKeys();
}

void putOn(const KeySet &set, KisMainWindow *window)
{
    Commands commands(window);
    const Commands before = commands;
    const QList<QKeySequence> find = commands.keys(QStringLiteral("find_anything"));
    for (const auto &each : set.keys) {
        if (!commands.has(each.first)) continue;
        // its own keys that no one else takes stay, the mouse's too
        QList<QKeySequence> keys = keysOf(each.second);
        Q_FOREACH (const QKeySequence &key, find) keys.removeAll(key);
        Q_FOREACH (const QKeySequence &key, commands.keys(each.first)) {
            if (!keys.contains(key)) keys << key;
        }
        commands.give(each.first, keys);
    }

    Keys mine = read(inUse);
    Keys now = mine;
    auto store = [&]() {
        Q_FOREACH (const QString &id, commands.changed()) {
            now.insert(id, textOf(commands.keys(id)));
            // nothing else says what its keys were
            if (!before.knowsDefault(id) && !mine.contains(id)) mine.insert(id, textOf(before.keys(id)));
        }
    };
    store();
    write(given, now);

    const Keys changes = read(changesIn(set.id));
    for (auto it = changes.constBegin(); it != changes.constEnd(); ++it) {
        if (commands.has(it.key())) commands.give(it.key(), it.value() == byItself ? commands.byDefault(it.key()) : keysOf(it.value()));
    }
    store();
    write(own, mine);
    write(inUse, now);
    state().writeEntry("On", set.id);
    show();
    holdKeysOf(set);
}

/// Makes the keys in use those of the set chosen
void sync()
{
    const QList<KisMainWindow *> all = windows();
    const QString wanted = KisStudioKeySets::active();
    const QString is = state().readEntry("On", QString());
    if (all.isEmpty() || wanted == is) return;
    if (!is.isEmpty()) takeOff(is);
    if (const KeySet *set = setOf(wanted)) putOn(*set, all.first());
    config()->sync();
}

/// One of Krita's shortcut schemes chosen before there were sets, which replaced every key
void adoptScheme()
{
    static const QHash<QString, QString> schemes = {
        {QStringLiteral("clip_studio_paint_compatible"), QStringLiteral("clipstudio")},
        {QStringLiteral("photoshop_compatible"), QStringLiteral("photoshop")},
        {QStringLiteral("paint_tool_sai_compatible"), QStringLiteral("sai")},
    };
    KConfigGroup chosen = KSharedConfig::openConfig()->group("Shortcut Schemes");
    const QString set = schemes.value(chosen.readEntry("Current Scheme", QString()));
    if (set.isEmpty()) return;
    chosen.writeEntry("Current Scheme", "Default");
    KisActionRegistry::instance()->loadShortcutScheme(QStringLiteral("Default"));
    show();
    KisInputProfileManager *manager = KisInputProfileManager::instance();
    if (KisInputProfile *profile = manager->profile(QStringLiteral("Krita Default"))) manager->setCurrentProfile(profile);
    KisStudioKeySets::setActive(set);
}

} // namespace

QStringList KisStudioKeySets::ids()
{
    QStringList all;
    for (const KeySet &set : sets()) all << set.id;
    return all;
}

QString KisStudioKeySets::title(const QString &id)
{
    const KeySet *set = setOf(id);
    return set ? set->title : QStringLiteral("Skissa");
}

QString KisStudioKeySets::settingKey()
{
    return QStringLiteral("StudioKeySet");
}

QString KisStudioKeySets::active()
{
    const QString id = KisSettingsRegistry::instance()->value(settingKey()).toString();
    return setOf(id) ? id : QString();
}

void KisStudioKeySets::setActive(const QString &id)
{
    KisSettingsRegistry::instance()->setValue(settingKey(), id);
}

bool KisStudioKeySets::gives(const QString &command, QList<QKeySequence> *keys)
{
    if (state().readEntry("On", QString()).isEmpty()) return false;
    const KConfigGroup set = group(given);
    if (!set.hasKey(command)) return false;
    const QString text = set.readEntry(command, QString());
    // an own change the set left alone is no part of it
    if (group(own).readEntry(command, QString()) == text) return false;
    *keys = keysOf(text);
    return true;
}

bool KisStudioKeySets::takes(const QKeySequence &key)
{
    const KeySet *set = setOf(active());
    if (!set) return false;
    for (const auto &given : set->keys) {
        if (keysOf(given.second).contains(key)) return true;
    }
    return false;
}

QMap<QString, QString> KisStudioKeySets::ownKeys()
{
    return read(state().readEntry("On", QString()).isEmpty() ? inUse : own);
}

QMap<QString, QString> KisStudioKeySets::changes(const QString &id)
{
    if (state().readEntry("On", QString()) != id) return read(changesIn(id));
    const Keys now = read(inUse);
    const Keys fromSet = read(given);
    Keys changed;
    Q_FOREACH (const QString &command, now.keys() + fromSet.keys()) {
        const QString is = now.value(command, byItself);
        if (is != fromSet.value(command, byItself)) changed.insert(command, is);
    }
    return changed;
}

void KisStudioKeySets::replace(const QMap<QString, QString> &ownKeys, const QHash<QString, QMap<QString, QString>> &changes)
{
    for (const KeySet &set : sets()) write(changesIn(set.id), changes.value(set.id));
    group(own).deleteGroup();
    group(given).deleteGroup();
    state().deleteEntry("On");
    write(inUse, ownKeys);
    show();
    sync();
}

QString KisStudioKeySets::ofProfile(const QString &profile)
{
    for (const KeySet &set : sets()) {
        if (profileName(set) == profile) return set.id;
    }
    return QString();
}

bool KisStudioKeySets::adaptHeld(const QString &id, const QString &action, KisShortcutConfiguration *held)
{
    const KeySet *set = setOf(id);
    if (!set) return true;
    const QList<Qt::Key> keys = held->keys();
    if (action == QLatin1String("Alternate Invocation") && keys == QList<Qt::Key>{Qt::Key_Control}) {
        held->setKeys({Qt::Key_Alt});
        return true;
    }
    if (action == QLatin1String("Change Primary Setting") && keys == QList<Qt::Key>{Qt::Key_Shift} && !set->sizeKeys.isEmpty()) {
        held->setKeys(set->sizeKeys);
        return true;
    }
    // the size's keys are its alone (Ctrl+Alt picks a color from the layer without the set)
    if (!set->sizeKeys.isEmpty() && action != QLatin1String("Change Primary Setting") && held->buttons() == Qt::LeftButton
        && QSet<Qt::Key>(keys.begin(), keys.end()) == QSet<Qt::Key>(set->sizeKeys.begin(), set->sizeKeys.end())) {
        return false;
    }
    if (action == QLatin1String("Temporary Straight Ruler") && keys == QList<Qt::Key>{Qt::Key_V} && set->straight != Qt::Key_unknown) {
        held->setKeys({set->straight});
        return true;
    }
    if (action == QLatin1String("Select Layer") && keys.contains(Qt::Key_R) && set->pickLayer != Qt::Key_unknown) {
        QList<Qt::Key> moved = keys;
        moved.replace(moved.indexOf(Qt::Key_R), set->pickLayer);
        held->setKeys(moved);
        return true;
    }
    if (keys.size() != 1) return true;
    // a key that picks a tool in the set can't be held for something else
    for (const auto &given : set->keys) {
        if (keysOf(given.second).contains(QKeySequence(keys.first()))) return false;
    }
    return true;
}

QList<KisShortcutConfiguration> KisStudioKeySets::heldBesides(const QString &id, const QString &action)
{
    const KeySet *set = setOf(id);
    if (!set || set->rotate == Qt::Key_unknown || action != QLatin1String("Rotate Canvas")) return {};
    KisShortcutConfiguration turn;
    turn.setType(KisShortcutConfiguration::MouseButtonType);
    turn.setMode(KisRotateCanvasAction::RotateModeShortcut);
    turn.setKeys({set->rotate});
    turn.setButtons(Qt::LeftButton);
    return {turn};
}

void KisStudioKeySets::install(KisMainWindow *mainWindow)
{
    static bool once = false;
    if (!once) {
        once = true;
        QObject::connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, qApp, [](const QString &key) {
            if (key == settingKey()) sync();
        });
        // once the window has all its commands
        QTimer::singleShot(0, qApp, []() {
            adoptScheme();
            sync();
        });
    }
    for (const KeySet &set : sets()) {
        auto *action = new QAction(i18nc("@action a switch: the shortcuts another program has, %1 is its name", "%1 keys", set.title), mainWindow);
        action->setObjectName(QStringLiteral("studio_keys_") + set.id);
        action->setCheckable(true);
        action->setChecked(active() == set.id);
        KisStudioShortcuts::restore(action);
        mainWindow->actionCollection()->addAction(action->objectName(), action);
        QObject::connect(action, &QAction::triggered, mainWindow, [id = set.id](bool on) { setActive(on ? id : QString()); });
        QObject::connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, action, [action, id = set.id](const QString &key) {
            if (key == settingKey()) action->setChecked(active() == id);
        });
    }
}
