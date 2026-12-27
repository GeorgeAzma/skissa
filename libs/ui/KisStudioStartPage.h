/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOSTARTPAGE_H
#define KISSTUDIOSTARTPAGE_H

#include <QWidget>

#include <functional>

#include "kritaui_export.h"

class QScreen;
class QScrollArea;
class KisMainWindow;

/**
 * What the window shows with no image open, in the Studio layout: over the last
 * image, blurred, a pane with the new images drawn to scale and Open; then the
 * last image large and the others in rows that keep their shapes. Typing filters
 * them, the arrow keys and Enter pick, and files dropped anywhere on it open.
 */
class KRITAUI_EXPORT KisStudioStartPage : public QWidget
{
    Q_OBJECT
public:
    /// Without a \p mainWindow yet (while starting), \p screen is the one it is on
    explicit KisStudioStartPage(KisMainWindow *mainWindow, QScreen *screen = nullptr);
    ~KisStudioStartPage() override;

    void setMainWindow(KisMainWindow *mainWindow);

    /// While Skissa starts, the page is there and what it needs to act isn't: the last click waits, shown pressed,
    /// and runs as this is set false
    static void setStarting(bool starting);

    /// The recent images are known and their pictures read
    bool isReady() const;

    /// The picture the page shows large for \p path, null while it is read; \p loaded is called, while \p viewer
    /// lives, as pictures come in
    static QImage pictureOf(const QString &path, QObject *viewer, std::function<void()> loaded);

    /// The new image tiles: a size makes the image at once, Custom opens its sheet under them; \p picked runs
    /// first. \p after is a tile of the caller's, placed after Custom.
    static QWidget *createNewTiles(KisMainWindow *mainWindow, QWidget *parent, std::function<void()> picked = {}, QWidget *after = nullptr,
                                   QScreen *screen = nullptr);

    /// Lays \p area's scroll bars over its page, there only while the page is larger than the view
    static void floatScrollBars(QScrollArea *area);

protected:
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    void endHold();

    /// Tiles of the images open in this window, to go back to
    void showOpenImages();

    struct Private;
    Private *const d;
};

#endif // KISSTUDIOSTARTPAGE_H
