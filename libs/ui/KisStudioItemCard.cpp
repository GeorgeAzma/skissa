/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioItemCard.h"
#include <kis_config.h>

#include <QSet>
#include <KoToolRegistry.h>
#include <KisProfile.h>
#include "KisStudioGlass.h"

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QDrag>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QToolButton>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QScreen>
#include <QStyle>
#include <QStyleOption>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>

#include <KSharedConfig>
#include <kactioncollection.h>
#include <kconfiggroup.h>
#include <kis_action_registry.h>
#include <klocalizedstring.h>
#include <kxmlguiclient.h>

#include "KisStudioFind.h"
#include <kxmlguifactory.h>

#include "KisMainWindow.h"
#include "KisPart.h"
#include "KisStudioMotion.h"
#include "widgets/KisPopupCloser.h"
#include <KisModernStyle.h>

namespace {

constexpr int glassShadowMargin = 14;


/// Shows the shortcut as a key cap; clicking it records a new one
class KeyCap : public QAbstractButton
{
public:
    explicit KeyCap(QWidget *parent) : QAbstractButton(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
    }

    void setRecording(bool recording)
    {
        m_recording = recording;
        updateGeometry();
        update();
    }

    QSize sizeHint() const override
    {
        const QString shown = m_recording ? QStringLiteral("Ctrl ⇧ W") : !text().isEmpty() ? text() : !offer.isEmpty() ? offer : QStringLiteral("+");
        return QSize(qMax(36, fontMetrics().horizontalAdvance(shown) + 22), 30);
    }

    std::function<void()> cleared;
    /// A free key shown while there is none, taken by a click
    QString offer;

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::RightButton) {
            event->accept();
            if (cleared && !text().isEmpty()) cleared();
            return;
        }
        QAbstractButton::mousePressEvent(event);
    }

    // a finger held on it
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->accept();
        if (cleared && !text().isEmpty()) cleared();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        using KeyCap = KisModernStyle::KeyCap;
        const bool offered = !m_recording && text().isEmpty() && !offer.isEmpty();
        const KeyCap state = m_recording ? KeyCap::Recording
            : offered                    ? KeyCap::Offered
            : text().isEmpty()           ? KeyCap::Add
            : underMouse()               ? KeyCap::Pointed
                                         : KeyCap::Shown;
        KisModernStyle::drawKeyCap(&painter, QRectF(rect()).adjusted(1, 1, -1, -2), font(), offered ? offer : text(), palette(), state);
    }

private:
    bool m_recording {false};
};

/// A variant tile: click picks it, dragging takes it out as an item, right click hides it
class ChoiceTile : public QAbstractButton
{
public:
    ChoiceTile(const KisStudioItemCard::Choice &choice, QWidget *parent)
        : QAbstractButton(parent), m_choice(choice)
    {
        setFixedSize(40, 40);
        setToolTip(choice.title);
        setFocusPolicy(Qt::NoFocus);
        setAttribute(Qt::WA_Hover);
    }

    std::function<void()> dragged;
    std::function<void()> dropped;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QPalette &pal = palette();
        if (m_choice.current || underMouse()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(m_choice.current ? KisModernStyle::selectedRow(pal)
                                              : KisModernStyle::mix(pal.color(QPalette::Window), pal.color(QPalette::ButtonText), 0.1));
            painter.drawPath(KisModernStyle::squircle(QRectF(rect()).adjusted(1, 1, -1, -1), KisModernStyle::tileRadius));
        }
        m_choice.icon.paint(&painter, QRect(9, 9, 22, 22));
        if (m_choice.action && !m_choice.action->shortcut().isEmpty()) {
            KisStudioShortcuts::paintBadge(painter, rect(), KisStudioShortcuts::cornerBadgeText(m_choice.action->shortcut()), pal);
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        m_pressPos = event->pos();
        QAbstractButton::mousePressEvent(event);
    }

