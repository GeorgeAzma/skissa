/*
 *  SPDX-FileCopyrightText: 2019 Shi Yan <billconan@gmail.net>
 *  SPDX-FileCopyrightText: 2020 Dmitrii Utkin <loentar@gmail.com>
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: LGPL-2.1-only
 */

#include "recorderdocker_dock.h"
#include <KisLanczos.h>

#include <KisValueSteps.h>
#include "recorder_config.h"
#include "recorder_writer.h"
#include "recorder_const.h"
#include "recorder_snapshots_scanner.h"
#include "recorder_export.h"
#include "recorder_export_settings.h"
#include "recorder_export_config.h"
#include "recorder_export_preprocessor.h"

#include <klocalizedstring.h>
#include <kis_action_registry.h>
#include <kis_canvas2.h>
#include <kis_icon_utils.h>
#include <kis_statusbar.h>
#include <KisDocument.h>
#include <kis_config.h>
#include <KisModernStyle.h>
#include <KisSentenceCase.h>
#include <KisViewManager.h>
#include <KoDocumentInfo.h>
#include <kactioncollection.h>
#include <KisPart.h>
#include "KisMainWindow.h"
#include "KoFileDialog.h"
#ifndef Q_OS_ANDROID
#include "animation/KisFFMpegWrapper.h"
#endif

#include <QAbstractButton>
#include <QActionGroup>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QStyleOptionButton>
#include <QStylePainter>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <QtConcurrentRun>

#include <algorithm>
#include <functional>

#ifdef Q_OS_ANDROID
#include <QFile>
#include <QThreadPool>
#endif

namespace
{
const QString keyActionRecordToggle = "recorder_record_toggle";
const QString keyActionExport = "recorder_export";

const QString activeColorGreen(" color='#5cab25'");
const QString inactiveColorGreen(" color='#b4e196'");
const QString activeColorOrange(" color='#ca8f14'");
const QString inactiveColorOrange(" color='#ffe5af'");
const QString activeColorRed(" color='#da4453'");
const QString inactiveColorRed(" color='#f2c4c9'");
const QString inactiveColorGray(" color='#3e3e3e'");

const QColor recordRed(0xe5, 0x48, 0x4d);

QColor inkOf(const QWidget *widget, qreal alpha)
{
    QColor ink = widget->palette().color(QPalette::WindowText);
    ink.setAlphaF(alpha);
    return ink;
}

/**
 * The recording itself: the latest frame, or an earlier one while the time line is dragged. Over the overview
 * (its "studioOverlay" property) it shows only while looking back.
 */
class TimelapseView : public QWidget
{
public:
    explicit TimelapseView(QWidget *parent)
        : QWidget(parent)
    {
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        QObject::connect(&m_decoding, &QFutureWatcher<Decoded>::finished, this, [this]() {
            const Decoded decoded = m_decoding.result();
            // unreadable (still being written): not tried again until a newer frame comes
            if (decoded.full.isEmpty()) return;
            const QString path = m_decodingPath;
            m_decodingPath.clear();
            const int index = m_frames.size() - 1;
            // kept only while it is still the latest, read at the size shown now: otherwise read again at the next paint
            if (index >= 0 && m_frames[index] == path && m_decodingSize == (QSizeF(size()) * devicePixelRatioF()).toSize()) {
                keep(index, decoded);
            }
            update();
        });
    }

    void setFrames(const QStringList &frames)
    {
        if (frames == m_frames) return;
        const QString last = m_frames.isEmpty() ? QString() : m_frames.last();
        m_frames = frames;
        if (m_index >= m_frames.size()) m_index = -1;
        if (m_frames.isEmpty() || m_frames.last() != last) m_cache.clear();
        // its height follows the frames' shape (set when one is read), not their number
        update();
    }

    /// The frame shown; -1 is the latest
    void setIndex(int index)
    {
        m_index = index < 0 || index >= m_frames.size() ? -1 : index;
        if (overlay()) setVisible(m_index >= 0);
        update();
    }

    bool hasHeightForWidth() const override { return true; }

    int heightForWidth(int width) const override
    {
        const QSize frame = m_aspect.isEmpty() ? QSize(3, 2) : m_aspect;
        return qBound(80, width * frame.height() / qMax(1, frame.width()), 320);
    }

    QSize sizeHint() const override { return QSize(260, heightForWidth(260)); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF tile = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const QPainterPath shape = KisModernStyle::squircle(tile, overlay() ? KisModernStyle::cornerRadius : KisModernStyle::cardRadius);
        if (!overlay()) painter.fillPath(shape, inkOf(this, 0.06));

        if (m_frames.isEmpty()) {
            if (overlay()) return;
            // nothing yet: the record mark, faintly
            painter.setPen(QPen(inkOf(this, 0.18), 2));
            painter.setBrush(Qt::NoBrush);
            const QPointF center = tile.center();
            painter.drawEllipse(center, 16, 16);
            painter.setPen(Qt::NoPen);
            painter.setBrush(inkOf(this, 0.18));
            painter.drawEllipse(center, 7, 7);
            return;
        }

        const QImage frame = frameAt(shown());
        if (frame.isNull()) return;
        const QSizeF size = QSizeF(frame.size()) / frame.devicePixelRatioF();
        QRectF target(QPointF(), size.scaled(tile.size(), Qt::KeepAspectRatio));
        target.moveCenter(tile.center());
        painter.setClipPath(overlay() ? KisModernStyle::squircle(target, KisModernStyle::cornerRadius) : shape);
        KisLanczos::draw(painter, target, frame);
    }

    void resizeEvent(QResizeEvent *) override { m_cache.clear(); }

private:
    bool overlay() const { return property("studioOverlay").toBool(); }

    int shown() const { return m_index < 0 ? m_frames.size() - 1 : m_index; }

    struct Decoded {
        QImage image;
        QSize full;
    };

    /// \p path read at \p shown device pixels at most
    static Decoded decode(const QString &path, const QSize &shown, qreal ratio)
    {
        Decoded decoded;
        QImageReader reader(path);
        decoded.full = reader.size();
        if (decoded.full.isEmpty()) return decoded;
        reader.setScaledSize(decoded.full.scaled(shown, Qt::KeepAspectRatio).boundedTo(decoded.full));
        decoded.image = reader.read();
        decoded.image.setDevicePixelRatio(ratio);
        return decoded;
    }

    void keep(int index, const Decoded &decoded)
    {
        if (m_aspect != decoded.full) {
            m_aspect = decoded.full;
            updateGeometry();
        }
        if (m_cache.size() > 6) m_cache.clear();
        m_cache.insert(index, decoded.image);
        m_last = decoded.image;
    }

    /// The frame, decoded at the size it is shown (the last few kept).
    QImage frameAt(int index)
    {
        auto it = m_cache.constFind(index);
        if (it != m_cache.constEnd()) return *it;
        const qreal ratio = devicePixelRatioF();
        const QSize shown = (QSizeF(size()) * ratio).toSize();
        if (m_index < 0 && !m_last.isNull()) {
            // a newer frame while recording: read off the window's thread, the one before shown meanwhile
            const QString path = m_frames[index];
            if (path != m_decodingPath) {
                m_decodingPath = path;
                m_decodingSize = shown;
                m_decoding.setFuture(QtConcurrent::run(&TimelapseView::decode, path, shown, ratio));
            }
            return m_last;
        }
        const Decoded decoded = decode(m_frames[index], shown, ratio);
        if (decoded.full.isEmpty()) return QImage();
        keep(index, decoded);
        return decoded.image;
    }

    QStringList m_frames;
    /// The frame shown; -1 follows the latest.
    int m_index {-1};
    QHash<int, QImage> m_cache;
    QSize m_aspect;
    /// The frame last decoded, shown while a newer one is read
    QImage m_last;
    QFutureWatcher<Decoded> m_decoding;
    QString m_decodingPath;
    QSize m_decodingSize;
};

/// The recording from its first stroke to now: dragging along it shows the picture as it was then, letting go
/// comes back to now.
class TimeLine : public QWidget
{
public:
    std::function<void(int)> showing;

    explicit TimeLine(QWidget *parent)
        : QWidget(parent)
    {
        setFixedHeight(24);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setCursor(Qt::SizeHorCursor);
    }

