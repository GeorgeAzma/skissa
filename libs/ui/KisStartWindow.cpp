/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "KisStartWindow.h"

#include <QApplication>
#include <QDataStream>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QPainter>
#include <QScreen>
#include <QScrollArea>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <kconfiggroup.h>
#include <ksharedconfig.h>

#include <KisMimeDatabase.h>
#include <KisProfile.h>

#include "KisMainWindow.h"
#include "KisStudioLayoutParts_p.h"
#include "KisStudioStartPage.h"
#include "kis_config.h"

#ifdef Q_OS_WIN
#include "KisStartFrame.h"
#endif

namespace
{

/// How long the frame waits for its pictures: kept ones take a few milliseconds each
constexpr int openWait = 160;

const char *const roomKey = "StudioImageRoom";

/// The main window out of sight
QPointer<KisMainWindow> s_held;
/// How long this start took, for the next one's frame
int s_took = 0;

KConfigGroup windowGroup()
{
    return KSharedConfig::openConfig()->group("MainWindow");
}

#ifdef Q_OS_WIN
/// Out of sight, but shown as far as it and Qt know, so it paints itself. What it owns goes with it.
bool cloak(HWND window, bool on)
{
    using SetAttribute = HRESULT(WINAPI *)(HWND, DWORD, LPCVOID, DWORD);
    static HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    static auto setAttribute = dwm ? reinterpret_cast<SetAttribute>(reinterpret_cast<void *>(GetProcAddress(dwm, "DwmSetWindowAttribute"))) : nullptr;
    constexpr DWORD cloakAttribute = 13; // DWMWA_CLOAK
    const BOOL value = on;
    return setAttribute && SUCCEEDED(setAttribute(window, cloakAttribute, &value, sizeof(value)));
}

int sinceProcessStart()
{
    FILETIME created, exited, kernel, user, now;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return 0;
    GetSystemTimeAsFileTime(&now);
    auto value = [](const FILETIME &time) { return qint64(quint64(time.dwHighDateTime) << 32 | time.dwLowDateTime); };
    return int((value(now) - value(created)) / 10000);
}
#endif

/// A dialog while the main window is out of sight would be too: whatever asks something ends the start
class Asked : public QObject
{
public:
    using QObject::QObject;

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Show && watched->isWidgetType()) {
            auto *widget = static_cast<QWidget *>(watched);
            if (widget->isWindow() && (widget->windowType() == Qt::Dialog || widget->windowType() == Qt::Sheet)) KisStartWindow::reveal();
        }
        return false;
    }
};
QPointer<Asked> s_asked;

} // namespace

KisStartWindow::KisStartWindow(What what, const QString &path)
    : QWidget(nullptr, Qt::SplashScreen | Qt::FramelessWindowHint)
    , m_what(what)
    , m_path(path)
{
    setAttribute(Qt::WA_DontShowOnScreen);

    // the main window's place
    if (!restorePlace(this, QByteArray::fromBase64(windowGroup().readEntry("ko_geometry", QByteArray())))) {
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
        m_page = new KisStudioStartPage(nullptr, QGuiApplication::screenAt(geometry().center()));
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        auto *scroller = new QScrollArea(this);
        scroller->setFrameShape(QFrame::NoFrame);
        KisStudioStartPage::floatScrollBars(scroller);
        scroller->setWidgetResizable(true);
        scroller->setWidget(m_page);
        layout->addWidget(scroller);
    }
}

KisStartWindow::~KisStartWindow()
{
    KisStudioStartPage::setStarting(false);
}

QImage KisStartWindow::picture(int wait)
{
    auto ready = [this]() {
        if (m_what == Picture) return !KisStudioStartPage::pictureOf(m_path, nullptr, {}).isNull();
        return !m_page || m_page->isReady();
    };
    QElapsedTimer waited;
    waited.start();
    while (!ready() && waited.elapsed() < wait) {
        QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        QThread::msleep(1);
    }
    show();
    // what was hidden meanwhile leaves no gap
    QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
    return grab().toImage();
}

QPoint KisStartWindow::corner() const
{
    // Qt counts a screen's points from its corner, which stays in the screen's own pixels
    const QScreen *screen = QGuiApplication::screenAt(geometry().center());
    if (!screen) screen = QApplication::primaryScreen();
    const QPoint from = screen->geometry().topLeft();
    return from + (QPointF(geometry().topLeft() - from) * devicePixelRatioF()).toPoint();
}

bool KisStartWindow::isShown()
{
#ifdef Q_OS_WIN
    return KisStartFrame::current();
#else
    return false;
#endif
}