    // a right click, or a finger held on it
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->accept();
        if (m_choice.hide) m_choice.hide();
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if ((event->buttons() & Qt::LeftButton) && !m_choice.key.isEmpty()
            && (event->pos() - m_pressPos).manhattanLength() > KisModernStyle::dragDistance(event)) {
            setDown(false);
            // taking a variant out of its slot rebuilds the card, this tile with it: the drag can't be the tile's
            auto *drag = new QDrag(qApp);
            auto *mime = new QMimeData();
            mime->setData(KisStudioShortcuts::itemMimeType(), m_choice.key.toUtf8());
            drag->setMimeData(mime);
            drag->setPixmap(m_choice.icon.pixmap(32, 32));
            const std::function<void()> done = dropped;
            if (dragged) dragged();
            drag->exec(Qt::CopyAction);
            drag->deleteLater();
            if (done) done();
            return;
        }
        QAbstractButton::mouseMoveEvent(event);
    }

private:
    KisStudioItemCard::Choice m_choice;
    QPoint m_pressPos;
};

/**
 * Edits shortcuts directly in menus: clicking an entry's key cap (or the "+"
 * of an entry without a shortcut) records the next key press, and the menu
 * stays open.
 */
class MenuShortcutEditor : public QObject
{
public:
    using QObject::QObject;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        // an app-wide filter: the event's type before anything else
        const QEvent::Type type = event->type();
        if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonRelease && type != QEvent::ShortcutOverride
            && type != QEvent::KeyPress && type != QEvent::Hide) {
            return false;
        }
        QMenu *menu = qobject_cast<QMenu *>(watched);
        if (!menu) {
            return false;
        }
        switch (type) {
        case QEvent::MouseButtonPress: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            QAction *entry = menu->actionAt(mouse->pos());
            QAction *target = KisModernStyle::shortcutTarget(entry);
            stop(menu);
            if (mouse->button() != Qt::LeftButton || !target || !entry->isEnabled()) {
                return false;
            }
            const QString shortcut = KisModernStyle::keyCapText(target->shortcut());
            const QRectF cap = KisModernStyle::keyCapRect(QRectF(menu->actionGeometry(entry)).adjusted(0, 0, -10, 0),
                                                          KisModernStyle::keyCapFont(menu->font()), shortcut,
                                                          shortcut.isEmpty() ? KisModernStyle::KeyCap::Add : KisModernStyle::KeyCap::Pointed);
            if (!cap.adjusted(-4, -4, 4, 4).contains(mouse->pos())) {
                return false;
            }
            menu->setProperty("kisRecordingShortcut", QVariant::fromValue<QObject *>(entry));
            m_swallowRelease = menu;
            menu->update();
            return true;
        }
        case QEvent::MouseButtonRelease:
            if (m_swallowRelease == menu) {
                m_swallowRelease = nullptr;
                return true;
            }
            return false;
        case QEvent::ShortcutOverride:
            if (recording(menu)) {
                event->accept();
                return true;
            }
            return false;
        case QEvent::KeyPress:
            if (recording(menu)) {
                record(menu, static_cast<QKeyEvent *>(event));
                return true;
            }
            return false;
        case QEvent::Hide:
            stop(menu);
            return false;
        default:
            return false;
        }
    }

private:
    static QAction *recording(QMenu *menu)
    {
        return qobject_cast<QAction *>(menu->property("kisRecordingShortcut").value<QObject *>());
    }

    static void stop(QMenu *menu)
    {
        if (recording(menu)) {
            menu->setProperty("kisRecordingShortcut", QVariant());
            menu->update();
        }
    }

    void record(QMenu *menu, QKeyEvent *event)
    {
        QAction *entry = recording(menu);
        QAction *target = KisModernStyle::shortcutTarget(entry);
        QKeySequence sequence;
        const KisStudioShortcuts::KeyPress press = KisStudioShortcuts::recordKey(event, &sequence);
        if (press == KisStudioShortcuts::KeyPress::Modifier) {
            return;
        }
        stop(menu);
        if (!target || press == KisStudioShortcuts::KeyPress::Cancel) {
            return;
        }
        const QString taken = KisStudioShortcuts::assign(KisPart::instance()->currentMainwindow(), target, sequence);
        if (entry != target) {
            // A proxy entry shows its shortcut after a tab in its text
            const QString label = entry->text().section(QLatin1Char('\t'), 0, 0);
            entry->setText(sequence.isEmpty() ? label : label + QLatin1Char('\t') + sequence.toString(QKeySequence::NativeText));
        }
        // A longer key cap can widen the menu; keep it on screen
        QTimer::singleShot(0, menu, [menu]() {
            menu->adjustSize();
            if (QScreen *screen = menu->screen()) {
                const QRect area = screen->availableGeometry();
                QRect geometry = menu->geometry();
                if (geometry.right() > area.right()) geometry.moveRight(area.right());
                if (geometry.left() < area.left()) geometry.moveLeft(area.left());
                menu->move(geometry.topLeft());
            }
        });
        menu->update();
        if (!taken.isEmpty()) {
            const QRect row = menu->actionGeometry(entry);
            QToolTip::showText(menu->mapToGlobal(QPoint(row.right() - 20, row.bottom())), i18nc("@info", "Taken from “%1”", taken), menu);
        }
    }

    QPointer<QMenu> m_swallowRelease;
};

