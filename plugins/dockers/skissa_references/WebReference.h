/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef WEBREFERENCE_H
#define WEBREFERENCE_H

#include <QImage>
#include <QPointer>
#include <QWidget>

#include <functional>
#include <memory>

class QMouseEvent;
class QWheelEvent;

/**
 * A page (an .html file) running live, as a picture the references panel paints: Windows' own web view (WebView2) draws
 * off screen and each new frame is read back, so the page has the panel's corners, stays under what is over the panel and
 * needs no window of its own. Nothing is loaded before the first page is shown.
 *
 * The page has its own folder and nothing else: no network, no other pages, no windows, downloads or permissions.
 */
class WebReference : public QObject
{
public:
    /// Whether \p path is a page
    static bool isPage(const QString &path);
    /// Whether this computer can show pages
    static bool available();

    /// The page at \p path, for \p host, which tells it where it is (place()) and passes it the pointer
    WebReference(const QString &path, QWidget *host);
    ~WebReference() override;

    /// A new frame to paint
    std::function<void()> painted;
    /// The page is gone (its process ended, or it could not start); nothing of it is left
    std::function<void()> failed;

    /// The pointer it asks for changed
    std::function<void()> cursorChanged;
    Qt::CursorShape cursor() const;

    /// The area it fills in the host, in the host's coordinates
    void place(const QRect &area);
    /// Whether it is seen; the page rests while it isn't
    void setShown(bool shown);
    /// The last frame, at the screen's own pixels; null before the first
    QImage frame() const;

    void mouse(QMouseEvent *event);
    void wheel(QWheelEvent *event);
    void leave();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Private;
    std::shared_ptr<Private> d;
};

#endif
