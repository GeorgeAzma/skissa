/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOMASKCOLORS_H
#define KISSTUDIOMASKCOLORS_H

#include <QColor>
#include <QObject>
#include <QPointer>

#include <KoColor.h>

#include <kis_types.h>

class KisMainWindow;
class KisCanvasResourceProvider;

/**
 * A mask is painted in gray with a pair of colors of its own: white shows, black hides. Going onto a mask puts the
 * artist's two colors aside, leaving it brings them back. Any color picked meanwhile becomes the gray as light as it.
 */
class KisStudioMaskColors : public QObject
{
    Q_OBJECT
public:
    /// The window's own; it lives as long as the window
    static KisStudioMaskColors *of(KisMainWindow *mainWindow);

    /// Whether a mask is painted on: the current layer is one, or a filter or fill layer, painted where it shows
    bool isOn() const { return m_on; }
    /// The colors are being exchanged for the other pair, none was picked
    bool isSwapping() const { return m_swapping; }

    /// The gray that looks as light as \p color
    static QColor grayOf(const QColor &color);

Q_SIGNALS:
    void changed(bool on);

private:
    explicit KisStudioMaskColors(KisMainWindow *mainWindow);
    void update();
    void set(KisCanvasResourceProvider *resources, const KoColor &now, const KoColor &before);

    QPointer<KisMainWindow> m_mainWindow;
    KisNodeWSP m_mask;
    bool m_on {false};
    bool m_swapping {false};
    /// The artist's two colors while on a mask
    KoColor m_color;
    KoColor m_lastColor;
};

#endif