/// The saved shortcuts, read once: opened afresh, the file was parsed again for every button
KConfigGroup savedShortcuts()
{
    static const KSharedConfigPtr config = KSharedConfig::openConfig(KisProfile::configFile(QStringLiteral("kritashortcutsrc")));
    return KConfigGroup(config, QStringLiteral("Shortcuts"));
}

} // namespace

QString KisStudioShortcuts::itemMimeType()
{
    return QStringLiteral("application/x-krita-studio-item");
}

QString KisStudioShortcuts::badgeText(const QKeySequence &sequence)
{
    if (sequence == QKeySequence(Qt::Key_Back)) return i18nc("a shortcut: the mouse's back side button", "Mouse back");
    if (sequence == QKeySequence(Qt::Key_Forward)) return i18nc("a shortcut: the mouse's forward side button", "Mouse forward");
    return KisModernStyle::keyCapText(sequence);
}

QString KisStudioShortcuts::cornerBadgeText(const QKeySequence &sequence)
{
    // a button's corner has room for a key alone: one with Ctrl or Shift covered the icon ("Ctrl R"); its tooltip shows it
    if (sequence.isEmpty() || (sequence[0] & Qt::KeyboardModifierMask)) return QString();
    // they can be turned off: once the keys are learned they are only noise; holding a key still shows them
    if (!KisConfig(true).readEntry("StudioKeyLabels", true)) return QString();
    return badgeText(sequence);
}

void KisStudioShortcuts::paintBadge(QPainter &painter, const QRect &rect, const QString &text, const QPalette &palette, bool quiet)
{
    if (text.isEmpty()) {
        return;
    }
    QFont font = painter.font();
    font.setPointSizeF(qMax(6.0, font.pointSizeF() * 0.62));
    font.setBold(true);
    // a corner of the button whatever the interface font: buttons keep their size
    const qreal most = rect.height() * 0.4;
    const qreal natural = QFontMetricsF(font).height() + 2.5;
    if (natural > most) font.setPointSizeF(qMax(4.0, font.pointSizeF() * (most - 2.5) / (natural - 2.5)));
    const QFontMetricsF metrics(font);
    const qreal height = metrics.height() + 2.5;
    const qreal width = qMax(height, metrics.horizontalAdvance(text) + 6);
    const QRectF cap(rect.right() - width, rect.bottom() - height, width, height);
    if (quiet) {
        painter.setFont(font);
        painter.setPen(KisModernStyle::secondaryInk(palette.color(QPalette::WindowText)));
        painter.drawText(cap, Qt::AlignCenter, text);
        return;
    }
    KisModernStyle::drawKeyCap(&painter, cap, font, text, palette);
}

QList<QAction *> KisStudioShortcuts::allActions(KisMainWindow *mainWindow)
{
    // each once: the collection's actions are the window's too
    QList<QAction *> actions;
    QSet<QAction *> seen;
    auto add = [&](const QList<QAction *> &more) {
        Q_FOREACH (QAction *action, more) {
            if (action && !seen.contains(action)) {
                seen.insert(action);
                actions << action;
            }
        }
    };
    add(mainWindow->actionCollection()->actions());
    add(mainWindow->actions());
    if (mainWindow->guiFactory()) {
        Q_FOREACH (KisKXMLGUIClient *client, mainWindow->guiFactory()->clients()) {
            if (client && client->actionCollection()) add(client->actionCollection()->actions());
        }
    }
    return actions;
}

