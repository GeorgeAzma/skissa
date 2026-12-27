/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "KisStartWindow.h"

#include <QApplication>
#include <QCloseEvent>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QPainter>
#include <QPropertyAnimation>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>

#include <kconfiggroup.h>
#include <ksharedconfig.h>

#include <KisMimeDatabase.h>
#include <KisModernStyle.h>
#include <KisProfile.h>

#include "KisMainWindow.h"
#include "KisStudioLayoutParts_p.h"
#include "KisStudioStartPage.h"
#include "kis_config.h"

#ifdef Q_OS_WIN
#include <windows.h>

#include <string>
#endif

namespace
{

/// How long the first frame waits for the pictures: kept ones take a few milliseconds each
constexpr int openWait = 160;

/// How long the finished window gets to paint itself, before this one fades off it
constexpr int settleTime = 80;

const char *const roomKey = "StudioImageRoom";

QPointer<KisStartWindow> s_window;

KConfigGroup windowGroup()
{
    return KSharedConfig::openConfig()->group("MainWindow");
}

} // namespace

KisStartWindow::KisStartWindow(What what, const QString &path)
    : QWidget(nullptr, Qt::SplashScreen | Qt::FramelessWindowHint)
    , m_what(what)
    , m_path(path)
{
    s_window = this;
    setWindowTitle(KisProfile::name());
    setAttribute(Qt::WA_ShowWithoutActivating);
    if (what != Page) setCursor(Qt::BusyCursor);

    // the main window's place
    if (!restoreGeometry(QByteArray::fromBase64(windowGroup().readEntry("ko_geometry", QByteArray())))) {
        // as KisMainWindow::initializeGeometry()
        const QRect desk = QApplication::primaryScreen()->availableGeometry();
        QRect r = desk;
        if (desk.width() > 1024) r.setSize(QSize(desk.width() / 3 * 2, desk.height() / 3 * 2));
        r.moveCenter(desk.center());
        setGeometry(r);
    } else if (windowState() & (Qt::WindowMaximized | Qt::WindowFullScreen)) {
        const bool full = windowState() & Qt::WindowFullScreen;
        const QScreen *screen = QGuiApplication::screenAt(geometry().center());
        if (!screen) screen = QApplication::primaryScreen();
        setWindowState(Qt::WindowNoState);
        setGeometry(full ? screen->geometry() : screen->availableGeometry());
    }

    KisStudioStartPage::setStarting(true);
    // the list of file types is made here, before the threads that read the pictures ask for it
    KisMimeDatabase::mimeTypeForSuffix(QStringLiteral("png"));
    if (what == Page) {
        QScreen *screen = QGuiApplication::screenAt(geometry().center());
        m_page = new KisStudioStartPage(nullptr, screen);
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        m_scroller = new QScrollArea(this);
        m_scroller->setFrameShape(QFrame::NoFrame);
        KisStudioStartPage::floatScrollBars(m_scroller);
        m_scroller->setWidgetResizable(true);
        m_scroller->setWidget(m_page);
        layout->addWidget(m_scroller);
    } else if (what == Picture) {
        KisStudioStartPage::pictureOf(m_path, this, [this]() { update(); });
    }
}

KisStartWindow::~KisStartWindow()
{
    KisStudioStartPage::setStarting(false);
}

void KisStartWindow::waitForPictures(int most)
{
    auto ready = [this]() {
        if (m_what == Picture) return !KisStudioStartPage::pictureOf(m_path, nullptr, {}).isNull();
        return !m_page || m_page->isReady();
    };
    QElapsedTimer waited;
    waited.start();
    while (!ready() && waited.elapsed() < most) {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        QThread::msleep(1);
    }
}

void KisStartWindow::open()
{
    waitForPictures(openWait);
    show();
    repaint();
#ifdef Q_OS_WIN
    // the frame skissa.exe has shown until now
    if (HWND frame = FindWindowExW(nullptr, nullptr, L"SkissaStartFrame", QString::number(GetCurrentProcessId()).toStdWString().c_str())) {
        PostMessageW(frame, WM_CLOSE, 0, 0);
    }
#endif
}

void KisStartWindow::keepFrame()
{
#ifdef Q_OS_WIN
    const QString file = KisProfile::configFolder() + QStringLiteral("/start-frame.bmp");
    if (m_what == Nothing) {
        QFile::remove(file);
        QFile::remove(file + QStringLiteral(".txt"));
        return;
    }
    waitForPictures(1000);
    setAttribute(Qt::WA_DontShowOnScreen);
    show();
    // in the screen's own pixels, which Qt counts from the screen's corner; never shown, the native window isn't there
    const QScreen *screen = QGuiApplication::screenAt(geometry().center());
    if (!screen) screen = QApplication::primaryScreen();
    const QPoint corner = screen->geometry().topLeft();
    const QPoint at = corner + (QPointF(geometry().topLeft() - corner) * devicePixelRatioF()).toPoint();
    const QImage frame = grab().toImage().convertToFormat(QImage::Format_RGB888);
    // its place last: a picture without one isn't shown
    QFile::remove(file + QStringLiteral(".txt"));
    if (!frame.save(file, "BMP")) return;
    QFile place(file + QStringLiteral(".txt"));
    if (place.open(QIODevice::WriteOnly)) place.write(QStringLiteral("%1 %2 %3 %4").arg(at.x()).arg(at.y()).arg(frame.width()).arg(frame.height()).toLatin1());
#endif
}