    void setCount(int count)
    {
        m_count = count;
        if (m_index >= m_count) m_index = -1;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF track = this->track();
        painter.setPen(Qt::NoPen);
        painter.setBrush(inkOf(this, underMouse() || m_index >= 0 ? 0.16 : 0.10));
        painter.drawRoundedRect(track.adjusted(0, -2, 0, 2), 3, 3);
        const qreal share = m_index < 0 || m_count < 2 ? 1.0 : qreal(m_index) / (m_count - 1);
        QRectF done = track.adjusted(0, -2, 0, 2);
        done.setWidth(track.width() * share);
        painter.setBrush(inkOf(this, 0.35));
        painter.drawRoundedRect(done, 3, 3);
        painter.setBrush(palette().color(QPalette::WindowText));
        painter.drawEllipse(QPointF(track.left() + track.width() * share, track.center().y()), 6, 6);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || m_count < 2) return;
        m_dragging = true;
        scrubTo(event->pos().x());
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (m_dragging) scrubTo(event->pos().x());
    }

    void mouseReleaseEvent(QMouseEvent *) override
    {
        if (!m_dragging) return;
        m_dragging = false;
        m_index = -1;
        if (showing) showing(-1);
        update();
    }

    void enterEvent(QEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }

private:
    QRectF track() const { return QRectF(7, height() / 2.0 - 1, qMax(1, width() - 14), 2); }

    void scrubTo(int x)
    {
        const QRectF track = this->track();
        const qreal share = qBound<qreal>(0, (x - track.left()) / track.width(), 1);
        const int index = qRound(share * (m_count - 1));
        if (index == m_index) return;
        m_index = index;
        if (showing) showing(index);
        update();
    }

    int m_count {0};
    int m_index {-1};
    bool m_dragging {false};
};

/// Calls \p shown when the widget it watches is shown
class OnShow : public QObject
{
public:
    OnShow(QWidget *watched, std::function<void()> shown)
        : QObject(watched)
        , m_shown(std::move(shown))
    {
        watched->installEventFilter(this);
    }

    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::Show) m_shown();
        return false;
    }

private:
    std::function<void()> m_shown;
};

/// The round record button: a red dot to record, a red square to stop; while frames are taken, it glows.
class RecordButton : public QAbstractButton
{
public:
    explicit RecordButton(QWidget *parent)
        : QAbstractButton(parent)
    {
        setCheckable(true);
        setFixedSize(32, 32);
        setCursor(Qt::PointingHandCursor);
    }

    void setActive(bool active)
    {
        m_active = active;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF ring = QRectF(rect()).adjusted(2, 2, -2, -2);
        QColor rim = isChecked() ? recordRed : inkOf(this, underMouse() ? 0.45 : 0.28);
        if (!isEnabled()) rim = inkOf(this, 0.12);
        if (isChecked() && m_active) {
            QColor glow = recordRed;
            glow.setAlphaF(0.25);
            painter.setPen(Qt::NoPen);
            painter.setBrush(glow);
            painter.drawEllipse(ring);
        }
        painter.setPen(QPen(rim, 2));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(ring.adjusted(1, 1, -1, -1));
        painter.setPen(Qt::NoPen);
        painter.setBrush(isEnabled() ? recordRed : inkOf(this, 0.18));
        const QPointF c = ring.center();
        if (isChecked()) {
            // a pause: turning it off keeps the recording, and on again goes on with it
            painter.drawPath(KisModernStyle::squircle(QRectF(c - QPointF(5, 5.5), QSizeF(3.6, 11)), 1.5));
            painter.drawPath(KisModernStyle::squircle(QRectF(c + QPointF(1.4, -5.5), QSizeF(3.6, 11)), 1.5));
        } else {
            painter.drawEllipse(c, 7, 7);
        }
    }

    void enterEvent(QEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }

private:
    bool m_active {false};
};

/// The video's length, dragged sideways; right click goes back to the default.
class LengthValue : public QWidget
{
public:
    std::function<void(int)> changed;

    explicit LengthValue(QWidget *parent)
        : QWidget(parent)
    {
        setCursor(Qt::SizeHorCursor);
        setToolTip(i18nc("@info:tooltip", "How long the whole time-lapse plays"));
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }

    void setSeconds(int seconds)
    {
        m_seconds = qBound(minimum, seconds, maximum);
        update();
    }

    int seconds() const { return m_seconds; }

    QSize sizeHint() const override
    {
        const QFontMetrics metrics(font());
        return QSize(metrics.horizontalAdvance(QStringLiteral("888 s")) + 2 * KisModernStyle::space2, 28);
    }

    static constexpr int minimum = 5;
    static constexpr int maximum = 300;
    static constexpr int standard = 30;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.setPen(Qt::NoPen);
        painter.setBrush(inkOf(this, underMouse() || m_pressed ? 0.12 : 0.07));
        painter.drawPath(KisModernStyle::squircle(box, KisModernStyle::cornerRadius));
        QFont font = this->font();
        painter.setFont(font);
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(box, Qt::AlignCenter, i18nc("a length in seconds, as short as possible", "%1 s", m_seconds));
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::RightButton) {
            set(standard);
            return;
        }
        m_pressed = event->button() == Qt::LeftButton;
        m_pressX = event->pos().x();
        m_pressSeconds = m_seconds;
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_pressed) return;
        // a length by ratios, as sizes are dragged; Shift is finer
        const qreal fine = event->modifiers() & Qt::ShiftModifier ? KisValueSteps::fine : 1.0;
        set(qRound(KisValueSteps::draggedBy(m_pressSeconds, (event->pos().x() - m_pressX) * fine, 0, true, 1)));
    }

    void mouseReleaseEvent(QMouseEvent *) override
    {
        m_pressed = false;
        update();
    }

    void wheelEvent(QWheelEvent *event) override
    {
        // by ratios too; a notch always moves it
        const int steps = KisModernStyle::wheelSteps(event, this);
        if (steps) {
            const int next = qRound(KisValueSteps::turnedBy(m_seconds, steps, 0, true, 1));
            set(next != m_seconds ? next : m_seconds + (steps > 0 ? 1 : -1));
        }
        event->accept();
    }

    void enterEvent(QEvent *) override { update(); }
    void leaveEvent(QEvent *) override { update(); }

private:
    void set(int seconds)
    {
        seconds = qBound(minimum, seconds, maximum);
        if (seconds == m_seconds) return;
        m_seconds = seconds;
        update();
        if (changed) changed(seconds);
    }

    int m_seconds {standard};
    bool m_pressed {false};
    int m_pressX {0};
    int m_pressSeconds {0};
};

/// The export button, filling as the video is encoded.
/// Save: a click saves in the usual format; its chevron or a right-click lists the formats
class ExportButton : public QPushButton
{
public:
    using QPushButton::QPushButton;

    /// Lists the formats under the button
    std::function<void()> menuRequested;

    void setProgress(qreal progress)
    {
        m_progress = progress;
        update();
    }

    QSize sizeHint() const override
    {
        return QPushButton::sizeHint() + QSize(chevronWidth, 0);
    }

protected:
    static constexpr int chevronWidth = 14;