QString KisStudioShortcuts::plainText(QString text)
{
    text.remove(QLatin1Char('&'));
    text = text.trimmed();
    while (text.endsWith(QLatin1Char('.')) || text.endsWith(QChar(0x2026))) {
        text.chop(1);
    }
    return text.trimmed();
}

bool KisStudioShortcuts::isModifierKey(int key)
{
    return key == Qt::Key_Control || key == Qt::Key_Shift || key == Qt::Key_Alt || key == Qt::Key_Meta || key == Qt::Key_AltGr;
}

KisStudioShortcuts::KeyPress KisStudioShortcuts::recordKey(const QKeyEvent *event, QKeySequence *sequence)
{
    *sequence = QKeySequence();
    int key = event->key();
    if (isModifierKey(key) || key == 0 || key == Qt::Key_unknown) {
        return KeyPress::Modifier;
    }
    Qt::KeyboardModifiers modifiers = event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
    if (key == Qt::Key_Escape) {
        return KeyPress::Cancel;
    }
    if ((key == Qt::Key_Backspace || key == Qt::Key_Delete) && !modifiers) {
        return KeyPress::Clear;
    }
    if (key == Qt::Key_Backtab) {
        key = Qt::Key_Tab;
    }
    const bool symbol = key > Qt::Key_Space && key < Qt::Key_Escape && !QChar::isLetter(uint(key));
    if (symbol && !(event->modifiers() & Qt::KeypadModifier)) {
        modifiers &= ~Qt::ShiftModifier;
    }
    *sequence = QKeySequence(int(modifiers) | key);
    return KeyPress::Shortcut;
}

namespace {
/// A mouse's side button runs what has the Back or Forward key: Qt's shortcuts hold keys only
class SideButtons : public QObject
{
public:
    using QObject::QObject;

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseButtonDblClick) return false;
        const Qt::MouseButton button = static_cast<QMouseEvent *>(event)->button();
        if (button != Qt::XButton1 && button != Qt::XButton2) return false;
        // a card recording a shortcut takes the button itself
        QWidget *widget = qobject_cast<QWidget *>(watched);
        if (!widget || qobject_cast<KisStudioItemCard *>(widget->window())) return false;
        KisMainWindow *window = KisPart::instance()->currentMainwindow();
        if (!window) return false;
        const Qt::KeyboardModifiers modifiers =
            static_cast<QMouseEvent *>(event)->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier);
        const QKeySequence sequence(int(modifiers) | (button == Qt::XButton1 ? Qt::Key_Back : Qt::Key_Forward));
        Q_FOREACH (QAction *action, KisStudioShortcuts::allActions(window)) {
            if (!action->isEnabled() || !action->shortcuts().contains(sequence)) continue;
            action->trigger();
            return true;
        }
        return false;
    }
};
}

void KisStudioShortcuts::enableMenuEditing()
{
    static MenuShortcutEditor *editor = nullptr;
    if (editor) return;
    editor = new MenuShortcutEditor(qApp);
    qApp->installEventFilter(editor);
    qApp->installEventFilter(new SideButtons(qApp));
    // Tells the style to draw "+" on menu entries that can take a shortcut
    qApp->setProperty("kisMenuShortcutsEditable", true);
}

void KisStudioShortcuts::restore(QAction *action)
{
    const QString saved = savedShortcuts().readEntry(action->objectName(), QString());
    if (saved == QLatin1String("none")) {
        action->setShortcuts(QList<QKeySequence>());
    } else if (!saved.isEmpty()) {
        action->setShortcuts(QKeySequence::listFromString(saved));
    }
}

bool KisStudioShortcuts::savedShortcutsHave(const QString &name)
{
    return savedShortcuts().hasKey(name);
}

QStringList KisStudioShortcuts::toolsOf(const QAction *action)
{
    if (!action) return QStringList();
    // as KoToolManager has it: a tool's own switch, and an action marked always enabled, work everywhere
    if (action->property("always_enabled").toBool() || KoToolRegistry::instance()->keys().contains(action->objectName())) return QStringList();
    return action->property("tool_action").toStringList();
}

