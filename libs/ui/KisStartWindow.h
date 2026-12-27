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
class QScrollArea;

/**
 * What is on screen from the first moment until the main window is ready, in its place: the start page itself, which
 * can be used at once and moves into the main window as it is, or the picture of the image being opened, where the
 * canvas will show it. The finished main window appears by this one fading off it.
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

    /// Shows it, with its pictures if they are read within a moment
    void open();

    /**
     * Keeps what it shows for skissa.exe, which has it on screen before it loads anything (krita/windows_stub_main.cpp):
     * that alone takes half a second, and several after an update, with Windows checking each file.
     */
    void keepFrame();

    /// Has something to look at, so nothing needs to come over it while the start takes long
    bool isTelling() const { return m_what != Nothing; }

    /// Said at the foot of a start that takes long
    void setNote(const QString &note);

    /// The start page while it is still in this window, for \p mainWindow to make its own
    static KisStudioStartPage *pageFor(KisMainWindow *mainWindow);

    /// Stays over \p mainWindow, about to be shown for the first time, until finish()
    static void stayOver(KisMainWindow *mainWindow);

    /// Skissa has started: the page moves into its window, what was clicked runs, and this fades away and is deleted
    void finish();

    /// Remembers how much of \p mainWindow its panels leave to the image, so the next start shows it in its place
    static void rememberRoom(QWidget *canvasArea);

protected:
    void paintEvent(QPaintEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private:
    void fade();
    void waitForPictures(int most);

    const What m_what;
    const QString m_path;
    QString m_note;
    QScrollArea *m_scroller {nullptr};
    QPointer<KisStudioStartPage> m_page;
    /// The main window has taken the page as its own
    bool m_given {false};
    QPointer<KisMainWindow> m_mainWindow;
};

#endif // KISSTARTWINDOW_H