    QRect chevronRect() const
    {
        return QRect(width() - chevronWidth - KisModernStyle::space1, 0, chevronWidth, height());
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (menuRequested && isEnabled()
            && (event->button() == Qt::RightButton || (event->button() == Qt::LeftButton && chevronRect().contains(event->pos())))) {
            menuRequested();
            event->accept();
            return;
        }
        QPushButton::mousePressEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QStylePainter painter(this);
        QStyleOptionButton option;
        initStyleOption(&option);
        const QString text = option.text;
        option.text.clear();
        painter.drawControl(QStyle::CE_PushButton, option);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QColor ink = palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::ButtonText);
        QRect textRect = rect().adjusted(KisModernStyle::space2, 0, -chevronWidth - KisModernStyle::space1, 0);
        painter.setPen(ink);
        painter.drawText(textRect, Qt::AlignCenter, text);
        if (menuRequested) {
            const QPointF c = QRectF(chevronRect()).center();
            painter.setPen(QPen(KisModernStyle::secondaryInk(ink), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPolyline(QPolygonF({c + QPointF(-3.5, -1.5), c + QPointF(0, 2), c + QPointF(3.5, -1.5)}));
        }
        if (m_progress <= 0) return;
        QRectF bar = QRectF(rect()).adjusted(3, height() - 5, -3, -2);
        bar.setWidth(bar.width() * qMin<qreal>(1, m_progress));
        painter.setPen(Qt::NoPen);
        painter.setBrush(palette().color(QPalette::Highlight));
        painter.drawRoundedRect(bar, 1.5, 1.5);
    }

private:
    qreal m_progress {0};
};

/// The format that saves frames, which has no profile
constexpr int framesProfile = -1;
constexpr int gifProfile = 1;

/// Where the profiles of RecorderExportConfig keep each format.
struct VideoFormat {
    QString name;
    int profile;
    /// What it is good for
    QString toolTip;
};

const QVector<VideoFormat> &videoFormats()
{
    static const QVector<VideoFormat> formats = {
        {QStringLiteral("MP4"), 0, i18nc("@info:tooltip video format", "Plays anywhere")},
        {QStringLiteral("GIF"), gifProfile, i18nc("@info:tooltip video format", "Loops in chats, in large files")},
        {i18nc("time-lapse saved as pictures", "Frames"), framesProfile, i18nc("@info:tooltip time-lapse format", "Saves each frame as a picture in a folder")}};
    return formats;
}

/// The time-lapse saved as its frames, not as a video: kept apart from Krita's profile index, which picks a video
bool savesFrames()
{
    return KisConfig(true).readEntry<bool>(QStringLiteral("StudioTimelapseFrames"), false);
}

#ifndef Q_OS_ANDROID
/// What ffmpeg is asked to make of the frames
struct VideoJob {
    QString inputDirectory;
    QString extension;
    int frames = 0;
    /// the seconds the painting itself takes, between the stills
    int paintingSeconds = 1;
    int fps = 30;
    QSize size;
    /// the finished picture shown first, for a moment, then dissolving into the blank start
    bool intro = true;
    int endSeconds = 0;
    bool gif = false;
    QString encoder;
};

/// How long the finished picture is shown first, and how long it dissolves into the painting
constexpr qreal introSeconds = 1.0;
constexpr qreal dissolveSeconds = 0.4;

/// ffmpeg's arguments for a video of the frames: the painting at exactly the chosen length, the finished picture
/// held at its start and end, colors as the image shows them
QStringList videoArguments(const VideoJob &job)
{
    const QString width = QString::number(job.size.width());
    const QString height = QString::number(job.size.height());
    const QString fps = QString::number(job.fps);
    // frames of another size (the image was resized) are fitted and centered
    const QString fit = QStringLiteral("scale=%1:%2:force_original_aspect_ratio=decrease:flags=lanczos:eval=frame,"
                                       "pad=%1:%2:(ow-iw)/2:(oh-ih)/2:eval=frame,setsar=1").arg(width, height);
    const auto still = [&](const QString &in, qreal seconds, const QString &out) {
        return QStringLiteral("[%1]tpad=stop_mode=clone:stop_duration=%2,setpts=PTS-STARTPTS,fps=%3[%4];").arg(in).arg(seconds).arg(fps, out);
    };

    QString graph = QStringLiteral("[1]%1,split=%2[intro0][end0]%3;").arg(fit).arg(job.gif ? 3 : 2).arg(job.gif ? QStringLiteral("[palette0]") : QString());
    graph += QStringLiteral("[0]fps=%1,%2[main];").arg(fps, fit);
    graph += still(QStringLiteral("end0"), job.endSeconds, QStringLiteral("end"));
    if (job.intro) {
        graph += still(QStringLiteral("intro0"), introSeconds + dissolveSeconds, QStringLiteral("intro"));
        graph += QStringLiteral("[intro][main]xfade=transition=fade:duration=%1:offset=%2[painting];").arg(dissolveSeconds).arg(introSeconds);
    } else {
        graph += QStringLiteral("[intro0]nullsink;[main]null[painting];");
    }
    graph += QStringLiteral("[painting][end]concat=n=2");
    if (job.gif) {
        // the colors from the finished picture alone: they are nearly all the painting's, and nothing waits for the
        // whole video to be read before the first frame is written
        graph += QStringLiteral("[all];[palette0]palettegen=stats_mode=full[palette];[all][palette]paletteuse=diff_mode=rectangle");
    } else {
        // the matrix players assume for video, so colors come out as painted
        graph += QStringLiteral(",scale=out_color_matrix=bt709:out_range=tv,format=yuv420p");
    }

    const QString frames = job.inputDirectory + QStringLiteral("%07d.") + job.extension;
    // frames of another size go through the same graph, not a new one
    QStringList args = {QStringLiteral("-reinit_filter"), QStringLiteral("0"),
                        QStringLiteral("-framerate"), QStringLiteral("%1/%2").arg(job.frames).arg(job.paintingSeconds),
                        QStringLiteral("-i"), frames,
                        QStringLiteral("-framerate"), fps, QStringLiteral("-start_number"), QString::number(job.frames - 1),
                        QStringLiteral("-i"), frames,
                        QStringLiteral("-filter_complex"), graph,
                        QStringLiteral("-stats"), QStringLiteral("-loglevel"), QStringLiteral("error")};
    if (job.gif) return args;
    if (job.encoder == QLatin1String("libx264")) {
        args << QStringLiteral("-c:v") << job.encoder << QStringLiteral("-crf") << QStringLiteral("16") << QStringLiteral("-preset") << QStringLiteral("slow");
    } else {
        // OpenH264 has no quality setting and aims at 0.2 Mbit/s unless told: ample bits, which still frames don't use
        const qint64 bitrate = qint64(job.size.width()) * job.size.height() * job.fps * 2 / 5;
        args << QStringLiteral("-c:v") << job.encoder << QStringLiteral("-profile:v") << QStringLiteral("high") << QStringLiteral("-coder")
             << QStringLiteral("cabac") << QStringLiteral("-b:v") << QString::number(bitrate);
    }
    args << QStringLiteral("-colorspace") << QStringLiteral("bt709") << QStringLiteral("-color_primaries") << QStringLiteral("bt709")
         << QStringLiteral("-color_trc") << QStringLiteral("bt709") << QStringLiteral("-movflags") << QStringLiteral("+faststart");
    return args;
}
#endif

/// A kept recording in the Recordings menu: its last frame, when, how big; a click shows it in its folder, the bin throws it away
class RecordingRow : public QWidget
{
public:
    RecordingRow(const SnapshotDirInfo &info, QMenu *menu)
        : QWidget(menu)
        , m_info(info)
    {
        setAttribute(Qt::WA_Hover);
        setMouseTracking(true);
        setFixedHeight(44);
        setMinimumWidth(240);
        QImageReader reader(info.thumbnail);
        const QImage frame = reader.read();
        if (!frame.isNull()) m_picture = KisLanczos::scaled(frame, QSize(56, 36) * devicePixelRatioF(), Qt::KeepAspectRatio);
        m_picture.setDevicePixelRatio(devicePixelRatioF());
        m_bin = new QToolButton(this);
        m_bin->setAutoRaise(true);
        m_bin->setFocusPolicy(Qt::NoFocus);
        m_bin->setIcon(KisIconUtils::loadIcon(QStringLiteral("edit-delete")));
        m_bin->setIconSize(QSize(16, 16));
        m_bin->setFixedSize(28, 28);
        m_bin->setToolTip(i18nc("@info:tooltip a kept time-lapse recording", "Delete"));
        m_bin->hide();
        QObject::connect(m_bin, &QToolButton::clicked, this, [this]() {
            // the recycle bin keeps it, to be had back
            if (!QFile::moveToTrash(m_info.path)) QDir(m_info.path).removeRecursively();
            setEnabled(false);
            hide();
            if (QMenu *menu = qobject_cast<QMenu *>(parentWidget())) menu->adjustSize();
        });
    }

protected:
    void resizeEvent(QResizeEvent *) override
    {
        m_bin->move(width() - KisModernStyle::space1 - m_bin->width() - 2, (height() - m_bin->height()) / 2);
    }

    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave) {
            m_bin->setVisible(event->type() == QEvent::HoverEnter);
            update();
        }
        return QWidget::event(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton || !rect().contains(event->pos())) return;
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_info.path));
        if (QMenu *menu = qobject_cast<QMenu *>(parentWidget())) menu->close();
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QColor ink = palette().color(QPalette::Text);
        const QRectF box = QRectF(rect()).adjusted(KisModernStyle::space1, 1, -KisModernStyle::space1, -1);
        if (underMouse()) {
            QColor hover = ink;
            hover.setAlphaF(0.08);
            painter.fillPath(KisModernStyle::squircle(box, KisModernStyle::cornerRadius), hover);
        }
        const QRectF picture(box.left() + KisModernStyle::space2, box.center().y() - 18, 56, 36);
        if (!m_picture.isNull()) {
            const QSizeF size = QSizeF(m_picture.size()) / m_picture.devicePixelRatio();
            const QRectF shown(picture.center() - QPointF(size.width(), size.height()) / 2, size);
            painter.save();
            painter.setClipPath(KisModernStyle::squircle(shown, KisModernStyle::hairline + 1));
            painter.drawImage(shown, m_picture);
            painter.restore();
        }
        const QRectF text = box.adjusted(picture.right() - box.left() + KisModernStyle::space3, 0, -(underMouse() ? 36 : KisModernStyle::space2), 0);
        painter.setPen(ink);
        painter.drawText(text, Qt::AlignLeft | Qt::AlignVCenter, QLocale().toString(m_info.dateTime, QLocale::ShortFormat));
        painter.setPen(KisModernStyle::secondaryInk(ink));
        painter.drawText(text, Qt::AlignRight | Qt::AlignVCenter, QLocale().formattedDataSize(qint64(m_info.size), 1));
    }

