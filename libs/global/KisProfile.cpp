/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisProfile.h"

#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>

namespace KisProfile
{

QString name()
{
    return QStringLiteral("Skissa");
}

QString homepage()
{
    return QStringLiteral("https://github.com/GeorgeAzma/skissa");
}

bool isApart()
{
    return !qEnvironmentVariableIsSet("KRITA_DEV_PROFILE") || qEnvironmentVariableIsSet("KRITA_DEV_APART");
}

// the dev build's apart twin keeps a folder of its own: the installed app may be running on the plain one
static QString folderName()
{
    return qEnvironmentVariableIsSet("KRITA_DEV_PROFILE") ? name() + QStringLiteral(" dev apart") : name();
}

QString configFolder()
{
    QString folder = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (isApart()) {
        folder += QLatin1Char('/') + folderName();
        // made once: settings kept in files of their own ask for the folder at every read
        thread_local QString made;
        if (folder != made) {
            QDir().mkpath(folder);
            made = folder;
        }
    }
    return folder;
}

QString configFile(const QString &fileName)
{
    return configFolder() + QLatin1Char('/') + fileName;
}

QString tempFolder()
{
    // the dev build and its apart twin run side by side: each offers and removes only its own autosaves
    const bool dev = qEnvironmentVariableIsSet("KRITA_DEV_PROFILE");
    const QString folder = QDir::tempPath() + QLatin1Char('/') + name()
        + (dev ? (qEnvironmentVariableIsSet("KRITA_DEV_APART") ? QStringLiteral(" dev apart") : QStringLiteral(" dev")) : QString());
    QDir().mkpath(folder);
    return folder;
}

void apply()
{
    // Qt puts app data in <AppData>/<organization>/<application>
    if (isApart()) {
        QCoreApplication::setOrganizationName(folderName());
    }
}

}
