/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include <simpletest.h>

#include <QDir>
#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <QtMath>

#include <KoColor.h>
#include <KoColorSpaceRegistry.h>

#include "kis_fill_painter.h"
#include "kis_paint_device.h"
#include "kis_pixel_selection.h"
#include "floodfill/kis_scanline_fill.h"
#include "floodfill/KisLineArtRegions.h"

/**
 * Line-art fills on drawn cases: how much of the shape a fill from inside covers (missed) and how much it
 * spills beyond it (spilled). With KRITA_LINEART_OUT set, each case is written there as a picture.
 */
class KisLineArtFillTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void testGaps_data();
    void testGaps();
    void testHair();
    void testSketchy();
    void testThinShape();
    void testWideGap();
    void testRegions();
    void testRegionsAmongFlats();
    void testImage();
};

namespace
{
constexpr int side = 400;
/// Fill by the merge tree of the lines (KisLineArtRegions), with no gap, instead of the gap each case gives
bool byRegions = false;

struct Result {
    int missed {0};
    int spilled {0};
};

QImage blank()
{
    QImage image(side, side, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    return image;
}

KisPixelSelectionSP fill(const QImage &lines, const QPoint &seed, int gap, bool underLines = true)
{
    KisPaintDeviceSP device = new KisPaintDevice(KoColorSpaceRegistry::instance()->rgb8());
    device->convertFromQImage(lines, nullptr);
    KisFillPainter painter;
    painter.setFillThreshold(8);
    painter.setOpacitySpread(100);
    painter.setCloseGap(byRegions ? 0 : gap);
    painter.setLineArt(underLines, 4);
    painter.setLineArtRegions(byRegions);
    painter.setAntiAlias(false);
    painter.setCareForSelection(false);
    painter.setUseCompositing(true);
    painter.setWidth(side);
    painter.setHeight(side);
    return painter.createFloodSelection(new KisPixelSelection(), seed.x(), seed.y(), device, nullptr);
}

/// Missed: pixels of \p inside left out; spilled: pixels filled outside \p allowed
Result judge(const QString &caseName, const QImage &lines, KisPixelSelectionSP filled, const QImage &inside, const QImage &allowed)
{
    const QString name = byRegions ? "regions-" + caseName : caseName;
    const QImage mask = filled->convertToQImage(nullptr, 0, 0, side, side);
    Result result;
    QImage picture(side, side, QImage::Format_ARGB32);
    for (int y = 0; y < side; y++) {
        for (int x = 0; x < side; x++) {
            const bool on = qGray(mask.pixel(x, y)) > 127;
            const bool in = qAlpha(inside.pixel(x, y)) > 127;
            const bool ok = qAlpha(allowed.pixel(x, y)) > 0;
            if (in && !on) result.missed++;
            if (on && !ok) result.spilled++;
            const int ink = qAlpha(lines.pixel(x, y));
            QColor c = on ? (ok ? QColor(120, 200, 255) : QColor(255, 60, 60)) : (in ? QColor(255, 220, 0) : Qt::white);
            c = QColor::fromRgbF(c.redF() * (1 - ink / 255.0), c.greenF() * (1 - ink / 255.0), c.blueF() * (1 - ink / 255.0));
            picture.setPixel(x, y, c.rgb());
        }
    }
    const QString out = qEnvironmentVariable("KRITA_LINEART_OUT");
    if (!out.isEmpty()) picture.save(QDir(out).filePath(name + ".png"));
    // the case itself, for scoring other fills on it
    const QString cases = qEnvironmentVariable("KRITA_LINEART_CASES");
    if (!cases.isEmpty()) {
        lines.save(QDir(cases).filePath(name + "-lines.png"));
        inside.save(QDir(cases).filePath(name + "-inside.png"));
        allowed.save(QDir(cases).filePath(name + "-allowed.png"));
    }
    qInfo().noquote() << name << "missed" << result.missed << "spilled" << result.spilled;
    return result;
}

QImage shapeOf(const QPainterPath &path, qreal grow = 0)
{
    QImage image = blank();
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(Qt::black);
    if (grow > 0) p.setPen(QPen(Qt::black, 2 * grow, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    else p.setPen(Qt::NoPen);
    p.drawPath(path);
    return image;
}

QImage shrunk(const QPainterPath &path, qreal by)
{
    QImage image = shapeOf(path);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setCompositionMode(QPainter::CompositionMode_Clear);
    p.strokePath(path, QPen(Qt::black, 2 * by, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    return image;
}

void stroke(QPainter &p, const QPainterPath &path, qreal width)
{
    p.strokePath(path, QPen(QColor(20, 20, 20), width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
}

/// A circle of radius 140 drawn \p width wide with an opening \p opening wide at its right
QImage ring(int opening, qreal width)
{
    QImage lines = blank();
    QPainter p(&lines);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal radius = 140;
    // the opening is the space between the round ends
    const qreal half = qRadiansToDegrees(std::asin(qMin(1.0, (opening + width) / 2.0 / radius)));
    QPainterPath arc;
    const QRectF box(200 - radius, 200 - radius, 2 * radius, 2 * radius);
    arc.arcMoveTo(box, half);
    arc.arcTo(box, half, 360 - 2 * half);
    stroke(p, arc, width);
    return lines;
}
} // namespace

void KisLineArtFillTest::testGaps_data()
{
    QTest::addColumn<int>("opening");
    QTest::addColumn<qreal>("width");
    QTest::addColumn<int>("gap");
    QTest::newRow("closed") << 0 << 3.0 << 6;
    QTest::newRow("4 in 8") << 4 << 3.0 << 8;
    QTest::newRow("10 in 12") << 10 << 4.0 << 12;
    QTest::newRow("20 in 24") << 20 << 4.0 << 24;
    QTest::newRow("30 in 32") << 30 << 6.0 << 32;
    QTest::newRow("50 in 56") << 50 << 6.0 << 56;
    QTest::newRow("thin 2 in 4") << 2 << 1.5 << 4;
}

namespace
{
void ringCase(int opening, qreal width, int gap)
{
    const QImage lines = ring(opening, width);
    QPainterPath circle;
    circle.addEllipse(QPointF(200, 200), 140, 140);
    const QString name = QString("ring-%1-%2").arg(opening).arg(gap);
    const Result r = judge(name, lines, fill(lines, QPoint(200, 200), gap), shrunk(circle, width / 2 + 1), shapeOf(circle, width / 2 + 1));
    QVERIFY2(r.missed < 50, qPrintable(QString("missed %1").arg(r.missed)));
    QVERIFY2(r.spilled < 50, qPrintable(QString("spilled %1").arg(r.spilled)));
}

} // namespace

void KisLineArtFillTest::testGaps()
{
    QFETCH(int, opening);
    QFETCH(qreal, width);
    QFETCH(int, gap);
    ringCase(opening, width, gap);
}

void KisLineArtFillTest::testHair()
{
    // a lock of hair: an outline and strands inside it, drawn as many strokes with paper left between them
    QPainterPath outline;
    outline.moveTo(200, 40);
    outline.cubicTo(330, 50, 360, 200, 300, 360);
    outline.cubicTo(250, 300, 220, 330, 200, 370);
    outline.cubicTo(170, 320, 140, 310, 100, 360);
    outline.cubicTo(40, 200, 80, 50, 200, 40);
    QImage lines = blank();
    QPainter p(&lines);
    p.setRenderHint(QPainter::Antialiasing);
    stroke(p, outline, 3);
    QRandomGenerator random(7);
    p.setClipPath(outline);
    for (int i = 0; i < 22; i++) {
        const qreal x = 75 + i * 12 + random.bounded(3.0);
        QPainterPath strand;
        strand.moveTo(200 + (x - 200) * 0.5, 45);
        strand.cubicTo(x - 20 + random.bounded(40.0), 140, x - 20 + random.bounded(40.0), 260, x + random.bounded(20.0) - 10, 360);
        stroke(p, strand, 2 + random.bounded(3.0));
    }
    p.end();
    // a spot between strands
    QPoint seed(200, 200);
    for (int dx = 0; dx < 40 && qAlpha(lines.pixel(seed)) > 0; dx++) seed = QPoint(200 + dx, 200);
    const Result r = judge("hair", lines, fill(lines, seed, 8), shrunk(outline, 3), shapeOf(outline, 2.5));
    QVERIFY2(r.missed < 200, qPrintable(QString("missed %1").arg(r.missed)));
    QVERIFY2(r.spilled < 50, qPrintable(QString("spilled %1").arg(r.spilled)));
    // filled from the paper beside it, the hair stays out
    QImage outside = blank();
    outside.fill(Qt::black);
    {
        QPainter q(&outside);
        q.setCompositionMode(QPainter::CompositionMode_DestinationOut);
        q.drawImage(0, 0, shrunk(outline, 2.5));
    }
    const Result beside = judge("hair-beside", lines, fill(lines, QPoint(20, 20), 8), blank(), outside);
    QVERIFY2(beside.spilled < 50, qPrintable(QString("spilled %1").arg(beside.spilled)));
}

void KisLineArtFillTest::testSketchy()
{
    // a box drawn in loose strokes that overshoot and fall short, with dust inside
    QImage lines = blank();
    QPainter p(&lines);
    p.setRenderHint(QPainter::Antialiasing);
    QRandomGenerator random(3);
    const QPointF corners[] = {{80, 80}, {320, 90}, {310, 320}, {90, 310}};
    for (int s = 0; s < 4; s++) {
        const QPointF a = corners[s], b = corners[(s + 1) % 4];
        for (int pass = 0; pass < 2; pass++) {
            const QPointF along = (b - a) / std::hypot(b.x() - a.x(), b.y() - a.y());
            const qreal from = -8 + random.bounded(14.0), to = -6 + random.bounded(14.0);
            QPainterPath line;
            line.moveTo(a - along * from + QPointF(random.bounded(3.0), random.bounded(3.0)));
            line.quadTo((a + b) / 2 + QPointF(random.bounded(6.0) - 3, random.bounded(6.0) - 3), b + along * to);
            stroke(p, line, 2 + random.bounded(2.0));
        }
    }
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(30, 30, 30));
    for (int i = 0; i < 25; i++) p.drawEllipse(QPointF(110 + random.bounded(180.0), 110 + random.bounded(180.0)), 0.8, 0.8);
    p.end();
    QPainterPath box;
    box.addPolygon(QPolygonF({corners[0], corners[1], corners[2], corners[3]}));
    box.closeSubpath();
    const Result r = judge("sketchy", lines, fill(lines, QPoint(200, 200), 12), shrunk(box, 6), shapeOf(box, 8));
    QVERIFY2(r.missed < 50, qPrintable(QString("missed %1").arg(r.missed)));
    QVERIFY2(r.spilled < 50, qPrintable(QString("spilled %1").arg(r.spilled)));
}

void KisLineArtFillTest::testThinShape()
{
    // a long thin shape with a small opening: closing gaps must not leave it out
    QPainterPath band;
    band.addRoundedRect(QRectF(60, 190, 280, 14), 7, 7);
    QImage lines = blank();
    QPainter p(&lines);
    p.setRenderHint(QPainter::Antialiasing);
    stroke(p, band, 2.5);
    p.setCompositionMode(QPainter::CompositionMode_Clear);
    p.fillRect(QRectF(200, 180, 3, 10), Qt::black);
    p.end();
    const Result r = judge("thin", lines, fill(lines, QPoint(120, 197), 8), shrunk(band, 2.5), shapeOf(band, 2.5));
    QVERIFY2(r.missed < 30, qPrintable(QString("missed %1").arg(r.missed)));
    QVERIFY2(r.spilled < 50, qPrintable(QString("spilled %1").arg(r.spilled)));
}

void KisLineArtFillTest::testWideGap()
{
    // a gap wider than the old limit closes when asked to
    const QImage lines = ring(70, 6);
    QPainterPath circle;
    circle.addEllipse(QPointF(200, 200), 140, 140);
    const Result r = judge("ring-wide", lines, fill(lines, QPoint(200, 200), 80), shrunk(circle, 4), shapeOf(circle, 4));
    QVERIFY2(r.missed < 50, qPrintable(QString("missed %1").arg(r.missed)));
    QVERIFY2(r.spilled < 50, qPrintable(QString("spilled %1").arg(r.spilled)));
}

void KisLineArtFillTest::testRegionsAmongFlats()
{
    // two open rings side by side: coloring one leaves the regions of the picture as they were
    QImage lines(side, side, QImage::Format_ARGB32_Premultiplied);
    lines.fill(Qt::white);
    auto rings = [&lines]() {
        QPainter p(&lines);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(Qt::black, 5));
        p.drawArc(QRect(20, 120, 160, 160), 30 * 16, 330 * 16);
        p.drawArc(QRect(220, 120, 160, 160), 200 * 16, 330 * 16);
    };
    rings();
    auto regionsOf = [](const QImage &image) {
        KisPaintDeviceSP device = new KisPaintDevice(KoColorSpaceRegistry::instance()->rgb8());
        device->convertFromQImage(image, nullptr);
        return KisLineArtRegions::of(device, image.rect());
    };
    const auto before = regionsOf(lines);
    QVERIFY(before);
    const QImage area = before->selectionAt(QPoint(100, 200), true)->convertToQImage(nullptr, 0, 0, side, side);
    for (const QColor &flat : {QColor(150, 240, 110), QColor(200, 120, 100), QColor(90, 90, 200)}) {
        {
            QPainter p(&lines);
            p.setPen(Qt::NoPen);
            p.setBrush(flat);
            p.drawEllipse(QRect(20, 120, 160, 160));
            // a light stroke across the flat parts nothing
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(Qt::white, 9));
            p.drawLine(20, 233, 180, 236);
        }
        rings();
        const auto after = regionsOf(lines);
        QVERIFY(after);
        QVERIFY(!after->isInk(QPoint(100, 200)));
        const QImage again = after->selectionAt(QPoint(100, 200), true)->convertToQImage(nullptr, 0, 0, side, side);
        int differ = 0;
        for (int y = 0; y < side; y++) {
            for (int x = 0; x < side; x++) differ += qGray(area.pixel(x, y)) != qGray(again.pixel(x, y));
        }
        QVERIFY2(differ < 200, qPrintable(QString::number(differ)));
        QVERIFY(after->regionAt(QPoint(300, 200)) != after->regionAt(QPoint(200, 20)));
    }
}

void KisLineArtFillTest::testRegions()
{
    // every drawn case again, its regions found with no gap given
    byRegions = true;
    const int rings[][3] = {{0, 3, 6}, {4, 3, 8}, {10, 4, 12}, {20, 4, 24}, {30, 6, 32}, {50, 6, 56}};
    for (const auto &r : rings) ringCase(r[0], r[1], r[2]);
    ringCase(2, 1.5, 4);
    testHair();
    testSketchy();
    testThinShape();
    testWideGap();
    byRegions = false;
}

void KisLineArtFillTest::testImage()
{
    // a drawing of one's own: KRITA_LINEART_IMAGE, seeds as "x,y,gap;x,y,gap" in KRITA_LINEART_SEEDS (gap 0: by the merge
    // tree of its lines), each fill written to KRITA_LINEART_OUT over the drawing
    const QString path = qEnvironmentVariable("KRITA_LINEART_IMAGE");
    if (path.isEmpty()) QSKIP("no KRITA_LINEART_IMAGE");
    const QImage lines = QImage(path).convertToFormat(QImage::Format_ARGB32);
    QVERIFY(!lines.isNull());
    KisPaintDeviceSP device = new KisPaintDevice(KoColorSpaceRegistry::instance()->rgb8());
    device->convertFromQImage(lines, nullptr);
    const QStringList seeds = qEnvironmentVariable("KRITA_LINEART_SEEDS").split(';', Qt::SkipEmptyParts);
    for (int i = 0; i < seeds.size(); i++) {
        const QStringList parts = seeds[i].split(',');
        QCOMPARE(parts.size(), 3);
        const QPoint seed(parts[0].toInt(), parts[1].toInt());
        KisFillPainter painter;
        painter.setFillThreshold(8);
        painter.setOpacitySpread(100);
        painter.setCloseGap(parts[2].toInt());
        painter.setLineArt(true, 4);
        painter.setLineArtRegions(true);
        painter.setAntiAlias(false);
        painter.setCareForSelection(false);
        painter.setUseCompositing(true);
        painter.setWidth(lines.width());
        painter.setHeight(lines.height());
        QElapsedTimer timer;
        timer.start();
        KisPixelSelectionSP filled;
        if (parts[2].toInt() == 0) {
            // the area the lines enclose, also from a seed on a line (the area beside it)
            const QSharedPointer<const KisLineArtRegions> regions = KisLineArtRegions::of(device, lines.rect());
            QVERIFY(regions);
            filled = regions->selectionAt(seed, true);
        } else if (qEnvironmentVariableIsSet("KRITA_LINEART_FLOOD_ONLY")) {
            // Krita's flood alone, before the fill reaches under the lines
            filled = new KisPixelSelection();
            KisScanlineFill flood(device, seed, lines.rect());
            flood.setThreshold(8);
            flood.setCloseGap(parts[2].toInt());
            flood.fillSelection(filled);
        } else {
            filled = painter.createFloodSelection(new KisPixelSelection(), seed.x(), seed.y(), device, nullptr);
        }
        const qint64 ms = timer.elapsed();
        const QImage mask = filled->convertToQImage(nullptr, 0, 0, lines.width(), lines.height());
        QImage picture(lines.size(), QImage::Format_ARGB32);
        picture.fill(Qt::white);
        QPainter p(&picture);
        QImage tint(lines.size(), QImage::Format_ARGB32);
        tint.fill(QColor(255, 90, 60));
        tint.setAlphaChannel(mask.convertToFormat(QImage::Format_Grayscale8));
        p.drawImage(0, 0, tint);
        p.drawImage(0, 0, lines);
        p.end();
        qInfo().noquote() << seeds[i] << ms << "ms";
        const QString out = qEnvironmentVariable("KRITA_LINEART_OUT");
        if (!out.isEmpty()) picture.scaled(lines.size() / 3, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(QDir(out).filePath(QString("image-%1.png").arg(i)));
    }
}

SIMPLE_TEST_MAIN(KisLineArtFillTest)

#include "KisLineArtFillTest.moc"