private:
    SnapshotDirInfo m_info;
    QImage m_picture;
    QToolButton *m_bin {nullptr};
};

} // namespace


class RecorderDockerDock::Private
{
public:
    RecorderDockerDock *const q;
    QPointer<KisCanvas2> canvas;
    RecorderWriterManager writer;

    QAction *recordToggleAction = nullptr;
    QAction *exportAction = nullptr;

    TimelapseView *view = nullptr;
    RecordButton *recordButton = nullptr;
    QWidget *controls = nullptr;
    TimeLine *timeLine = nullptr;
    /// "Record time-lapse", or what is being recorded, until there is a recording to drag along
    QLabel *recordLabel = nullptr;
    /// How many strokes, the video's length and Save, once there is a recording
    QWidget *result = nullptr;
    QLabel *strokes = nullptr;
    QActionGroup *formatActions = nullptr;
    LengthValue *lengthValue = nullptr;
    ExportButton *exportButton = nullptr;
    QToolButton *menuButton = nullptr;
    QTimer framesTimer;
    QTimer showTimer;
    int frameCount = 0;
    /// The frames being listed, and whether to list them again once done
    QFutureWatcher<QStringList> listing;
    bool listAgain = false;

    QString snapshotDirectory;
    QString prefix;
    QString outputDirectory;
    double captureInterval = 0.;
    RecorderFormat format = RecorderFormat::JPEG;
    int quality = 0;
    int compression = 0;
    int resolution = 0;
    bool realTimeCaptureMode = false;
    bool recordIsolateLayerMode = false;
    bool recordAutomatically = false;
    bool paused = true;
#ifdef Q_OS_ANDROID
    bool internalMoveInProgress{false};
#else
    QScopedPointer<KisFFMpegWrapper> exporter;
    /// The seconds the painting takes in the video, between the stills at its start and end
    int paintingSeconds {1};
    /// frames a second of the video being made
    int outFps {30};
    QString exportedFile;
#endif
    /// The frames are being copied into a folder
    bool copyingFrames {false};
    QTimer pausedTimer;
    QTimer warningTimer;

    QLabel* statusBarLabel;
    QLabel* statusBarWarningLabel;

    QMap<QString, bool> enabledIds;

    Private(const RecorderExportSettings &es, RecorderDockerDock *q_ptr)
        : q(q_ptr)
        , writer(es)
        , statusBarLabel(new QLabel())
        , statusBarWarningLabel(new QLabel())
    {
        updateRecIndicator();
        statusBarWarningLabel->setPixmap(KisIconUtils::loadIcon("warning").pixmap(16, 16));
        statusBarWarningLabel->hide();
        warningTimer.setInterval(10000);
        warningTimer.setSingleShot(true);
        pausedTimer.setSingleShot(true);
        connect(&warningTimer, SIGNAL(timeout()), q, SLOT(onWarningTimeout()));
        connect(&pausedTimer, SIGNAL(timeout()), q, SLOT(onPausedTimeout()));
    }

    // For technical reasons recorder can not capture an image that is larger than 2^31 - 1 bytes in size, It is also
    // kinda absurd that you'd even want to do it, so we just shouldn't support it
    bool canRecord()
    {
        QSize imageSize = canvas->image()->size();

        // We always convert to RGBA8, so can assume 4 bytes/pixel
        quint64 totalSize = (quint64)imageSize.width() * (quint64)imageSize.height() * 4;

        return totalSize <= 2147483647;
    }

    void loadSettings()
    {
        RecorderConfig config(true);
        snapshotDirectory = config.snapshotDirectory();
#ifdef Q_OS_ANDROID
        fixInternalSnapshotDirectory();
#endif
        // a frame for each step: long thinking shows nothing, a quick run of strokes shows each one
        captureInterval = 0;
        format = config.format();
        // frames are what the video is made from: JPEG's blocks show at less
        quality = qMax(92, config.quality());
        compression = config.compression();
        writer.recorderThreads.set(config.threads());
        realTimeCaptureMode = config.realTimeCaptureMode();
        if (realTimeCaptureMode) {
            q->exportSettings->lockFps = true;
            q->exportSettings->realTimeCaptureModeWasSet = true;
        }
        recordIsolateLayerMode = config.recordIsolateLayerMode();
        recordAutomatically = config.recordAutomatically();
    }

    void loadRelevantExportSettings()
    {
        RecorderExportConfig config(true);
        q->exportSettings->fps = config.fps();
    }

    void updateWriterSettings()
    {
        outputDirectory = snapshotDirectory % QDir::separator() % prefix % QDir::separator();
        // frames at least as large as a 4K video, kept smaller for huge images: full, half, a quarter
        if (canvas && canvas->image()) {
            const int longest = qMax(canvas->image()->width(), canvas->image()->height());
            resolution = longest > 12000 ? 2 : longest > 6000 ? 1 : 0;
        }
        writer.setup({
            outputDirectory,
            format,
            quality,
            compression,
            resolution,
            captureInterval,
            recordIsolateLayerMode,
            realTimeCaptureMode});
    }

    QString getPrefix()
    {
        return !canvas ? ""
               : canvas->imageView()->document()->documentInfo()->aboutInfo("creation-date").remove(QRegularExpression("[^0-9]"));
    }

    /// The frames in \p folder of the \p extension, oldest first
    static QStringList framesIn(const QString &folder, const QString &extension)
    {
        const QDir dir(folder, QStringLiteral("*.") + extension, QDir::Name, QDir::Files | QDir::NoDotAndDotDot);
        QStringList paths;
        for (const QString &name : dir.entryList()) paths << dir.filePath(name);
        return paths;
    }

    /// This image's frames so far, oldest first.
    QStringList frames() const
    {
        if (!canvas || outputDirectory.isEmpty()) return QStringList();
        return framesIn(outputDirectory, RecorderFormatInfo::fileExtension(format));
    }

    /// The frames listed on another thread and shown: after a long session the folder holds thousands
    void refreshFrames()
    {
        if (!canvas || outputDirectory.isEmpty()) {
            showFrames(QStringList());
            return;
        }
        if (listing.isRunning()) {
            listAgain = true;
            return;
        }
        listing.setFuture(QtConcurrent::run(framesIn, outputDirectory, RecorderFormatInfo::fileExtension(format)));
    }

    void showFrames(const QStringList &all)
    {
        frameCount = all.size();
        view->setFrames(all);
        timeLine->setCount(frameCount);
        updateRows();
        updateExportEnabled();
    }

    /// The time line once there is something to drag along; before that, what pressing record does
    void updateRows()
    {
        timeLine->setVisible(frameCount > 1);
        recordLabel->setVisible(frameCount <= 1);
        result->setVisible(frameCount > 0);
        strokes->setText(i18ncp("time-lapse: the strokes recorded, then the video's length", "%1 stroke →", "%1 strokes →", frameCount));
    }