bool KisStudioShortcuts::shareContext(const QStringList &toolsOfA, const QStringList &toolsOfB)
{
    if (toolsOfA.isEmpty() || toolsOfB.isEmpty()) return toolsOfA.isEmpty() && toolsOfB.isEmpty();
    Q_FOREACH (const QString &tool, toolsOfA) {
        if (toolsOfB.contains(tool)) return true;
    }
    return false;
}

QString KisStudioShortcuts::assign(KisMainWindow *mainWindow, QAction *action, const QKeySequence &sequence)
{
    KConfigGroup group = savedShortcuts();
    // the recorded key replaces the first one; other keys the command has (Ctrl+Y beside Ctrl+Shift+Z) stay
    QList<QKeySequence> keys = action->shortcuts();
    if (sequence.isEmpty()) {
        keys.clear();
    } else {
        keys.removeAll(sequence);
        if (keys.isEmpty()) keys << sequence;
        else keys[0] = sequence;
    }
    const QString name = action->objectName();
    // every window has its own copy of each action
    QList<KisMainWindow *> windows;
    for (const QPointer<KisMainWindow> &window : KisPart::instance()->mainWindows()) {
        if (window) windows << window;
    }
    if (!windows.contains(mainWindow)) windows << mainWindow;
    QString takenFrom;
    for (KisMainWindow *window : windows) {
        Q_FOREACH (QAction *other, allActions(window)) {
            if (other == action || (!name.isEmpty() && other->objectName() == name)) {
                other->setShortcuts(keys);
                continue;
            }
            if (sequence.isEmpty() || !other->shortcuts().contains(sequence) || !shareContext(toolsOf(action), toolsOf(other))) {
                continue;
            }
            QList<QKeySequence> remaining = other->shortcuts();
            remaining.removeAll(sequence);
            other->setShortcuts(remaining);
            if (!other->objectName().isEmpty()) {
                group.writeEntry(other->objectName(), remaining.isEmpty() ? QStringLiteral("none") : QKeySequence::listToString(remaining));
            }
            takenFrom = plainText(other->text());
        }
    }
    action->setShortcuts(keys);
    if (!name.isEmpty()) {
        group.writeEntry(name, keys.isEmpty() ? QStringLiteral("none") : QKeySequence::listToString(keys));
    }
    group.sync();
    KisActionRegistry::instance()->loadCustomShortcuts();
    return takenFrom;
}

struct KisStudioItemCard::Private
{
    KisMainWindow *mainWindow {nullptr};
    QPointer<QAction> action;
    KeyCap *keyCap {nullptr};
    QKeySequence offer;
    QLabel *note {nullptr};
    QHBoxLayout *choices {nullptr};
    QVBoxLayout *commands {nullptr};
    QHBoxLayout *header {nullptr};
    bool recording {false};
    KisPopupCloser *closer {nullptr};
};

