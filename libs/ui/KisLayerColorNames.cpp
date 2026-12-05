/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisLayerColorNames.h"

#include <QRegularExpression>

#include <kis_node.h>

#include "KisSettingsRegistry.h"

const QString &KisLayerColorNames::key()
{
    static const QString id = QStringLiteral("StudioLayerColorNames");
    return id;
}

QMap<int, QString> KisLayerColorNames::rules()
{
    QMap<int, QString> result;
    const QString stored = KisSettingsRegistry::instance()->value(key()).toString();
    for (const QString &rule : stored.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const int equals = rule.indexOf(QLatin1Char('='));
        bool ok = false;
        const int label = rule.left(equals).toInt(&ok);
        if (equals > 0 && ok && label > 0) result[label] = rule.mid(equals + 1).trimmed();
    }
    return result;
}

void KisLayerColorNames::setWords(int label, const QString &words)
{
    QMap<int, QString> all = rules();
    // the stored form keeps ';' and '=' for itself
    QString clean = words;
    clean.remove(QLatin1Char(';')).remove(QLatin1Char('='));
    clean = clean.simplified();
    if (clean.isEmpty()) {
        all.remove(label);
    } else {
        all[label] = clean;
    }
    QStringList stored;
    for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
        stored << QStringLiteral("%1=%2").arg(it.key()).arg(it.value());
    }
    // none at all is kept as ";", so it never reads as the defaults
    KisSettingsRegistry::instance()->setValue(key(), stored.isEmpty() ? QStringLiteral(";") : stored.join(QLatin1Char(';')));
}

int KisLayerColorNames::labelFor(const QString &name)
{
    if (name.isEmpty()) return 0;
    const QMap<int, QString> all = rules();
    for (auto it = all.constBegin(); it != all.constEnd(); ++it) {
        for (const QString &word : it.value().split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts)) {
            if (name.contains(word, Qt::CaseInsensitive)) return it.key();
        }
    }
    return 0;
}

void KisLayerColorNames::applyToNew(KisNodeSP node)
{
    if (!node || node->colorLabelIndex() != 0) return;
    const int label = labelFor(node->name());
    if (label) node->setColorLabelIndex(label);
}

void KisLayerColorNames::applyToRenamed(KisNodeSP node, const QString &oldName)
{
    if (!node) return;
    // a color the old name gave (or none) follows the name; a hand-picked one stays
    const int current = node->colorLabelIndex();
    if (current != 0 && current != labelFor(oldName)) return;
    const int label = labelFor(node->name());
    if (label != current) node->setColorLabelIndex(label);
}