    /// The format the video is saved in, as the menu and Save name it
    int formatIndex() const
    {
        const int profile = savesFrames() ? framesProfile : RecorderExportConfig(true).profileIndex();
        for (int i = 0; i < videoFormats().size(); i++) {
            if (videoFormats()[i].profile == profile) return i;
        }
        // a format no longer offered (WebM, lossless) saves as MP4
        RecorderExportConfig(false).setProfileIndex(videoFormats()[0].profile);
        return 0;
    }

    QString saveText() const
    {
        return KisSentenceCase::of(i18nc("Save the time-lapse video as MP4, GIF or WebM", "Save %1", videoFormats()[formatIndex()].name));
    }

    void updateExportEnabled()
    {
#ifndef Q_OS_ANDROID
        const bool exporting = exporter || copyingFrames;
#else
        const bool exporting = false;
#endif
        const bool recording = recordButton->isChecked();
        exportButton->setEnabled(canvas && !recording && !exporting && frameCount > 0);
        exportButton->setToolTip(recording ? i18nc("@info:tooltip", "Stop recording to save the video")
                                           : i18nc("@info:tooltip", "Save the video beside the image"));
    }

    void updateRecordStatus(bool isRecording)
    {
        recordToggleAction->setChecked(isRecording);
        recordToggleAction->setEnabled(true);
        // pinned anywhere, the button shows what a click does next: pause while recording, record while paused
        recordToggleAction->setIcon(KisIconUtils::loadIcon(isRecording ? QStringLiteral("animation_pause") : QStringLiteral("media-record")));

        QSignalBlocker blocker(recordButton);
        recordButton->setChecked(isRecording);
        if (!isRecording) recordButton->setActive(false);
        recordButton->setToolTip(isRecording ? i18nc("Pause recording the canvas", "Pause") : i18nc("Start recording the canvas", "Record"));
        if (canvas && !canRecord()) {
            recordButton->setEnabled(false);
            recordButton->setToolTip(i18n("Image too large to be recorded"));
        } else {
            recordButton->setEnabled(!canvas.isNull());
        }
        updateRows();
        if (isRecording) framesTimer.start();
        else framesTimer.stop();
        if (canvas) {
            refreshFrames();
        } else {
            frameCount = 0;
            updateExportEnabled();
        }

        statusBarLabel->setVisible(isRecording);

        if (!canvas)
            return;

        KisStatusBar *statusBar = canvas->viewManager()->statusBar();
        if (isRecording) {
            statusBar->addExtraWidget(statusBarWarningLabel);
            statusBar->addExtraWidget(statusBarLabel);
            updateRecIndicator();
        } else {
            statusBar->removeExtraWidget(statusBarWarningLabel);
            statusBar->removeExtraWidget(statusBarLabel);
        }
    }

    void updateRecIndicator()
    {
        auto threads = writer.recorderThreads.get();
        auto threadsInUse = writer.recorderThreads.getUsed();
        QString label("<font style='letter-spacing:-4px'>");
        QString activeColor;
        QString inactiveColor;
        for (unsigned int threadNr = 1; threadNr <= ThreadSystemValue::MaxThreadCount ; threadNr++)
        {
            if (threadNr > threads) {
                activeColor = inactiveColorGray;
                inactiveColor = inactiveColorGray;
            } else if (threadNr > ThreadSystemValue::MaxRecordThreadCount) {
                activeColor = activeColorRed;
                inactiveColor = inactiveColorRed;
            } else if (threadNr > ThreadSystemValue::IdealRecordThreadCount) {
                activeColor = activeColorOrange;
                inactiveColor = inactiveColorOrange;
            } else {
                activeColor = activeColorGreen;
                inactiveColor = inactiveColorGreen;
            }
            label.append(QString("<font%1>▍</font>")
                             .arg(threadNr <= threadsInUse ? activeColor : inactiveColor));
        }
        // don't remove empty <font></font> tag else label will jump a few pixels around
        label.append(QString("</font><font> %1 </font><font%2>●</font>")
                         .arg(i18nc("Recording symbol", "REC"))
                         .arg(paused ? "" : activeColorRed));
        statusBarLabel->setText(label);
        statusBarLabel->setToolTip(paused ? i18n("Recorder is paused") : QString(i18n("Active recording with %1 of %2 available threads")).arg(threadsInUse).arg(threads));
        if (recordButton) recordButton->setActive(!paused);
    }

    void showWarning(const QString &hint) {
        if (statusBarWarningLabel->isHidden()) {
            statusBarWarningLabel->setToolTip(hint);
            statusBarWarningLabel->show();
            warningTimer.start();
        }
    }

    void buildUi()
    {
        QWidget *page = new QWidget(q);
        auto *layout = new QVBoxLayout(page);
        layout->setContentsMargins(KisModernStyle::space2, KisModernStyle::space2, KisModernStyle::space2, KisModernStyle::space2);
        layout->setSpacing(KisModernStyle::space2);

        view = new TimelapseView(page);
        view->setObjectName(QStringLiteral("timelapsePreview"));
        layout->addWidget(view);

        // what the Studio puts under the overview, the preview going over its picture
        controls = new QWidget(page);
        controls->setObjectName(QStringLiteral("timelapseControls"));
        auto *rows = new QVBoxLayout(controls);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(KisModernStyle::space1);

        auto *top = new QHBoxLayout();
        top->setSpacing(KisModernStyle::space2);
        recordButton = new RecordButton(controls);
        top->addWidget(recordButton);
        timeLine = new TimeLine(controls);
        timeLine->showing = [this](int index) { view->setIndex(index); };
        top->addWidget(timeLine, 1);
        recordLabel = new QLabel(controls);
        top->addWidget(recordLabel, 1);
        menuButton = new QToolButton(controls);
        menuButton->setAutoRaise(true);
        menuButton->setIcon(KisIconUtils::loadIcon(QStringLiteral("studio_more")));
        menuButton->setPopupMode(QToolButton::InstantPopup);
        menuButton->setToolTip(i18nc("@info:tooltip the time-lapse recordings kept", "Recordings"));
        menuButton->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; }"));
        top->addWidget(menuButton);
        rows->addLayout(top);

        result = new QWidget(controls);
        auto *resultRow = new QHBoxLayout(result);
        resultRow->setContentsMargins(0, 0, 0, 0);
        resultRow->setSpacing(KisModernStyle::space1);
        strokes = new QLabel(result);
        resultRow->addWidget(strokes);
        lengthValue = new LengthValue(result);
        lengthValue->setSeconds(KisConfig(true).readEntry<int>("recorder_export/lengthSec", LengthValue::standard));
        lengthValue->changed = [](int seconds) { KisConfig(false).writeEntry("recorder_export/lengthSec", seconds); };
        resultRow->addWidget(lengthValue);
        resultRow->addStretch(1);
        exportButton = new ExportButton(saveText(), result);
        resultRow->addWidget(exportButton);
        rows->addWidget(result);
        layout->addWidget(controls);
        layout->addStretch(1);

        buildMenu();
        q->setWidget(page);