void KisStartWindow::setNote(const QString &note)
{
    if (note == m_note) return;
    m_note = note;
    // over the page's own children too
    auto *shown = findChild<QWidget *>(QStringLiteral("startNote"));
    if (shown) delete shown;
    if (note.isEmpty()) return;

    class Note : public QWidget
    {
    public:
        Note(const QString &text, QWidget *parent)
            : QWidget(parent)
            , m_text(text)
        {
            setObjectName(QStringLiteral("startNote"));
            setAttribute(Qt::WA_TransparentForMouseEvents);
            resize(fontMetrics().horizontalAdvance(text) + 2 * KisModernStyle::space4, fontMetrics().height() + 2 * KisModernStyle::space2);
            move((parent->width() - width()) / 2, parent->height() - height() - 2 * KisModernStyle::space4);
        }

    protected:
        void paintEvent(QPaintEvent *) override
        {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing, true);
            const QRectF all = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
            painter.fillPath(KisModernStyle::squircle(all, all.height() / 2), palette().color(QPalette::Window));
            painter.setPen(palette().color(QPalette::WindowText));
            painter.drawText(rect(), Qt::AlignCenter, m_text);
        }

    private:
        QString m_text;
    };
    auto *made = new Note(note, this);
    made->show();
    made->repaint();
}

KisStudioStartPage *KisStartWindow::pageFor(KisMainWindow *mainWindow)
{
    // asked for before or after stayOver(), and once: another main window has a page of its own
    if (!s_window || !s_window->m_page || s_window->m_given || (s_window->m_mainWindow && s_window->m_mainWindow != mainWindow)) return nullptr;
    s_window->m_given = true;
    s_window->m_mainWindow = mainWindow;
    s_window->m_page->setMainWindow(mainWindow);
    return s_window->m_page;
}

void KisStartWindow::stayOver(KisMainWindow *mainWindow)
{
    if (!s_window || (s_window->m_mainWindow && s_window->m_mainWindow != mainWindow)) return;
    s_window->m_mainWindow = mainWindow;
    // with no place kept, the main window lands a title bar lower than asked: what is on screen already stays put
    if (!mainWindow->isMaximized() && !mainWindow->isFullScreen() && s_window->geometry() != mainWindow->geometry()) {
        mainWindow->setGeometry(s_window->geometry());
        if (s_window->geometry() != mainWindow->geometry()) s_window->setGeometry(mainWindow->geometry());
    }
#ifdef Q_OS_WIN
    // owned by it, so it is over it whatever is shown or activated
    SetWindowLongPtrW(reinterpret_cast<HWND>(s_window->winId()), GWLP_HWNDPARENT, LONG_PTR(mainWindow->winId()));
#endif
}

void KisStartWindow::finish()
{
    if (m_page && m_given && m_mainWindow) {
        auto *scroller = m_mainWindow->findChild<QScrollArea *>(QStringLiteral("studioStartScroller"));
        if (scroller) {
            const int at = m_scroller->verticalScrollBar()->value();
            // what is on screen stays until this window is gone
            setUpdatesEnabled(false);
            m_scroller->takeWidget();
            scroller->setWidget(m_page);
            m_page->show();
            QScrollBar *bar = scroller->verticalScrollBar();
            if (at) QTimer::singleShot(0, bar, [bar, at]() { bar->setValue(at); });
        }
    }
    if (!m_mainWindow) {
        // closed meanwhile
        hide();
        deleteLater();
        return;
    }
    QTimer::singleShot(settleTime, this, [this]() { fade(); });
    // once the event loop runs: it can open a dialog
    QTimer::singleShot(0, qApp, []() { KisStudioStartPage::setStarting(false); });
}

void KisStartWindow::fade()
{
    // what is under it is there to be used
    if (windowHandle()) windowHandle()->setFlag(Qt::WindowTransparentForInput, true);
    auto *fading = new QPropertyAnimation(this, "windowOpacity", this);
    fading->setDuration(KisModernStyle::exitDuration);
    fading->setEasingCurve(KisModernStyle::motionCurve());
    fading->setStartValue(1.0);
    fading->setEndValue(0.0);
    connect(fading, &QPropertyAnimation::finished, this, &QObject::deleteLater);
    fading->start();
}

void KisStartWindow::rememberRoom(QWidget *canvasArea)
{
    if (!canvasArea) return;
    const QMargins taken = KisStudioLayoutParts::canvasInsets(canvasArea);
    KConfigGroup group = windowGroup();
    const QList<int> room {taken.left(), taken.top(), taken.right(), taken.bottom()};
    if (group.readEntry(roomKey, QList<int>()) != room) group.writeEntry(roomKey, room);
}

void KisStartWindow::paintEvent(QPaintEvent *)
{
    if (m_what != Picture) return;
    QPainter painter(this);
    KisConfig cfg(true);
    painter.fillRect(rect(), cfg.canvasBorderColor());
    const QImage picture = KisStudioStartPage::pictureOf(m_path, nullptr, {});
    if (picture.isNull()) return;
    // fitted as the canvas fits an image it opens
    const QList<int> taken = windowGroup().readEntry(roomKey, QList<int>());
    QRectF room(rect());
    if (taken.size() == 4) room.adjust(taken[0], taken[1], -taken[2], -taken[3]);
    const qreal margin = cfg.zoomMarginSize();
    room.adjust(margin, margin, -margin, -margin);
    if (room.width() < 1 || room.height() < 1) return;
    QRectF at(QPointF(), QSizeF(picture.size()).scaled(room.size(), Qt::KeepAspectRatio));
    at.moveCenter(room.center());
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(at, picture);
}

void KisStartWindow::closeEvent(QCloseEvent *event)
{
    // Alt+F4 on it would leave a start with nothing on screen
    event->ignore();
}
