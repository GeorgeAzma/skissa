/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef KISSTARTWINDOW_H
#define KISSTARTWINDOW_H

#include <QPointer>
#include <QWidget>

class KisMainWindow;
class KisStudioStartPage;

/**
 * How a start looks. KisStartFrame's window is on screen from the first moment, with a picture of what comes; the main
 * window is made out of sight behind it and appears whole, as that one fades off it. This widget only paints that
 * picture, and is never on screen itself: the start page, or the image being opened where the canvas will show it.
 */
class KisStartWindow : public QWidget
{
public:
    enum What {
        Page, ///< the start page
        Picture, ///< the image that opens
        Nothing ///< only the window's color
    };

    /// \p path is the image that opens, for Picture
    KisStartWindow(What what, const QString &path);
    ~KisStartWindow() override;

    /// Whether skissa.exe has the frame up already, from the picture kept as Skissa was last left
    static bool isShown();

    /// Puts the frame up with this picture
    void open();

    /// Keeps the picture for the next start (krita/skissa_main.cpp)
    void keep();

    /// \p mainWindow, about to be shown for the first time, stays out of sight until reveal()
    static void hold(KisMainWindow *mainWindow);

    /// The main window is ready, or something needs an answer: it is there, and the frame goes
    static void reveal();

    /// QWidget::restoreGeometry(), but a window kept at another interface size takes the same part of the screen, not
    /// as many points
    static bool restorePlace(QWidget *window, const QByteArray &kept);

    /// Remembers how much of \p mainWindow its panels leave to the image, so the next start shows it in its place
    static void rememberRoom(QWidget *canvasArea);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    /// Painted, once its pictures are read or \p wait ms are over
    QImage picture(int wait);
    /// The window's corner in the screen's own pixels
    QPoint corner() const;

    const What m_what;
    const QString m_path;
    QPointer<KisStudioStartPage> m_page;
};

#endif // KISSTARTWINDOW_H