        QObject::connect(&listing, &QFutureWatcher<QStringList>::finished, q, [this]() {
            // the image may have closed meanwhile
            showFrames(canvas ? listing.result() : QStringList());
            if (listAgain) {
                listAgain = false;
                refreshFrames();
            }
        });
        framesTimer.setInterval(1500);
        // the folder listed only while the panel is seen: it holds thousands of frames after a long session
        QObject::connect(&framesTimer, &QTimer::timeout, q, [this]() {
            if (controls->isVisible()) refreshFrames();
        });
        new OnShow(controls, [this]() {
            if (framesTimer.isActive()) refreshFrames();
        });
        QObject::connect(q, &QDockWidget::visibilityChanged, q, [this](bool visible) {
            if (visible && framesTimer.isActive()) refreshFrames();
        });
        showTimer.setSingleShot(true);
        showTimer.setInterval(8000);
        QObject::connect(&showTimer, &QTimer::timeout, q, [this]() {
            exportButton->setText(saveText());
#ifndef Q_OS_ANDROID
            exportedFile.clear();
#endif
        });
    }

    void buildMenu()
    {
        // the formats, under Save: picking one saves in it and makes it what a click on Save does
        auto *formats = new QMenu(exportButton);
        formatActions = new QActionGroup(formats);
        for (const VideoFormat &videoFormat : videoFormats()) {
            QAction *action = formats->addAction(KisSentenceCase::of(i18nc("Save the time-lapse video as MP4, GIF or frames", "Save %1", videoFormat.name)));
            action->setToolTip(videoFormat.toolTip);
            action->setCheckable(true);
            formatActions->addAction(action);
            QObject::connect(action, &QAction::triggered, q, [this, videoFormat]() {
                KisConfig(false).writeEntry(QStringLiteral("StudioTimelapseFrames"), videoFormat.profile == framesProfile);
                if (videoFormat.profile != framesProfile) RecorderExportConfig(false).setProfileIndex(videoFormat.profile);
                exportedFile.clear();
                exportButton->setText(saveText());
                q->onExportButtonClicked();
            });
        }
        formats->setToolTipsVisible(true);
        exportButton->menuRequested = [this, formats]() {
            formatActions->actions()[formatIndex()]->setChecked(true);
            formats->popup(exportButton->mapToGlobal(QPoint(0, exportButton->height())));
        };

        // where they are kept, and each one kept: its last frame to know it by, how much room it takes
        auto *recordings = new QMenu(menuButton);
        recordings->setToolTipsVisible(true);
        QObject::connect(recordings, &QMenu::aboutToShow, q, [this, recordings]() {
            recordings->clear();
            QAction *folder = recordings->addAction(KisIconUtils::loadIcon(QStringLiteral("folder")),
                                                    QFontMetrics(recordings->font()).elidedText(QDir::toNativeSeparators(snapshotDirectory), Qt::ElideMiddle, 260),
                                                    q, SLOT(slotSelectSnapshotDirectory()));
            folder->setToolTip(i18nc("@info:tooltip the folder time-lapse recordings are kept in", "Keep them in another folder"));
            auto *scanner = new RecorderSnapshotsScanner();
            scanner->setup(snapshotDirectory);
            // deleted here once it has stopped: it lives in its own thread (moveToThread(this)), so a deleteLater ran in
            // its own finishing, where Qt stops on a thread deleted while running
            QObject::connect(scanner, &QThread::finished, q, [scanner]() {
                scanner->wait();
                delete scanner;
            }, Qt::QueuedConnection);
            QObject::connect(scanner, &RecorderSnapshotsScanner::scanningFinished, recordings, [this, recordings](SnapshotDirInfoList found) {
                std::sort(found.begin(), found.end(), [](const SnapshotDirInfo &a, const SnapshotDirInfo &b) { return a.dateTime > b.dateTime; });
                bool first = true;
                for (const SnapshotDirInfo &info : found) {
                    // the image open now is still being recorded
                    if (QDir(info.path) == QDir(outputDirectory)) continue;
                    if (first) recordings->addSeparator();
                    first = false;
                    auto *row = new QWidgetAction(recordings);
                    row->setDefaultWidget(new RecordingRow(info, recordings));
                    recordings->addAction(row);
                }
                if (recordings->isVisible()) recordings->adjustSize();
            });
            QObject::connect(recordings, &QMenu::aboutToHide, scanner, [scanner]() { scanner->requestInterruption(); });
            scanner->start();
        });
        menuButton->setMenu(recordings);
    }

#ifndef Q_OS_ANDROID
    /// A file beside the image (or in the videos folder for one not saved yet) that is not taken.
    QString videoPath(const QString &extension) const
    {
        KisDocument *document = canvas->imageView()->document();
        const QFileInfo image(document->localFilePath());
        QString directory = image.exists() ? image.absolutePath() : RecorderExportConfig(true).videoDirectory();
        if (directory.isEmpty()) directory = QDir::homePath();
        const QString base = QFileInfo(document->caption().trimmed()).completeBaseName();
        const QString name = (base.isEmpty() ? i18nc("file name of a time-lapse video", "Time-lapse") : base + QStringLiteral(" ")
                                                                                                         + i18nc("file name suffix of a time-lapse video", "time-lapse"));
        QString path = QDir(directory).filePath(name + QStringLiteral(".") + extension);
        for (int n = 2; QFileInfo::exists(path); n++) {
            path = QDir(directory).filePath(QStringLiteral("%1 %2.%3").arg(name).arg(n).arg(extension));
        }
        return path;
    }

    /// Encodes the frames into the chosen format and length, with the export dialog's other settings.
    void exportVideo()
    {
        RecorderExportSettings *settings = q->exportSettings;
        RecorderExportConfig(true).loadConfiguration(settings);
        const QJsonObject ffmpeg = KisFFMpegWrapper::findFFMpeg(settings->ffmpegPath);
        if (!ffmpeg["enabled"].toBool()) {
            QMessageBox::warning(q, i18nc("@title:window", "Time-lapse"),
                                 i18n("FFmpeg, which makes the video, was not found. Choose where it is in Export Options."));
            return;
        }
        settings->ffmpegPath = ffmpeg["path"].toString();
        const QJsonArray encoders = ffmpeg["codecs"].toObject()["h264"].toObject()["encoders"].toArray();
        settings->h264Encoder = encoders.contains("libx264") ? "libx264" : "libopenh264";

        settings->inputDirectory = outputDirectory;
        settings->format = format;
        settings->realTimeCaptureMode = realTimeCaptureMode;
        RecorderExportPreprocessor preprocessor(settings->inputDirectory, settings->format);
        preprocessor.doPreprocessing();
        // it renames the frames: the preview reads them by their new names
        const QStringList all = frames();
        showFrames(all);
        settings->framesCount = all.size();
        if (all.isEmpty()) return;
        if (savesFrames()) {
            saveFrames(all);
            return;
        }
        VideoJob job;
        job.gif = videoFormats()[formatIndex()].profile == gifProfile;
        job.inputDirectory = outputDirectory;
        job.extension = RecorderFormatInfo::fileExtension(format);
        job.frames = all.size();
        job.encoder = settings->h264Encoder;
        // a GIF is for chats: small and fewer frames, so it is quick to make and to send
        job.fps = job.gif ? 15 : settings->fps;
        const int limit = job.gif ? 720 : 3840;
        const QSize image = QImageReader(all.last()).size();
        job.size = image.scaled(QSize(limit, limit), Qt::KeepAspectRatio).boundedTo(image);
        job.size.rwidth() &= ~1;
        job.size.rheight() &= ~1;
        job.intro = settings->resultPreview;
        job.endSeconds = settings->extendResult ? settings->lastFrameSec : 0;
        // as many frames a second as fit the chosen length, after the stills at the start and the end
        const qreal stills = (job.intro ? introSeconds : 0) + job.endSeconds;
        paintingSeconds = qMax(1, qRound(lengthValue->seconds() - stills));
        job.paintingSeconds = paintingSeconds;
        outFps = job.fps;
        settings->videoFilePath = videoPath(job.gif ? QStringLiteral("gif") : QStringLiteral("mp4"));

        exporter.reset(new KisFFMpegWrapper(q));
        connect(exporter.data(), SIGNAL(sigStarted()), q, SLOT(onExporterStarted()));
        connect(exporter.data(), SIGNAL(sigFinished()), q, SLOT(onExporterFinished()));
        connect(exporter.data(), SIGNAL(sigFinishedWithError(QString)), q, SLOT(onExporterFinishedWithError(QString)));
        connect(exporter.data(), SIGNAL(sigProgressUpdated(int)), q, SLOT(onExporterProgressUpdated(int)));
        KisFFMpegWrapperSettings run;
        run.processPath = settings->ffmpegPath;
        run.args = videoArguments(job);
        run.outputFile = settings->videoFilePath;
        run.batchMode = true;
        exportButton->setText(i18nc("the time-lapse video is being made", "Saving…"));
        exportButton->setProgress(0.01);
        updateExportEnabled();
        exporter->startNonBlocking(run);
    }

    /// Copies the frames, numbered from 1, into a new folder beside the image, off the window's thread
    void saveFrames(const QStringList &all)
    {
        QString folder = videoPath(QStringLiteral("frames"));
        folder.chop(int(qstrlen(".frames")));
        for (int n = 2; QFileInfo::exists(folder); n++) folder = QStringLiteral("%1 %2").arg(folder).arg(n);
        exportButton->setText(i18nc("the time-lapse video is being made", "Saving…"));
        exportButton->setProgress(0.01);
        copyingFrames = true;
        updateExportEnabled();
        auto *watcher = new QFutureWatcher<QString>(q);
        QObject::connect(watcher, &QFutureWatcher<QString>::finished, q, [this, watcher]() {
            const QString first = watcher->result();
            watcher->deleteLater();
            copyingFrames = false;
            if (first.isEmpty()) {
                q->onExporterFinishedWithError(i18n("The frames could not be copied. Is the disk full?"));
                return;
            }
            q->exportSettings->videoFilePath = first;
            q->onExporterFinished();
        });
        watcher->setFuture(QtConcurrent::run([all, folder]() -> QString {
            if (!QDir().mkpath(folder)) return QString();
            const int digits = QString::number(all.size()).size();
            QString first;
            for (int i = 0; i < all.size(); i++) {
                const QFileInfo frame(all[i]);
                const QString target = QDir(folder).filePath(QStringLiteral("%1.%2").arg(i + 1, digits, 10, QLatin1Char('0')).arg(frame.suffix()));
                if (!QFile::copy(all[i], target)) {
                    // the folder is new, all in it copied here
                    QDir(folder).removeRecursively();
                    return QString();
                }
                if (first.isEmpty()) first = target;
            }
            return first;
        }));
    }

    void finishExport()
    {
        if (exporter) {
            exporter->reset();
            exporter.reset();
        }
        exportButton->setProgress(0);
        updateExportEnabled();
    }