KisStudioItemCard::KisStudioItemCard(KisMainWindow *mainWindow, const QIcon &icon, const QString &title, QAction *shortcutAction)
    // Not Qt::Popup on Windows, where translucent popups get a black background (see KisStudioGlass::popupWindowType)
    : QFrame(mainWindow, KisStudioGlass::popupWindowType() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
    , d(new Private)
{
    d->mainWindow = mainWindow;
    d->action = shortcutAction;
    setAttribute(Qt::WA_TranslucentBackground, KisStudioGlass::seeThroughWindows());
    setAttribute(Qt::WA_DeleteOnClose);
    d->closer = new KisPopupCloser(this);

    auto *layout = new QVBoxLayout(this);
    const int shadowMargin = KisStudioGlass::shadowMargin(this, glassShadowMargin);
    layout->setContentsMargins(shadowMargin + 12, shadowMargin + 10, shadowMargin + 12, shadowMargin + 10);
    layout->setSpacing(KisModernStyle::space3);

    auto *header = new QHBoxLayout();
    header->setSpacing(KisModernStyle::space3);
    auto *iconLabel = new QLabel(this);
    iconLabel->setPixmap(icon.pixmap(QSize(28, 28)));
    header->addWidget(iconLabel);
    auto *titleLabel = new QLabel(title, this);
    titleLabel->setProperty("keepCase", true);
    QFont titleFont = titleLabel->font();
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.08);
    titleFont.setWeight(QFont::DemiBold);
    titleLabel->setFont(titleFont);
    header->addWidget(titleLabel, 1);

    d->keyCap = new KeyCap(this);
    d->keyCap->setVisible(shortcutAction);
    connect(d->keyCap, &QAbstractButton::clicked, this, [this]() {
        if (d->action && d->action->shortcut().isEmpty() && !d->offer.isEmpty()) finishRecording(true, d->offer);
        else startRecording();
    });
    d->keyCap->cleared = [this]() { finishRecording(true); };
    header->addWidget(d->keyCap);
    d->header = header;
    layout->addLayout(header);

    d->choices = new QHBoxLayout();
    d->choices->setSpacing(KisModernStyle::hairline);
    layout->addLayout(d->choices);

    d->commands = new QVBoxLayout();
    d->commands->setSpacing(0);
    d->commands->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(d->commands);

    d->note = new QLabel(this);
    QPalette notePalette = d->note->palette();
    notePalette.setColor(QPalette::WindowText, KisModernStyle::secondaryInk(notePalette.color(QPalette::WindowText)));
    d->note->setPalette(notePalette);
    d->note->hide();
    layout->addWidget(d->note);

    updateKeyCap();
}

KisStudioItemCard::~KisStudioItemCard()
{
    if (d->recording) {
        releaseKeyboard();
    }
}

void KisStudioItemCard::setChoices(const QVector<Choice> &choices)
{
    Q_FOREACH (const Choice &choice, choices) {
        auto *tile = new ChoiceTile(choice, this);
        connect(tile, &QAbstractButton::clicked, this, [this, pick = choice.pick]() {
            if (pick) pick();
            close();
        });
        // Hide during a drag so the card doesn't cover the drop target, then close
        const QPointer<KisStudioItemCard> card(this);
        tile->dragged = [card]() {
            if (card) card->hide();
        };
        tile->dropped = [card]() {
            if (card) card->close();
        };
        d->choices->addWidget(tile);
    }
    d->choices->addStretch(1);
}

void KisStudioItemCard::addCommand(const Command &command)
{
    /// A row drawn like a menu entry; any part of the tooltip from " (" on is left out of its label
    class CommandRow : public QAbstractButton
    {
    public:
        using QAbstractButton::QAbstractButton;

        QSize sizeHint() const override
        {
            QStyleOptionMenuItem option = menuOption();
            const QSize text(fontMetrics().horizontalAdvance(option.text), fontMetrics().height());
            return style()->sizeFromContents(QStyle::CT_MenuItem, &option, text, this).expandedTo(QSize(0, 30));
        }

    protected:
        QStyleOptionMenuItem menuOption() const
        {
            QStyleOptionMenuItem option;
            option.initFrom(this);
            option.rect = rect();
            option.text = text();
            option.icon = icon();
            option.maxIconWidth = 20;
            option.menuItemType = QStyleOptionMenuItem::Normal;
            option.checkType = isCheckable() ? QStyleOptionMenuItem::NonExclusive : QStyleOptionMenuItem::NotCheckable;
            option.checked = isChecked();
            option.menuHasCheckableItems = isCheckable();
            option.font = font();
            option.state.setFlag(QStyle::State_Selected, underMouse());
            return option;
        }

        void paintEvent(QPaintEvent *) override
        {
            QPainter painter(this);
            const QStyleOptionMenuItem option = menuOption();
            style()->drawControl(QStyle::CE_MenuItem, &option, &painter, this);
        }
    };

    auto *row = new CommandRow(this);
    row->setAttribute(Qt::WA_Hover);
    row->setFocusPolicy(Qt::NoFocus);
    row->setIcon(command.icon);
    const QString name = command.toolTip.section(QStringLiteral(" ("), 0, 0);
    row->setText(name);
    if (name != command.toolTip) row->setToolTip(command.toolTip);
    row->setCheckable(command.checkable);
    row->setChecked(command.checked);
    connect(row, &QAbstractButton::clicked, this, [this, run = command.run]() {
        if (run) run();
        close();
    });
    d->commands->addWidget(row);
}

