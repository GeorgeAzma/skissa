/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISCLIPSTUDIOKEYS_H
#define KISCLIPSTUDIOKEYS_H

#include <QKeySequence>
#include <QPair>
#include <QString>
#include <QVector>

/// Clip Studio Paint's shortcuts for the commands that are here too: this computer's own where it is installed, else its first ones
struct KisClipStudioKeys {
    /// Commands here and their keys there ("B; P")
    QVector<QPair<QString, QString>> commands;
    /// The keys of its tools that are held here
    Qt::Key pickLayer {Qt::Key_unknown};
    Qt::Key rotate {Qt::Key_unknown};

    static KisClipStudioKeys read();
};

#endif // KISCLIPSTUDIOKEYS_H