#endif

#ifdef Q_OS_ANDROID
    void fixInternalSnapshotDirectory()
    {
        // Older versions of Krita used an internal directory as the snapshots
        // directory by default, which is a bogus place to save stuff to because
        // the user can't access it. That means the files stored there are stuck
        // inaccessible and once the user picks a "real" directory, they can no
        // longer even delete the files. So here we're rectifying the situation.
        if (snapshotDirectory == RecorderConfig::defaultInternalSnapshotDirectory()) {
            // Internal path got persisted to settings. Clear that out, replace
            // it with the default of nothing.
            snapshotDirectory = QString();
        } else {
            q->moveFilesFromInternalSnapshotDirectory();
        }
    }
#endif
};

RecorderDockerDock::RecorderDockerDock()
    : QDockWidget(i18nc("Title of the docker", "Time-lapse"))
    , exportSettings(new RecorderExportSettings())
    , d(new Private(*exportSettings, this))
{
    setWindowIcon(KisIconUtils::loadIcon(QStringLiteral("studio_timelapse")));
    d->loadSettings();
    d->loadRelevantExportSettings();
    d->buildUi();

    KisActionRegistry *actionRegistry = KisActionRegistry::instance();
    d->recordToggleAction = actionRegistry->makeQAction(keyActionRecordToggle, this);
    d->exportAction = actionRegistry->makeQAction(keyActionExport, this);

    connect(d->recordToggleAction, SIGNAL(toggled(bool)), d->recordButton, SLOT(setChecked(bool)));
    // the shortcut does what the button would, and nothing while the button can't (recording, saving)
    connect(d->exportAction, &QAction::triggered, this, [this]() {
        if (d->exportButton->isEnabled()) onExportButtonClicked();
    });

    // Need to register toolbar actions before attaching canvas else it wont appear after restart.
    // Is there any better way to do this?
    connect(KisPart::instance(), SIGNAL(sigMainWindowIsBeingCreated(KisMainWindow *)),
            this, SLOT(onMainWindowIsBeingCreated(KisMainWindow *)));

    connect(d->recordButton, SIGNAL(toggled(bool)), this, SLOT(onRecordButtonToggled(bool)));
    connect(d->exportButton, SIGNAL(clicked()), this, SLOT(onExportButtonClicked()));

    connect(&d->writer.recorderThreads, SIGNAL(notifyInUseChange(bool)), this, SLOT(onActiveRecording(bool)));
    connect(&d->writer.recorderThreads, SIGNAL(notifyInUseChange(bool)), this, SLOT(onUpdateRecIndicator()));
    connect(&d->writer, SIGNAL(started()), this, SLOT(onWriterStarted()));
    connect(&d->writer, SIGNAL(stopped()), this, SLOT(onWriterStopped()));
    connect(&d->writer, SIGNAL(frameWriteFailed()), this, SLOT(onWriterFrameWriteFailed()));
    connect(&d->writer, SIGNAL(recorderStopWarning()), this, SLOT(onRecorderStopWarning()));
    connect(&d->writer, SIGNAL(lowPerformanceWarning()), this, SLOT(onLowPerformanceWarning()));

    d->updateRecordStatus(false);
}

RecorderDockerDock::~RecorderDockerDock()
{
    delete d;
    delete exportSettings;
}

void RecorderDockerDock::setCanvas(KoCanvasBase* canvas)
{
    setEnabled(canvas != nullptr);

    if (d->canvas == canvas)
        return;

    d->canvas = dynamic_cast<KisCanvas2*>(canvas);
    d->writer.setCanvas(d->canvas);

    if (!d->canvas)
        return;

    KisDocument *document = d->canvas->imageView()->document();

    d->prefix = d->getPrefix();
    bool wasToggled = false;
    if (d->recordAutomatically && !d->snapshotDirectory.isEmpty()
        && !d->enabledIds.contains(document->linkedResourcesStorageId()) && d->canRecord()) {
        wasToggled = onRecordButtonToggled(true);
    }
    if (!wasToggled) { // onRecordButtonToggled(true) may call it, don't call it twice.
        d->updateWriterSettings();
    }

    bool enabled = d->enabledIds.value(document->linkedResourcesStorageId(), false);
    d->writer.setEnabled(enabled);
    d->updateRecordStatus(enabled);
}

void RecorderDockerDock::unsetCanvas()
{
    d->updateRecordStatus(false);
    d->recordToggleAction->setChecked(false);
    setEnabled(false);
    d->writer.stop();
    d->writer.setCanvas(nullptr);
    d->canvas = nullptr;
    d->enabledIds.clear();
    d->view->setFrames(QStringList());
}

void RecorderDockerDock::onMainWindowIsBeingCreated(KisMainWindow *window)
{
    KisKActionCollection *actionCollection = window->viewManager()->actionCollection();
    actionCollection->addAction(keyActionRecordToggle, d->recordToggleAction);
    actionCollection->addAction(keyActionExport, d->exportAction);
}

bool RecorderDockerDock::onRecordButtonToggled(bool checked)
{
    QSignalBlocker blocker(d->recordButton);

    // Ask the user to pick a directory if we don't have one. This should only
    // happen on Android, other operating systems have a non-empty default that
    // the user is not able to clear out via the user interface.
    if (checked && d->snapshotDirectory.isEmpty()) {
        slotSelectSnapshotDirectory();
        if (d->snapshotDirectory.isEmpty()) {
            d->recordButton->setChecked(false);
            d->recordToggleAction->setChecked(false);
            return false;
        }
    }

    d->recordToggleAction->setChecked(checked);

    // the dot is the one switch: on, every image is recorded from its start until it is turned off
    if (d->recordAutomatically != checked) {
        RecorderConfig(false).setRecordAutomatically(checked);
        d->recordAutomatically = checked;
    }

    if (!d->canvas)
        return false;

    const QString &id = d->canvas->imageView()->document()->linkedResourcesStorageId();

    bool wasEmpty = !d->enabledIds.values().contains(true);

    d->enabledIds[id] = checked;

    bool isEmpty = !d->enabledIds.values().contains(true);

    d->writer.setEnabled(checked);

    if (isEmpty == wasEmpty) {
        d->updateRecordStatus(checked);
        return false;
    }


    d->recordButton->setEnabled(false);

    if (checked) {
        d->updateWriterSettings();
        d->writer.start();

        // how long the Rec symbol stays lit after a frame, a little longer than frames come while painting
        if (d->realTimeCaptureMode) {
            d->pausedTimer.setInterval(qBound(305, static_cast<int>(1000.0/static_cast<double>(exportSettings->fps)) + 5,2005));
        } else {
            // frames come a step at a time, with pauses between strokes
            d->pausedTimer.setInterval(2005);
        }
    } else {
        d->writer.stop();
        d->warningTimer.stop();
        d->pausedTimer.stop();
        d->statusBarWarningLabel->hide();
        d->paused = true;
    }

    return true;
}

void RecorderDockerDock::onExportButtonClicked()
{
    if (!d->canvas)
        return;
#ifdef Q_OS_ANDROID
    onExportOptionsClicked();
#else
    if (!d->exportedFile.isEmpty()) {
        // after saving, the button shows the video
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(d->exportedFile).absolutePath()));
        return;
    }
    if (!d->exporter) d->exportVideo();