void KisStudioItemCard::addRow(QWidget *row)
{
    d->commands->addWidget(row);
}

void KisStudioItemCard::addHeaderCommand(const Command &command)
{
    auto *button = new QToolButton(this);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setIcon(command.icon);
    button->setIconSize(QSize(18, 18));
    button->setFixedSize(30, 30);
    button->setToolTip(command.toolTip);
    connect(button, &QToolButton::clicked, this, [this, run = command.run]() {
        if (run) run();
        close();
    });
    d->header->addWidget(button);
}

void KisStudioItemCard::popupBeside(QWidget *anchor)
{
    // a click on what opened it closes it again
    d->closer->setAnchor(anchor);
    adjustSize();
    const QRect anchorRect(anchor->mapToGlobal(QPoint(0, 0)), anchor->size());
    QScreen *screen = anchor->screen();
    const QRect available = screen ? screen->availableGeometry() : QRect(0, 0, 1920, 1080);
    const bool leftHalf = anchorRect.center().x() < available.center().x();
    const int shadowMargin = KisStudioGlass::shadowMargin(this, glassShadowMargin);
    QPoint pos(leftHalf ? anchorRect.right() + 4 - shadowMargin + 6 : anchorRect.left() - width() + shadowMargin - 6,
               anchorRect.top() - shadowMargin);
    pos.setX(qBound(available.left(), pos.x(), available.right() - width()));
    pos.setY(qBound(available.top(), pos.y(), available.bottom() - height()));
    move(pos);
    // a system popup it was opened from (a palette list) takes every click while it is open, the card's too
    if (QWidget *popup = windowType() == Qt::Popup ? nullptr : QApplication::activePopupWidget()) popup->close();
    KisStudioMotion::showFaded(this);
    raise();
    activateWindow();
    // Backspace and Escape come here, not to the canvas
    setFocus(Qt::PopupFocusReason);
}

namespace
{
/// Uses from Find after which a command without a key is offered one
constexpr qreal usesForAKey = 4;

/// The first key under the hand that isn't holding the pen that nothing working where \p action works has
QKeySequence freeLeftHandKey(KisMainWindow *window, QAction *action)
{
    // N, R, V, W, Y and Z are held on the canvas; the numbers are the rail's
    static const QStringList keys = {QStringLiteral("D"), QStringLiteral("G"), QStringLiteral("C"), QStringLiteral("B"), QStringLiteral("T")};
    QStringList candidates = keys;
    for (const QString &key : {QStringLiteral("Q"), QStringLiteral("E"), QStringLiteral("A"), QStringLiteral("S"), QStringLiteral("D"),
                               QStringLiteral("F"), QStringLiteral("G"), QStringLiteral("Z"), QStringLiteral("X"), QStringLiteral("C"),
                               QStringLiteral("B"), QStringLiteral("T")}) {
        candidates << QStringLiteral("Shift+") + key;
    }
    const QList<QAction *> actions = KisStudioShortcuts::allActions(window);
    const QStringList tools = KisStudioShortcuts::toolsOf(action);
    for (const QString &candidate : candidates) {
        const QKeySequence sequence(candidate);
        bool taken = false;
        for (QAction *other : actions) {
            if (other != action && other->shortcuts().contains(sequence) && KisStudioShortcuts::shareContext(tools, KisStudioShortcuts::toolsOf(other))) {
                taken = true;
                break;
            }
        }
        if (!taken) return sequence;
    }
    return QKeySequence();
}
}

