/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioStayInside.h"

#include <QAction>
#include <QHBoxLayout>
#include <QToolButton>

#include <KisModernStyle.h>
#include <kactioncollection.h>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisSettingsRegistry.h"
#include "KisStudioItemCard.h"
#include "kis_config.h"
#include "kis_icon_utils.h"

namespace
{
enum Choice {
    Nothing = 0,
    Lines = 1,
    Painted = 2,
};

const QString lastKey = QStringLiteral("StudioStayInside");

QAction *actionOf(KisMainWindow *window, Choice choice)
{
    if (!window) return nullptr;
    return window->actionCollection()->action(choice == Lines ? QStringLiteral("stroke_inside_lines") : QStringLiteral("preserve_alpha"));
}

int inUse(KisMainWindow *window)
{
    int all = Nothing;
    for (Choice choice : {Lines, Painted}) {
        const QAction *action = actionOf(window, choice);
        if (action && action->isChecked()) all |= choice;
    }
    return all;
}

/// What a click puts back
int lastChoice()
{
    const int last = KisConfig(true).readEntry<int>(lastKey, Painted) & (Lines | Painted);
    return last ? last : int(Painted);
}

void remember(int choices)
{
    if (choices && choices != lastChoice()) KisSettingsRegistry::writeLater(lastKey, choices);
}

QIcon iconOf(int choices)
{
    return KisIconUtils::loadIcon(choices == Lines ? QStringLiteral("studio_stay_lines")
                                  : choices == Painted ? QStringLiteral("studio_stay_painted")
                                                       : QStringLiteral("studio_stay_both"));
}
} // namespace

QString KisStudioStayInside::itemKey()
{
    return QStringLiteral("action:studio_stay_inside");
}

void KisStudioStayInside::watch(KisMainWindow *mainWindow)
{
    const QString name = QStringLiteral("studio_stay_inside");
    if (!mainWindow || mainWindow->actionCollection()->action(name)) return;
    auto *stay = new QAction(i18nc("@action strokes stay inside the lines, or what is already painted", "Stay inside"), mainWindow);
    stay->setObjectName(name);
    stay->setCheckable(true);
    stay->setShortcutContext(Qt::WindowShortcut);
    KisStudioShortcuts::restore(stay);
    mainWindow->actionCollection()->addAction(name, stay);
    mainWindow->addAction(stay);
    auto show = [mainWindow, stay]() {
        const int now = inUse(mainWindow);
        stay->setChecked(now != Nothing);
        // off, it shows what a click brings back
        stay->setIcon(iconOf(now ? now : lastChoice()));
    };
    QObject::connect(stay, &QAction::triggered, mainWindow, [mainWindow, show]() {
        const int before = inUse(mainWindow);
        const int wanted = before ? int(Nothing) : lastChoice();
        remember(before);
        for (Choice choice : {Lines, Painted}) {
            QAction *action = actionOf(mainWindow, choice);
            if (action && action->isEnabled()) action->setChecked(wanted & choice);
        }
        show();
    });
    for (Choice choice : {Lines, Painted}) {
        if (QAction *action = actionOf(mainWindow, choice)) QObject::connect(action, &QAction::toggled, stay, show);
    }
    QObject::connect(mainWindow, &KisMainWindow::themeChanged, stay, show);
    show();
}

QWidget *KisStudioStayInside::makeChoices(KisMainWindow *mainWindow, QWidget *parent)
{
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(KisModernStyle::hairline);
    for (Choice choice : {Lines, Painted}) {
        QAction *action = actionOf(mainWindow, choice);
        if (!action) continue;
        auto *button = new QToolButton(row);
        button->setCheckable(true);
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setIcon(iconOf(choice));
        button->setIconSize(QSize(28, 28));
        button->setText(choice == Lines ? i18nc("strokes stay inside: the lines around them", "The lines")
                                        : i18nc("strokes stay inside: what is already painted", "What's painted"));
        button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        button->setChecked(action->isChecked());
        QObject::connect(button, &QToolButton::clicked, action, [mainWindow, action](bool on) {
            action->setChecked(on);
            remember(inUse(mainWindow));
        });
        QObject::connect(action, &QAction::toggled, button, &QToolButton::setChecked);
        layout->addWidget(button);
    }
    return row;
}

void KisStudioStayInside::addSwitches(KisMainWindow *mainWindow, QHBoxLayout *layout)
{
    for (Choice choice : {Lines, Painted}) {
        QAction *action = actionOf(mainWindow, choice);
        if (!action) continue;
        auto *button = new QToolButton(layout->parentWidget());
        button->setCheckable(true);
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setIcon(iconOf(choice));
        button->setToolTip(choice == Lines ? i18nc("@info:tooltip", "Stay inside the lines") : i18nc("@info:tooltip", "Stay inside what's painted"));
        button->setChecked(action->isChecked());
        QObject::connect(button, &QToolButton::clicked, action, [mainWindow, action](bool on) {
            action->setChecked(on);
            remember(inUse(mainWindow));
        });
        QObject::connect(action, &QAction::toggled, button, &QToolButton::setChecked);
        layout->addWidget(button);
    }
}