#endif
}

void RecorderDockerDock::onExportOptionsClicked()
{
    if (!d->canvas)
        return;

    KisDocument *document = d->canvas->imageView()->document();

#ifndef Q_OS_ANDROID
    exportSettings->videoFileName = QFileInfo(document->caption().trimmed()).completeBaseName();
#endif
    exportSettings->inputDirectory = d->outputDirectory;
    exportSettings->format = d->format;
    exportSettings->realTimeCaptureMode = d->realTimeCaptureMode;

    RecorderExport exportDialog(exportSettings, this);
    exportDialog.setup();
    exportDialog.exec();
    d->refreshFrames();
}

void RecorderDockerDock::slotSelectSnapshotDirectory()
{
    KoFileDialog dialog(this, KoFileDialog::OpenDirectory, "SelectRecordingsDirectory");
    dialog.setCaption(i18n("Select a Directory for Recordings"));
    dialog.setDefaultDir(d->snapshotDirectory);
    QString directory = dialog.filename();
    if (!directory.isEmpty()) {
        RecorderConfig(false).setSnapshotDirectory(directory);
        d->loadSettings();
        d->updateWriterSettings();
        d->refreshFrames();
    }
}

void RecorderDockerDock::onWriterStarted()
{
    d->updateRecordStatus(true);
}

void RecorderDockerDock::onWriterStopped()
{
    d->updateRecordStatus(false);
}

void RecorderDockerDock::onUpdateRecIndicator()
{
    d->updateRecIndicator();
}

void RecorderDockerDock::onActiveRecording(bool valueWasIncreased)
{
    if (!valueWasIncreased)
        return;

    d->paused = false;
    d->pausedTimer.start();
}

void RecorderDockerDock::onPausedTimeout()
{
    d->paused = true;
    d->updateRecIndicator();
}

void RecorderDockerDock::onWriterFrameWriteFailed()
{
    QMessageBox::warning(this, i18nc("@title:window", "Time-lapse"),
                         i18n("The recorder has been stopped due to failure while writing a frame. Please check free disk space and start the recorder again."));
}

void RecorderDockerDock::onRecorderStopWarning()
{
    QMessageBox::warning(this, i18nc("@title:window", "Time-lapse"),
                         i18n("The recorder could not be stopped. Please restart the application."));
}
void RecorderDockerDock::onLowPerformanceWarning()
{
    if (d->realTimeCaptureMode) {
        d->showWarning(i18n("Low performance warning. The recorder is not able to write all the frames in time during Real Time Capture mode.\nTry to reduce the frame rate for the ffmpeg export or reduce the scaling filtering in the canvas acceleration settings."));
    } else {
        d->showWarning(i18n("Low performance warning. The recorder is not able to write all the frames in time.\nTry to increase the capture interval or reduce the scaling filtering in the canvas acceleration settings."));
    }
}

void RecorderDockerDock::onWarningTimeout()
{
    d->statusBarWarningLabel->hide();
}

void RecorderDockerDock::onExporterStarted()
{
}

void RecorderDockerDock::onExporterFinished()
{
#ifndef Q_OS_ANDROID
    d->exportedFile = exportSettings->videoFilePath;
    d->finishExport();
    // ffmpeg's log beside the video is kept only when something went wrong
    QFile::remove(d->exportedFile + QStringLiteral(".log"));
    d->exportButton->setText(i18nc("show the saved time-lapse video in its folder", "Show"));
    d->exportButton->setToolTip(QFileInfo(d->exportedFile).fileName());
    d->showTimer.start();
    if (d->canvas) {
        d->canvas->viewManager()->showFloatingMessage(i18nc("@info:status", "Saved %1", QFileInfo(d->exportedFile).fileName()),
                                                      KisIconUtils::loadIcon("document-save"));
    }
#endif
}

void RecorderDockerDock::onExporterFinishedWithError(QString error)
{
#ifndef Q_OS_ANDROID
    d->finishExport();
    d->exportButton->setText(d->saveText());
    QMessageBox::critical(this, i18nc("@title:window", "Time-lapse"), i18n("The time-lapse could not be saved:") % "\n\n" % error);
#else
    Q_UNUSED(error);
#endif
}

void RecorderDockerDock::onExporterProgressUpdated(int frameNo)
{
    const qreal frames = qreal(d->paintingSeconds) * d->outFps;
    d->exportButton->setProgress(qBound<qreal>(0.01, frameNo / qMax<qreal>(1, frames), 1));
}

#ifdef Q_OS_ANDROID
void RecorderDockerDock::moveFilesFromInternalSnapshotDirectory()
{
    if (!d->internalMoveInProgress) {
        const QString &internalPath = RecorderConfig::defaultInternalSnapshotDirectory();
        if (!d->snapshotDirectory.isEmpty() && QFileInfo::exists(internalPath)) {
            // The user has picked a directory to record to, but the nonsense
            // internal directory is present and may have stuff inside that
            // would become effectively inaccessible. To fix that, we move the
            // files over to the selected directory. Of course moving files on
            // Android is gobsmackingly slow, so we'll have to do it in the
            // background to not lock the UI for ages. The moving should be
            // re-entrant, so getting interrupted and continuing later is fine.
            qWarning().nospace() << "Moving recordings stuck in internal directory '" << internalPath
                                 << "' to selected directory '" << d->snapshotDirectory << "'";
            RecorderDockerInternalSnapshotsMover *mover =
                new RecorderDockerInternalSnapshotsMover(internalPath, d->snapshotDirectory);
            connect(mover,
                    &RecorderDockerInternalSnapshotsMover::sigMoveFinished,
                    this,
                    &RecorderDockerDock::slotInternalSnapshotMoveFinished,
                    Qt::QueuedConnection);
            d->internalMoveInProgress = true;
            QThreadPool::globalInstance()->start(mover);
        }
    }
}

void RecorderDockerDock::slotInternalSnapshotMoveFinished(const QString &srcRoot)
{
    d->internalMoveInProgress = false;
    if (srcRoot != d->snapshotDirectory) {
        // Directory changed meanwhile, trigger another move.
        moveFilesFromInternalSnapshotDirectory();
    }
}

RecorderDockerInternalSnapshotsMover::RecorderDockerInternalSnapshotsMover(const QString &srcRoot,
                                                                           const QString &dstRoot)
    : m_srcRoot(srcRoot)
    , m_dstRoot(dstRoot)
{
}

void RecorderDockerInternalSnapshotsMover::run()
{
    moveFromInternalSnapshotDirectory(QDir(m_srcRoot), QDir(m_dstRoot));
    if (!QDir().rmdir(m_srcRoot)) {
        qWarning().nospace() << "Failed to remove root directory '" << m_srcRoot << "'";
    }
    Q_EMIT sigMoveFinished(m_srcRoot);
}

void RecorderDockerInternalSnapshotsMover::moveFromInternalSnapshotDirectory(const QDir &src, const QDir &dst)
{
    for (const QFileInfo &srcInfo : src.entryInfoList(FILTERS)) {
        QString srcName = srcInfo.fileName();
        QString dstPath = dst.filePath(srcName);

        if (srcInfo.isDir()) {
            // Move the directory over recursively.
            if (dst.mkpath(dstPath)) {
                moveFromInternalSnapshotDirectory(QDir(srcInfo.filePath()), QDir(dstPath));
            } else {
                qWarning().nospace() << "Failed to create directory '" << dstPath << "' in '" << dst.path() << "'";
            }

            // Removal will fail if the directory is non-empty, so we
            // can just attempt it unconditionally.
            if (!src.rmdir(srcName)) {
                qWarning().nospace() << "Failed to remove directory '" << srcName << "' in '" << src.path() << "'";
            }

        } else {
            QFile srcFile(srcInfo.filePath());
            // Rename refuses to replace files in the destination, so
            // try to remove that first. The only reason it should
            // already exist is if a previous attempt to move the file
            // partially copied it and then got interrupted.
            QFile::remove(dstPath);
            if (!srcFile.rename(dstPath)) {
                qWarning().nospace() << "Error " << srcFile.error() << " moving '" << srcFile.fileName() << "' to '"
                                     << dstPath << "': " << srcFile.errorString();
            }
        }
    }
}
#endif