void KisStudioItemCard::updateKeyCap()
{
    if (d->action) {
        d->keyCap->setText(KisStudioShortcuts::badgeText(d->action->shortcut()));
        // a command reached often through Find without a key gets a free one to take with a click
        d->offer = QKeySequence();
        if (d->action->shortcut().isEmpty() && !d->action->objectName().isEmpty()
            && KisStudioFind::usesOf(QStringLiteral("action:") + d->action->objectName()) >= usesForAKey) {
            d->offer = freeLeftHandKey(d->mainWindow, d->action);
        }
        d->keyCap->offer = KisStudioShortcuts::badgeText(d->offer);
        d->keyCap->setToolTip(d->offer.isEmpty() ? i18nc("@info:tooltip", "Shortcut\nClick: record a new one\nRight-click: remove")
                                                 : i18nc("@info:tooltip a key nothing else uses", "Free key\nClick: use it"));
        d->keyCap->updateGeometry();
        d->keyCap->update();
    }
}

void KisStudioItemCard::startRecording()
{
    if (!d->action) {
        return;
    }
    d->recording = true;
    d->keyCap->setRecording(true);
    d->note->setText(i18nc("@info", "Press keys · Backspace clears · Esc cancels"));
    d->note->show();
    adjustSize();
    activateWindow();
    setFocus();
    // Keep the window's shortcuts from firing while recording
    grabKeyboard();
}

void KisStudioItemCard::finishRecording(bool assign, const QKeySequence &sequence)
{
    releaseKeyboard();
    d->recording = false;
    d->keyCap->setRecording(false);
    d->note->hide();
    if (assign && d->action) {
        const QString taken = KisStudioShortcuts::assign(d->mainWindow, d->action, sequence);
        if (!taken.isEmpty()) {
            d->note->setText(i18nc("@info", "Taken from “%1”", taken));
            d->note->show();
            QTimer::singleShot(2200, d->note, &QWidget::hide);
        }
    }
    updateKeyCap();
    adjustSize();
}

bool KisStudioItemCard::event(QEvent *event)
{
    // a mouse's side buttons are taken as the Back and Forward keys, which a shortcut can hold
    if (d->recording && event->type() == QEvent::MouseButtonPress) {
        const Qt::MouseButton button = static_cast<QMouseEvent *>(event)->button();
        if (button == Qt::XButton1 || button == Qt::XButton2) {
            QKeyEvent key(QEvent::KeyPress, button == Qt::XButton1 ? Qt::Key_Back : Qt::Key_Forward,
                          static_cast<QMouseEvent *>(event)->modifiers());
            keyPressEvent(&key);
            return true;
        }
    }
    // the keys go to the card, not to the window's shortcuts (Backspace fills the layer)
    if (event->type() == QEvent::ShortcutOverride) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (d->recording || key == Qt::Key_Backspace || key == Qt::Key_Delete || key == Qt::Key_Escape) {
            event->accept();
            return true;
        }
    }
    return QFrame::event(event);
}

void KisStudioItemCard::keyPressEvent(QKeyEvent *event)
{
    if (!d->recording) {
        if (event->key() == Qt::Key_Escape) {
            close();
            return;
        }
        QKeySequence none;
        if (d->action && KisStudioShortcuts::recordKey(event, &none) == KisStudioShortcuts::KeyPress::Clear) {
            finishRecording(true);
            return;
        }
        QFrame::keyPressEvent(event);
        return;
    }
    QKeySequence sequence;
    switch (KisStudioShortcuts::recordKey(event, &sequence)) {
    case KisStudioShortcuts::KeyPress::Modifier:
        break;
    case KisStudioShortcuts::KeyPress::Cancel:
        finishRecording(false);
        break;
    case KisStudioShortcuts::KeyPress::Clear:
    case KisStudioShortcuts::KeyPress::Shortcut:
        finishRecording(true, sequence);
        break;
    }
}

void KisStudioItemCard::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const int shadowMargin = KisStudioGlass::shadowMargin(this, glassShadowMargin);
    const QRectF panel = QRectF(rect()).adjusted(shadowMargin, shadowMargin, -shadowMargin, -shadowMargin);
    const qreal radius = 12;
    if (shadowMargin) KisStudioGlass::paintShadow(painter, panel, radius, shadowMargin, 30, 3);
    const QPainterPath shape = KisStudioGlass::paint(painter, this, panel.adjusted(0.5, 0.5, -0.5, -0.5), radius);
    QColor border = palette().color(QPalette::WindowText);
    border.setAlphaF(0.12);
    KisStudioGlass::paintBorder(painter, this, shape, border);
}