void KisStartWindow::open()
{
#ifdef Q_OS_WIN
    const QImage shown = picture(openWait).convertToFormat(QImage::Format_RGB32);
    KisStartFrame::Look look;
    look.x = corner().x();
    look.y = corner().y();
    look.width = shown.width();
    look.height = shown.height();
    look.pixels.reserve(size_t(look.width) * look.height);
    for (int y = 0; y < look.height; y++) {
        const QRgb *line = reinterpret_cast<const QRgb *>(shown.constScanLine(y));
        look.pixels.insert(look.pixels.end(), line, line + look.width);
    }
    KisStartFrame::show(std::move(look));
#endif
}

void KisStartWindow::keep()
{
#ifdef Q_OS_WIN
    const QString file = KisProfile::configFolder() + QStringLiteral("/start-frame.bmp");
    // its place last: a picture without one isn't shown
    QFile::remove(file + QStringLiteral(".txt"));
    if (m_what == Nothing) {
        QFile::remove(file);
        return;
    }
    const QImage frame = picture(1000).convertToFormat(QImage::Format_RGB888);
    if (!frame.save(file, "BMP")) return;
    QFile place(file + QStringLiteral(".txt"));
    if (!place.open(QIODevice::WriteOnly)) return;
    // a first start, or one with a question in it, says nothing about the next
    const int expected = s_took > 0 && s_took < 8000 ? s_took : 2500;
    place.write(QStringLiteral("%1 %2 %3 %4 %5").arg(corner().x()).arg(corner().y()).arg(frame.width()).arg(frame.height()).arg(expected).toLatin1());
#endif
}

void KisStartWindow::hold(KisMainWindow *mainWindow)
{
#ifdef Q_OS_WIN
    if (s_held || !isShown() || !cloak(reinterpret_cast<HWND>(mainWindow->winId()), true)) return;
    s_held = mainWindow;
    // the frame stays the window in use until then
    mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, true);
    s_asked = new Asked(qApp);
    qApp->installEventFilter(s_asked);
#else
    Q_UNUSED(mainWindow);
#endif
}

void KisStartWindow::reveal()
{
#ifdef Q_OS_WIN
    delete s_asked;
    if (!s_took) s_took = sinceProcessStart();
    HWND frame = KisStartFrame::current();
    KisMainWindow *mainWindow = s_held;
    s_held = nullptr;
    if (mainWindow) {
        mainWindow->setAttribute(Qt::WA_ShowWithoutActivating, false);
        HWND window = reinterpret_cast<HWND>(mainWindow->winId());
        const int done = frame ? KisStartFrame::inquire(frame) : 0;
        RECT place;
        if ((done & KisStartFrame::Moved) && GetWindowRect(frame, &place)) {
            SetWindowPos(window, nullptr, place.left, place.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if (done & KisStartFrame::Closed) {
            KisStartFrame::finish(frame);
            // still out of sight: closed before it was there
            QTimer::singleShot(0, mainWindow, [mainWindow, window]() {
                if (!mainWindow->close()) cloak(window, false);
            });
            return;
        }
        // right under the frame, and in use if that was: not over a window turned to meanwhile
        const bool inUse = !frame || GetForegroundWindow() == frame;
        if (frame) SetWindowPos(window, frame, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
        cloak(window, false);
        if (inUse) {
            SetForegroundWindow(window);
            if (frame) SetWindowPos(frame, HWND_TOP, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOMOVE | SWP_NOACTIVATE);
        }
    }
    if (frame) KisStartFrame::finish(frame);
#endif
}

bool KisStartWindow::restorePlace(QWidget *window, const QByteArray &kept)
{
    // as QWidget::saveGeometry() writes it since Qt 5.4
    QDataStream from(kept);
    from.setVersion(QDataStream::Qt_4_0);
    quint32 magic = 0;
    quint16 major = 0, minor = 0;
    QRect frame, normal;
    qint32 number = 0, screenWidth = 0;
    quint8 maximized = 0, fullScreen = 0;
    from >> magic >> major >> minor >> frame >> normal >> number >> maximized >> fullScreen >> screenWidth;
    const QScreen *screen = QGuiApplication::screens().value(number, QGuiApplication::primaryScreen());
    if (from.status() != QDataStream::Ok || magic != 0x1D9D0CB || major != 3 || screenWidth <= 0 || !normal.isValid() || !screen
        || screen->geometry().width() == screenWidth) {
        return window->restoreGeometry(kept);
    }
    // a screen's corner stays where it is, whatever its scale
    const qreal scale = qreal(screen->geometry().width()) / screenWidth;
    const QPointF corner = screen->geometry().topLeft();
    const QRect place = QRectF(corner + (normal.topLeft() - corner) * scale, QSizeF(normal.size()) * scale).toRect();
    if (!screen->geometry().intersects(place)) return false;
    window->setGeometry(place);
    if (maximized || fullScreen) window->setWindowState(window->windowState() | (fullScreen ? Qt::WindowFullScreen : Qt::WindowMaximized));
    return true;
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
