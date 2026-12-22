/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisPenRecorder.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QRunnable>
#include <QThreadPool>
#include <QVector>

#include <KisProfile.h>
#include <KoPointerEvent.h>

#include "KisSettingsRegistry.h"

namespace
{
constexpr qint64 fileLimit = 32 << 20;
/// About ten minutes of one stroke; the rest of a longer one isn't kept
constexpr int strokeLimit = 200000;

struct Reading {
    float arrived;
    quint32 penTime;
    float x, y, pressure, tiltX, tiltY, rotation;
};

struct Stroke {
    bool running {false};
    QDateTime started;
    qreal zoom {1.0};
    QElapsedTimer since;
    ulong firstTime {0};
    QVector<Reading> readings;
};

Stroke &stroke()
{
    static Stroke now;
    return now;
}

QString oldPath()
{
    return KisPenRecorder::filePath() + QStringLiteral(".old");
}

/// One thread, so strokes are written whole and in order
QThreadPool &writer()
{
    static QThreadPool pool;
    pool.setMaxThreadCount(1);
    return pool;
}

class WriteStroke : public QRunnable
{
public:
    explicit WriteStroke(const Stroke &stroke)
        : m_stroke(stroke)
    {
    }

    void run() override
    {
        const QString path = KisPenRecorder::filePath();
        if (QFileInfo(path).size() > fileLimit) {
            QFile::remove(oldPath());
            QFile::rename(path, oldPath());
        }
        QByteArray text;
        text.reserve(m_stroke.readings.size() * 64 + 128);
        if (!QFileInfo::exists(path)) {
            text += "# Pen strokes, one reading a line. x and y are image pixels, times milliseconds since the stroke began.\n"
                    "# arrived_ms,pen_ms,x,y,pressure,tilt_x,tilt_y,rotation\n";
        }
        text += "stroke," + m_stroke.started.toString(Qt::ISODate).toLatin1() + ",zoom," + QByteArray::number(m_stroke.zoom, 'g', 5) + '\n';
        for (const Reading &r : m_stroke.readings) {
            text += QByteArray::number(r.arrived, 'f', 2) + ',' + QByteArray::number(r.penTime) + ',' + QByteArray::number(r.x, 'f', 2) + ','
                + QByteArray::number(r.y, 'f', 2) + ',' + QByteArray::number(r.pressure, 'f', 5) + ',' + QByteArray::number(r.tiltX, 'f', 1) + ','
                + QByteArray::number(r.tiltY, 'f', 1) + ',' + QByteArray::number(r.rotation, 'f', 1) + '\n';
        }
        QFile file(path);
        if (file.open(QIODevice::Append)) file.write(text);
    }

private:
    const Stroke m_stroke;
};
} // namespace

QString KisPenRecorder::settingId()
{
    return QStringLiteral("StudioRecordPen");
}

QString KisPenRecorder::filePath()
{
    return KisProfile::configFile(QStringLiteral("pen-strokes.csv"));
}

bool KisPenRecorder::hasRecording()
{
    return QFileInfo::exists(filePath()) || QFileInfo::exists(oldPath());
}

void KisPenRecorder::removeRecording()
{
    writer().waitForDone();
    QFile::remove(filePath());
    QFile::remove(oldPath());
}

void KisPenRecorder::begin(const KoPointerEvent *event, const QPointF &pos, qreal zoom)
{
    Stroke &now = stroke();
    now.running = event->isTabletEvent() && KisSettingsRegistry::instance()->value(settingId()).toBool();
    if (!now.running) return;
    now.started = QDateTime::currentDateTime();
    now.zoom = zoom;
    now.since.start();
    now.firstTime = event->time();
    now.readings.clear();
    now.readings.reserve(4096);
    add(event, pos);
}

void KisPenRecorder::add(const KoPointerEvent *event, const QPointF &pos)
{
    Stroke &now = stroke();
    if (!now.running || now.readings.size() >= strokeLimit) return;
    now.readings.append({float(now.since.nsecsElapsed() / 1e6), quint32(event->time() - now.firstTime), float(pos.x()), float(pos.y()),
                         float(event->pressure()), float(event->xTilt()), float(event->yTilt()), float(event->rotation())});
}

void KisPenRecorder::end()
{
    Stroke &now = stroke();
    if (!now.running) return;
    now.running = false;
    writer().start(new WriteStroke(now));
    now.readings = QVector<Reading>();
}
