/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioBrushKeys.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeySequenceEdit>
#include <QPointer>
#include <QVBoxLayout>

#include <KisModernStyle.h>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisSettingsRegistry.h"
#include "KisStudioBrushPicker.h"
#include "KisStudioKeySets.h"
#include "KisStudioTools.h"
#include "widgets/KisStudioPopup.h"

namespace
{
QJsonObject keys()
{
    return QJsonDocument::fromJson(KisSettingsRegistry::instance()->value(KisStudioBrushKeys::key()).toString().toUtf8()).object();
}

/// Takes one key (with its modifiers) and keeps it; a right click clears it
class KeyField : public QKeySequenceEdit
{
public:
    using QKeySequenceEdit::QKeySequenceEdit;
    std::function<void()> cleared;

protected:
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        event->accept();
        clear();
        if (cleared) cleared();
    }
};
} // namespace

const QString &KisStudioBrushKeys::key()
{
    static const QString id = QStringLiteral("StudioBrushKeys");
    return id;
}

QKeySequence KisStudioBrushKeys::keyOf(const QString &presetName)
{
    return QKeySequence(keys().value(presetName).toString(), QKeySequence::PortableText);
}

void KisStudioBrushKeys::setKey(const QString &presetName, const QKeySequence &sequence)
{
    QJsonObject all = keys();
    // a key belongs to one brush
    for (const QString &name : all.keys()) {
        if (!sequence.isEmpty() && all.value(name).toString() == sequence.toString(QKeySequence::PortableText)) all.remove(name);
    }
    if (sequence.isEmpty()) {
        all.remove(presetName);
    } else {
        all.insert(presetName, sequence.toString(QKeySequence::PortableText));
    }
    KisSettingsRegistry::instance()->setValue(key(), QString::fromUtf8(QJsonDocument(all).toJson(QJsonDocument::Compact)));
}

bool KisStudioBrushKeys::isKey(const QAction *action)
{
    return action && action->objectName() == QLatin1String("studio_brush_key");
}

void KisStudioBrushKeys::install(KisMainWindow *window)
{
    if (!window) return;
    QPointer<KisMainWindow> guarded(window);
    auto apply = [guarded]() {
        if (!guarded) return;
        for (QAction *old : guarded->findChildren<QAction *>(QStringLiteral("studio_brush_key"), Qt::FindDirectChildrenOnly)) {
            guarded->removeAction(old);
            old->deleteLater();
        }
        const QJsonObject all = keys();
        for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
            const QKeySequence sequence(it.value().toString(), QKeySequence::PortableText);
            if (sequence.isEmpty() || KisStudioKeySets::takes(sequence)) continue;
            auto *action = new QAction(KisStudioBrushPicker::title(it.key()), guarded);
            action->setObjectName(QStringLiteral("studio_brush_key"));
            action->setShortcut(sequence);
            action->setShortcutContext(Qt::WindowShortcut);
            action->setAutoRepeat(false);
            const QString name = it.key();
            QObject::connect(action, &QAction::triggered, guarded, [guarded, name]() {
                if (!guarded) return;
                if (!KisStudioBrushPicker::paintToolActive()) KisStudioTools::switchTo(QStringLiteral("KritaShape/KisToolBrush"));
                KisStudioBrushPicker::use(guarded->viewManager(), name);
            });
            guarded->addAction(action);
        }
    };
    apply();
    QObject::connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, window, [apply](const QString &id) {
        if (id == key() || id == KisStudioKeySets::settingKey()) apply();
    });
}

void KisStudioBrushKeys::edit(const QString &presetName, const QPoint &at, QWidget *parent)
{
    auto *popup = new KisStudioPopup(parent);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    auto *layout = new QVBoxLayout(popup);
    layout->setContentsMargins(KisModernStyle::space2, KisModernStyle::space2, KisModernStyle::space2, KisModernStyle::space2);
    auto *field = new KeyField(keyOf(presetName), popup);
    field->setToolTip(i18nc("@info:tooltip a brush's own key", "Press a key for %1\nRight-click: no key", KisStudioBrushPicker::title(presetName)));
    QPointer<KisStudioPopup> guarded(popup);
    field->cleared = [presetName, guarded]() {
        setKey(presetName, QKeySequence());
        if (guarded) guarded->close();
    };
    QObject::connect(field, &QKeySequenceEdit::editingFinished, popup, [field, presetName, guarded]() {
        // one key, with its modifiers, not a chord
        const QKeySequence sequence = field->keySequence().isEmpty() ? QKeySequence() : QKeySequence(field->keySequence()[0]);
        setKey(presetName, sequence);
        if (guarded) guarded->close();
    });
    layout->addWidget(field);
    popup->popupAt(at);
    field->setFocus();
}
