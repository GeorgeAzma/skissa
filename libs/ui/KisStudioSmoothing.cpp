/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioSmoothing.h"
#include "KisStudioPenPreview.h"
#include "KisSettingsRegistry.h"
#include "KisStudioTools.h"

#include <QAction>
#include <QHBoxLayout>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QPointer>
#include <QPropertyAnimation>
#include <QScreen>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>

#include <klocalizedstring.h>

#include <KConfigGroup>
#include <KSharedConfig>
#include <KisModernStyle.h>
#include <KoToolBase.h>
#include <KoCanvasController.h>
#include <KoToolManager.h>
#include <brushengine/kis_paintop_preset.h>
#include <kactioncollection.h>
#include <kis_icon_utils.h>

#include "KisMainWindow.h"
#include "KisViewManager.h"
#include "kis_canvas2.h"
#include "kis_canvas_resource_provider.h"
#include "kis_painting_assistants_decoration.h"
#include "kis_config.h"
#include "tool/kis_tool_freehand.h"
#include "widgets/KisStudioChips.h"
#include "widgets/KisStudioValueRow.h"

namespace {

KisToolFreehand *brushTool(KisMainWindow *mainWindow)
{
    KisViewManager *view = mainWindow ? mainWindow->viewManager() : nullptr;
    if (!view || !view->canvasBase()) return nullptr;
    const QString id = view->toolManager()->activeToolId();
    // the tools with smoothing in their options
    if (id != QLatin1String("KritaShape/KisToolBrush") && id != QLatin1String("KritaShape/KisToolMultiBrush")) return nullptr;
    return dynamic_cast<KisToolFreehand *>(view->toolManager()->toolById(view->canvasBase(), id));
}

/// The line steadied in the pictures of it when the artist hasn't drawn one yet, as large as it is drawn on screen
constexpr qreal previewWidth = 320;
constexpr qreal previewHeight = 85;

/// A quick line of handwriting, small loops and all, with a hand's tremor and its pressure wavering: slow and light where it starts and ends
QVector<KisPenSample> handLine()
{
    QVector<KisPenSample> line;
    const int count = 260;
    const qreal duration = 1300.0;
    for (int i = 0; i < count; i++) {
        const qreal t = i / qreal(count - 1);
        const qreal u = t * t * (3 - 2 * t);
        const qreal tremorX = 0.9 * std::sin(t * 2 * M_PI * 17 + 2);
        const qreal tremorY = 1.1 * (std::sin(t * 2 * M_PI * 13) + 0.6 * std::sin(t * 2 * M_PI * 21 + 1.3) + 0.4 * std::sin(t * 2 * M_PI * 34 + 0.7));
        KisPenSample sample;
        // cursive loops, like "eeee" on a gently rising and falling line
        const qreal turn = u * 2 * M_PI * 5;
        sample.pos = QPointF(20 + 280 * u - 15 * std::sin(turn) + tremorX,
                             47 - 13 * std::cos(turn) - 8 * std::sin(u * 2 * M_PI * 0.8) + tremorY);
        const qreal in = qMin(1.0, t / 0.1);
        const qreal out = qMin(1.0, (1 - t) / 0.18);
        const qreal envelope = in * in * (3 - 2 * in) * out * out * (3 - 2 * out);
        // a hand's pressure wavers, a few times a second
        const qreal waver = 0.12 * std::sin(t * 2 * M_PI * 5 + 0.4) + 0.05 * std::sin(t * 2 * M_PI * 9 + 1.7);
        sample.pressure = qBound(0.05, envelope * (0.72 + 0.18 * std::sin(u * 2 * M_PI * 1.3 + 1)) + waver * envelope, 1.0);
        sample.time = t * duration;
        line << sample;
    }
    return line;
}

/// The artist's last stroke, as the pen drew it on screen; empty before the first
QVector<KisPenSample> &lastStroke()
{
    static QVector<KisPenSample> stroke;
    return stroke;
}

using KisStudioPenPreview::ribbon;

/// \p raw as the brush lays it down (KisToolFreehandHelper::addSteady)
QVector<KisPenSample> steadied(const QVector<KisPenSample> &raw, qreal steadiness)
{
    KisSteadyLine line(steadiness, 1.0);
    line.begin(raw.first().pos, raw.first().time);
    QVector<KisPenSample> out {raw.first()};
    QVector<KisPenSample> added;
    auto lay = [&](const QVector<KisSteadyLine::Laid> &laid) {
        for (const KisSteadyLine::Laid &point : laid) {
            KisPenSample sample = added[out.size() - 1];
            sample.pos = point.pos;
            out << sample;
        }
    };
    for (int i = 1; i < raw.size(); i++) {
        if (line.rested(raw[i].time)) lay(line.takeAll());
        if (line.add(raw[i].pos, raw[i].time)) added << raw[i];
        lay(line.takeReady());
    }
    lay(line.takeAll());
    return out;
}

/// The artist's last stroke (or a line of handwriting) in \p box as \p options make it, the pen's own path faint under it
void paintLine(QPainter &painter, const QRectF &box, const QColor &ink, KisSmoothingOptionsSP options)
{
    static const QVector<KisPenSample> hand = handLine();
    const bool own = !lastStroke().isEmpty();
    const QVector<KisPenSample> &raw = own ? lastStroke() : hand;

    QRectF bounds(0, 0, previewWidth, previewHeight);
    if (own) {
        QPolygonF path;
        for (const KisPenSample &sample : raw) path << sample.pos;
        bounds = path.boundingRect().adjusted(-1, -1, 1, 1);
    }
    const QRectF inside = box.adjusted(KisModernStyle::space3, KisModernStyle::space2, -KisModernStyle::space3, -KisModernStyle::space2);
    const qreal scale = qMin(1.5, qMin(inside.width() / bounds.width(), inside.height() / bounds.height()));
    auto map = [&](const QPointF &p) { return inside.center() + (p - bounds.center()) * scale; };

    QVector<KisPenSample> line = raw;
    if (options) {
        // as the helper does: a steadied line has the readings after each point too
        const bool steady = options->smoothingType() == KisSmoothingOptions::STEADY;
        KisSteadyPressure pressure(options->pressureStrength());
        if (steady) {
            for (const KisPenSample &sample : raw) pressure.add(sample.pressure, sample.time);
        }
        for (KisPenSample &sample : line) {
            if (!steady) pressure.add(sample.pressure, sample.time);
            sample.pressure = pressure.at(sample.time);
        }
        if (options->smoothingType() == KisSmoothingOptions::STEADY) line = steadied(line, options->steadiness());
    }

    QPainterPath pen;
    pen.moveTo(map(raw.first().pos));
    for (int i = 1; i < raw.size(); i++) pen.lineTo(map(raw[i].pos));
    QColor faint = KisModernStyle::secondaryInk(ink);
    faint.setAlphaF(faint.alphaF() * 0.7);
    painter.setPen(QPen(faint, 1.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(pen);

    // as wide as the pen presses, without the points it stood still on
    QVector<QPointF> points;
    QVector<qreal> widths;
    for (const KisPenSample &sample : line) {
        const QPointF at = map(sample.pos);
        if (!points.isEmpty() && QLineF(points.last(), at).length() < 0.3) continue;
        points << at;
        widths << 0.8 + 2.7 * sample.pressure;
    }
    painter.setPen(Qt::NoPen);
    painter.setBrush(ink);
    painter.drawPath(ribbon(points, widths));
}

/// The line with the smoothing as it is set, on the Stroke tab
class SmoothingPreview : public QWidget
{
    Q_OBJECT
public:
    explicit SmoothingPreview(QPointer<KisMainWindow> mainWindow, QWidget *parent)
        : QWidget(parent)
        , m_mainWindow(mainWindow)
    {
        setFixedHeight(96);
        connect(KisStudioSmoothing::instance(), &KisStudioSmoothing::sigStrokeDrawn, this, qOverload<>(&QWidget::update));
        all() << this;
    }

    ~SmoothingPreview() override
    {
        all().removeOne(this);
    }

    /// Whether one is in sight
    static bool shown()
    {
        return std::any_of(all().cbegin(), all().cend(), [](SmoothingPreview *preview) { return preview->isVisible(); });
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QColor ink = palette().color(QPalette::WindowText);
        QColor ground = ink;
        ground.setAlphaF(0.05);
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        painter.fillPath(KisModernStyle::squircle(box, KisModernStyle::tileRadius), ground);
        paintLine(painter, box, ink, KisStudioSmoothing::options(m_mainWindow));
    }

private:
    static QList<SmoothingPreview *> &all()
    {
        static QList<SmoothingPreview *> previews;
        return previews;
    }

    QPointer<KisMainWindow> m_mainWindow;
};

/// The same line floating beside what is dragged, while the amount changes away from the Stroke tab
class LineView : public QWidget
{
public:
    explicit LineView(KisMainWindow *mainWindow)
        : QWidget(mainWindow, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowTransparentForInput | Qt::NoDropShadowWindowHint)
        , m_mainWindow(mainWindow)
        , m_fade(this, "windowOpacity")
    {
        setObjectName(QStringLiteral("studioSteadyView"));
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setFixedSize(320, 112);
        m_fade.setEasingCurve(KisModernStyle::motionCurve());
        m_fade.setDuration(KisModernStyle::exitDuration);
        m_fade.setEndValue(0.0);
        QObject::connect(&m_fade, &QPropertyAnimation::finished, this, &QWidget::hide);
        m_linger.setSingleShot(true);
        m_linger.setInterval(700);
        QObject::connect(&m_linger, &QTimer::timeout, this, [this]() {
            m_fade.setStartValue(windowOpacity());
            m_fade.start();
        });
    }

    void present(const QRect &beside)
    {
        QPoint at(beside.center().x() - width() / 2, beside.bottom() + KisModernStyle::space2);
        if (QScreen *screen = m_mainWindow ? m_mainWindow->screen() : nullptr) {
            const QRect area = screen->availableGeometry();
            if (at.y() + height() > area.bottom()) at.setY(beside.top() - KisModernStyle::space2 - height());
            at.setX(qBound(area.left(), at.x(), qMax(area.left(), area.right() - width())));
        }
        move(at);
        m_fade.stop();
        setWindowOpacity(1.0);
        show();
        update();
        m_linger.start();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QColor ground = palette().color(QPalette::Window);
        ground.setAlphaF(1.0);
        painter.fillPath(KisModernStyle::squircle(box, KisModernStyle::cardRadius), ground);
        paintLine(painter, box, palette().color(QPalette::WindowText), KisStudioSmoothing::options(m_mainWindow));
    }

private:
    QPointer<KisMainWindow> m_mainWindow;
    QPropertyAnimation m_fade;
    QTimer m_linger;
};

/// The settings a brush keeps of its smoothing, as one line of text. An earlier Skissa reads the steadiness as weighted.
QString remembered(const KisSmoothingOptions &options)
{
    const KisSmoothingOptions::SmoothingType type = options.smoothingType();
    return QStringList({QString::number(int(type == KisSmoothingOptions::STEADY ? KisSmoothingOptions::WEIGHTED_SMOOTHING : type)),
                        QString::number(options.smoothnessDistanceMin()),
                        QString::number(options.smoothnessDistanceMax()), QString::number(options.tailAggressiveness()),
                        QStringLiteral("s") + QString::number(options.pressureStrength()), QString::number(int(options.useScalableDistance())),
                        QString::number(options.delayDistance()), QString::number(int(options.useDelayDistance())),
                        QString::number(int(options.finishStabilizedCurve())), QString::number(int(options.stabilizeSensors())),
                        QString::number(int(options.smoothnessDistanceKeepAspectRatio())),
                        QStringLiteral("y") + QString::number(options.steadiness())})
        .join(QLatin1Char(';'));
}

/// What a brush remembers that comes back: the kind, the steadiness and the pressure's evening
struct Remembered {
    KisSmoothingOptions::SmoothingType type;
    qreal steadiness;
    qreal pressure;

    bool operator==(const Remembered &other) const
    {
        return type == other.type && qAbs(pressure - other.pressure) < 1e-3
            && (type != KisSmoothingOptions::STEADY || qAbs(steadiness - other.steadiness) < 1e-3);
    }
};

std::optional<Remembered> read(const QString &text)
{
    const QStringList parts = text.split(QLatin1Char(';'));
    if (parts.size() < 10) return std::nullopt;
    Remembered kept;
    kept.type = KisSmoothingOptions::SmoothingType(qBound(0, parts[0].toInt(), 4));
    // a strength, or Krita's switch as remembered before there was one
    if (parts[4].startsWith(QLatin1Char('s'))) kept.pressure = parts[4].mid(1).toDouble();
    else kept.pressure = parts[4].toInt() ? 0.5 : 0.0;
    const bool weighted = kept.type == KisSmoothingOptions::WEIGHTED_SMOOTHING || kept.type == KisSmoothingOptions::STABILIZER;
    if (parts.size() > 11 && parts[11].startsWith(QLatin1Char('y'))) {
        kept.steadiness = parts[11].mid(1).toDouble();
    } else {
        kept.steadiness = weighted ? KisSmoothingOptions::steadinessFrom(kept.type, parts[1].toDouble()) : KisSmoothingOptions::defaultSteadiness;
    }
    if (weighted) kept.type = KisSmoothingOptions::STEADY;
    return kept;
}

bool recall(const QString &text, KisSmoothingOptions &options)
{
    const std::optional<Remembered> kept = read(text);
    if (!kept) return false;
    options.setSmoothingType(kept->type);
    options.setSteadiness(kept->steadiness);
    options.setPressureStrength(kept->pressure);
    return true;
}

KConfigGroup memory()
{
    return KSharedConfig::openConfig()->group("StudioBrushSmoothing");
}

/// The smoothing of every brush the artist hasn't given one of its own, under a key no brush file has
const QString sharedKey = QStringLiteral("<shared>");

/// Remembers the smoothing of each brush it was changed for, and gives a brush its own when it is picked
class SmoothingMemory : public QObject
{
    Q_OBJECT
public:
    explicit SmoothingMemory(KisMainWindow *mainWindow)
        : QObject(mainWindow)
        , m_mainWindow(mainWindow)
    {
        if (KoToolManager *tools = KisStudioTools::manager(mainWindow)) {
            connect(tools, &KoToolManager::changedTool, this, [this]() { follow(); });
        }
        connect(KisStudioSmoothing::instance(), &KisStudioSmoothing::sigChangedIn, this, [this](KisMainWindow *window) {
            if (window == m_mainWindow) save();
        });
        connect(KisStudioSmoothing::instance(), &KisStudioSmoothing::sigForgotten, this, [this]() { follow(); });
        QTimer::singleShot(0, this, [this]() { follow(); });
    }

public Q_SLOTS:
    /// Changed in this window's tool's own options
    void toolChanged()
    {
        save();
    }

public:

    /// The brush in use, once the view has its resources
    void watchResources()
    {
        KisViewManager *view = m_mainWindow ? m_mainWindow->viewManager() : nullptr;
        KisCanvasResourceProvider *resources = view ? view->canvasResourceProvider() : nullptr;
        if (!resources || resources == m_resources) return;
        m_resources = resources;
        connect(resources, &KisCanvasResourceProvider::sigPaintOpPresetChanged, this, [this]() { follow(); });
    }

private:
    KisPaintOpPresetSP currentPreset() const
    {
        KisViewManager *view = m_mainWindow ? m_mainWindow->viewManager() : nullptr;
        return view && view->canvasResourceProvider() ? view->canvasResourceProvider()->currentPreset() : nullptr;
    }

    /// The brush's file, which stays when the brush is renamed; its name for one not saved yet
    QString presetKey() const
    {
        KisPaintOpPresetSP preset = currentPreset();
        if (!preset) return QString();
        return preset->filename().isEmpty() ? preset->name() : preset->filename();
    }

    /// The artist changed the smoothing: from now on it is the brush's own
    void save()
    {
        if (m_applying || m_preset.isEmpty() || !m_options) return;
        memory().writeEntry(m_preset, remembered(*m_options));
        KisSettingsRegistry::instance()->scheduleSync();
    }

    /// A brush or tool picked: the smoothing goes with its brush
    void follow()
    {
        watchResources();
        m_options = KisStudioSmoothing::options(m_mainWindow);
        m_preset = presetKey();
        if (!m_options || m_preset.isEmpty()) return;
        KoToolManager *tools = m_mainWindow->viewManager()->toolManager();
        if (KoToolBase *tool = tools->toolById(m_mainWindow->viewManager()->canvasBase(), tools->activeToolId())) {
            // changed in the tool's own options: kept as well
            for (const char *name : {"smoothingTypeChanged()", "smoothnessQualityChanged()", "smoothnessFactorChanged()", "smoothPressureChanged()",
                                     "useDelayDistanceChanged()", "delayDistanceChanged()", "finishStabilizedCurveChanged()",
                                     "stabilizeSensorsChanged()", "useScalableDistanceChanged()"}) {
                if (tool->metaObject()->indexOfSignal(name) < 0) continue;
                // as SIGNAL() writes it
                const QByteArray signal = QByteArray("2") + name;
                connect(tool, signal.constData(), this, SLOT(toolChanged()), Qt::UniqueConnection);
                connect(tool, signal.constData(), KisStudioSmoothing::instance(), SIGNAL(sigToolChanged()), Qt::UniqueConnection);
            }
        }
        KConfigGroup kept = memory();
        // what brushes without their own share: the smoothing in use when that was first needed
        if (!kept.hasKey(sharedKey)) {
            kept.writeEntry(sharedKey, remembered(*m_options));
            KisSettingsRegistry::instance()->scheduleSync();
        }
        QString own = kept.readEntry(m_preset, QString());
        // kept by the brush's name before
        if (own.isEmpty() && currentPreset()) own = kept.readEntry(currentPreset()->name(), QString());
        if (own.isEmpty()) own = kept.readEntry(sharedKey, QString());
        if (own.isEmpty()) return;
        m_applying = true;
        if (recall(own, *m_options)) KisStudioSmoothing::changed(m_mainWindow);
        m_applying = false;
    }

    QPointer<KisMainWindow> m_mainWindow;
    QPointer<KisCanvasResourceProvider> m_resources;
    KisSmoothingOptionsSP m_options;
    QString m_preset;
    bool m_applying {false};
};

QStringList brushTools()
{
    return {QStringLiteral("KritaShape/KisToolBrush"), QStringLiteral("KritaShape/KisToolDyna"), QStringLiteral("KritaShape/KisToolMultiBrush")};
}

QObject *activeTool(KisMainWindow *mainWindow)
{
    KisViewManager *view = mainWindow ? mainWindow->viewManager() : nullptr;
    if (!view || !view->canvasBase()) return nullptr;
    return view->toolManager()->toolById(view->canvasBase(), view->toolManager()->activeToolId());
}

} // namespace

KisStudioSmoothing *KisStudioSmoothing::instance()
{
    static KisStudioSmoothing *smoothing = new KisStudioSmoothing();
    return smoothing;
}

namespace {
/// changed() is running: the tool's options reading the change back say nothing new
int changing = 0;
}

bool KisStudioSmoothing::hasOwn(KisPaintOpPresetSP preset)
{
    if (!preset) return false;
    const KConfigGroup kept = memory();
    QString own = kept.readEntry(preset->filename().isEmpty() ? preset->name() : preset->filename(), QString());
    if (own.isEmpty()) own = kept.readEntry(preset->name(), QString());
    if (own.isEmpty()) return false;
    const std::optional<Remembered> mine = read(own);
    const std::optional<Remembered> shared = read(kept.readEntry(sharedKey, QString()));
    return !mine || !shared || !(*mine == *shared);
}

void KisStudioSmoothing::forget(KisPaintOpPresetSP preset)
{
    if (!preset) return;
    KConfigGroup kept = memory();
    if (!preset->filename().isEmpty()) kept.deleteEntry(preset->filename());
    kept.deleteEntry(preset->name());
    KisSettingsRegistry::instance()->scheduleSync();
    Q_EMIT instance()->sigForgotten();
}

void KisStudioSmoothing::watch(KisMainWindow *mainWindow)
{
    new SmoothingMemory(mainWindow);
    // a change made in the tool's own options shows on the chip and in the editor too
    static bool forwarding = false;
    if (!forwarding) {
        forwarding = true;
        connect(instance(), &KisStudioSmoothing::sigToolChanged, instance(), []() {
            if (!changing) Q_EMIT instance()->sigChanged();
        });
    }
}

KisSmoothingOptionsSP KisStudioSmoothing::options(KisMainWindow *mainWindow)
{
    KisToolFreehand *tool = brushTool(mainWindow);
    return tool ? tool->smoothingOptions() : KisSmoothingOptionsSP();
}

void KisStudioSmoothing::strokeDrawn(const QVector<KisPenSample> &path)
{
    // a dot or a tick shows nothing; of a long scribble, its end
    constexpr int most = 800;
    if (path.size() < 20) return;
    QVector<KisPenSample> stroke = path.mid(qMax(0, path.size() - most));
    QPolygonF points;
    for (const KisPenSample &sample : stroke) points << sample.pos;
    const QRectF bounds = points.boundingRect();
    if (qMax(bounds.width(), bounds.height()) < 60) return;
    lastStroke() = stroke;
    Q_EMIT instance()->sigStrokeDrawn();
}

void KisStudioSmoothing::showLine(KisMainWindow *mainWindow, const QRect &beside)
{
    if (!mainWindow || SmoothingPreview::shown()) return;
    static QPointer<LineView> view;
    if (view && view->parentWidget() != mainWindow) delete view;
    if (!view) view = new LineView(mainWindow);
    view->present(beside);
}

KisSmoothingOptionsSP KisStudioSmoothing::brushOptions(KoCanvasBase *canvas)
{
    KisCanvas2 *kisCanvas = dynamic_cast<KisCanvas2 *>(canvas);
    KisViewManager *view = kisCanvas ? kisCanvas->viewManager() : nullptr;
    if (!view || !view->toolManager()) return KisSmoothingOptionsSP();
    KisToolFreehand *tool = dynamic_cast<KisToolFreehand *>(
        view->toolManager()->toolById(canvas, QStringLiteral("KritaShape/KisToolBrush")));
    return tool ? tool->smoothingOptions() : KisSmoothingOptionsSP();
}

qreal KisStudioSmoothing::amount(KisMainWindow *mainWindow)
{
    KisSmoothingOptionsSP options = KisStudioSmoothing::options(mainWindow);
    if (!options) return -1;
    return options->smoothingType() == KisSmoothingOptions::STEADY ? options->steadiness() : 0;
}

void KisStudioSmoothing::setAmount(KisMainWindow *mainWindow, qreal amount)
{
    KisSmoothingOptionsSP options = KisStudioSmoothing::options(mainWindow);
    if (!options) return;
    // as fine as it is shown
    amount = qRound(100 * qBound(0.0, amount, 1.0)) / 100.0;
    if (qFuzzyCompare(1 + amount, 1 + KisStudioSmoothing::amount(mainWindow))) return;
    if (amount > 0) options->setSteadiness(amount);
    options->setSmoothingType(amount > 0 ? KisSmoothingOptions::STEADY : KisSmoothingOptions::SIMPLE_SMOOTHING);
    changed(mainWindow);
}

QString KisStudioSmoothing::text(KisMainWindow *mainWindow)
{
    return i18nc("how steady the line is made", "%1%", qRound(100 * qMax(0.0, amount(mainWindow))));
}

void KisStudioSmoothing::setType(KisMainWindow *mainWindow, KisSmoothingOptions::SmoothingType type)
{
    KisSmoothingOptionsSP options = KisStudioSmoothing::options(mainWindow);
    if (!options) return;
    options->setSmoothingType(type);
    changed(mainWindow);
}

void KisStudioSmoothing::changed(KisMainWindow *mainWindow)
{
    changing++;
    if (KisToolFreehand *tool = brushTool(mainWindow)) {
        // its options are made on first use; they read the smoothing back
        tool->optionWidgets();
        tool->updateSettingsViews();
    }
    changing--;
    Q_EMIT instance()->sigChangedIn(mainWindow);
    Q_EMIT instance()->sigChanged();
}

void KisStudioSmoothing::reset(KisMainWindow *mainWindow)
{
    KisSmoothingOptionsSP options = KisStudioSmoothing::options(mainWindow);
    if (!options) return;
    options->setSteadiness(KisSmoothingOptions::defaultSteadiness);
    options->setSmoothingType(KisSmoothingOptions::STEADY);
    changed(mainWindow);
}

bool KisStudioSmoothing::pixelBrush(KisMainWindow *mainWindow)
{
    KisViewManager *view = mainWindow ? mainWindow->viewManager() : nullptr;
    KisPaintOpPresetSP preset = view && view->canvasResourceProvider() ? view->canvasResourceProvider()->currentPreset() : nullptr;
    if (!preset) return false;
    if (preset->name().contains(QLatin1String("pixel"), Qt::CaseInsensitive)) return true;
    // a hard tip without anti-aliasing paints whole pixels
    const QString tip = preset->settings() ? preset->settings()->getString(QStringLiteral("brush_definition")) : QString();
    return tip.contains(QLatin1String("type=\"auto_brush\"")) && tip.contains(QLatin1String("antialiasEdges=\"0\""))
        && tip.contains(QLatin1String("hfade=\"1\"")) && tip.contains(QLatin1String("vfade=\"1\""));
}

struct KisStudioStrokePage::Private
{
    QPointer<KisMainWindow> mainWindow;
    QVBoxLayout *layout {nullptr};
    /// What the rows were built for, to rebuild only when that changes
    QString shown;
    /// While a row is being dragged, its own change doesn't rebuild the rows
    bool changing {false};
    SmoothingPreview *preview {nullptr};
};

bool KisStudioStrokePage::applies(KisMainWindow *mainWindow)
{
    return mainWindow && brushTools().contains(KisStudioTools::activeToolId());
}

KisStudioStrokePage::KisStudioStrokePage(KisMainWindow *mainWindow, QWidget *parent)
    : QWidget(parent)
    , d(new Private)
{
    d->mainWindow = mainWindow;
    d->layout = new QVBoxLayout(this);
    d->layout->setContentsMargins(0, 0, 0, 0);
    d->layout->setSpacing(KisModernStyle::space1);
    connect(KisStudioSmoothing::instance(), &KisStudioSmoothing::sigChanged, this, &KisStudioStrokePage::rebuild);
    if (KoToolManager *tools = KisStudioTools::manager(mainWindow)) {
        connect(tools, &KoToolManager::changedTool, this, &KisStudioStrokePage::rebuild);
    }
    rebuild();
}

KisStudioStrokePage::~KisStudioStrokePage()
{
    delete d;
}

void KisStudioStrokePage::rebuild()
{
    KisSmoothingOptionsSP options = KisStudioSmoothing::options(d->mainWindow);
    QObject *tool = activeTool(d->mainWindow);
    KisViewManager *view = d->mainWindow ? d->mainWindow->viewManager() : nullptr;
    KisCanvas2 *canvas = view ? view->canvasBase() : nullptr;
    const bool guides = tool && tool->property("assistantSnapping").isValid() && canvas && canvas->paintingAssistantsDecoration()
        && !canvas->paintingAssistantsDecoration()->assistants().isEmpty();
    KisSmoothingOptions::SmoothingType type = options ? options->smoothingType() : KisSmoothingOptions::NO_SMOOTHING;
    if (type == KisSmoothingOptions::NO_SMOOTHING) type = KisSmoothingOptions::SIMPLE_SMOOTHING;
    const bool pixel = options && (type == KisSmoothingOptions::PIXEL_PERFECT || KisStudioSmoothing::pixelBrush(d->mainWindow));

    if (d->preview) d->preview->update();
    // a row's own change keeps the rows, so the drag goes on
    // all it shows but the values of the rows, which follow without a rebuild (one may be dragged)
    QString shown = KisStudioTools::activeToolId() + QStringLiteral(" %1 %2 %3 %4").arg(bool(options)).arg(type == KisSmoothingOptions::PIXEL_PERFECT).arg(guides).arg(pixel);
    if (options) {
        shown += QStringLiteral(" %1 %2").arg(options->pressureStrength()).arg(quintptr(options.data()));
    }
    if (QAction *shapes = d->mainWindow ? d->mainWindow->actionCollection()->action(QStringLiteral("stroke_shapes")) : nullptr) {
        shown += shapes->isChecked() ? QStringLiteral(" shapes") : QString();
    }
    if (guides) {
        shown += QStringLiteral(" %1 %2 %3 %4").arg(tool->property("assistantSnapping").toBool()).arg(tool->property("magnetism").toInt())
                     .arg(tool->property("onlyOneAssistant").toBool()).arg(tool->property("snapEraser").toBool());
    }
    if (d->changing || shown == d->shown) {
        Q_FOREACH (KisStudioValueRow *row, findChildren<KisStudioValueRow *>()) {
            if (options && row->property("amount").toBool()) row->setValue(100 * KisStudioSmoothing::amount(d->mainWindow));
        }
        return;
    }
    d->shown = shown;
    d->preview = nullptr;
    while (QLayoutItem *item = d->layout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            widget->hide();
            widget->deleteLater();
        }
        delete item;
    }

    const QPointer<KisMainWindow> mainWindow = d->mainWindow;
    auto change = [this, mainWindow](std::function<void(KisSmoothingOptions &)> apply) {
        KisSmoothingOptionsSP options = KisStudioSmoothing::options(mainWindow);
        if (!options) return;
        apply(*options);
        d->changing = true;
        KisStudioSmoothing::changed(mainWindow);
        d->changing = false;
    };
    auto addRow = [this](const QString &name, const KisStudioValueRow::Range &range, qreal value, qreal reset) {
        auto *row = new KisStudioValueRow(name, this);
        row->setRange(range);
        row->setValue(value);
        row->setDefaultValue(reset);
        d->layout->addWidget(row);
        return row;
    };
    // on or off, following \p action when it is one
    auto addSwitch = [this](const QString &name, const QString &tip, bool on, std::function<void(bool)> apply, QAction *action = nullptr) {
        auto *row = new KisStudioChips(this);
        row->setSwitches(true);
        auto show = [row, name, tip](bool on) {
            KisStudioChips::Chip chip;
            chip.text = name;
            chip.toolTip = tip;
            chip.on = on;
            row->setProperty("on", on);
            row->setChips({chip});
        };
        show(on);
        connect(row, &KisStudioChips::clicked, this, [row, apply, show](int index) {
            if (index != 0) return;
            const bool next = !row->property("on").toBool();
            show(next);
            apply(next);
        });
        if (action) connect(action, &QAction::toggled, row, show);
        d->layout->addWidget(row);
    };

    if (options) {
        d->preview = new SmoothingPreview(d->mainWindow, this);
        d->layout->addWidget(d->preview);

        // a pixel perfect line follows the pen's own pixels
        if (type != KisSmoothingOptions::PIXEL_PERFECT) {
            KisStudioValueRow::Range steadiness;
            steadiness.maximum = 100;
            steadiness.suffix = QStringLiteral("%");
            auto *steady = addRow(i18nc("how steady the line is made", "Steady"), steadiness, 100 * KisStudioSmoothing::amount(mainWindow),
                                  100 * KisSmoothingOptions::defaultSteadiness);
            steady->setProperty("amount", true);
            connect(steady, &KisStudioValueRow::valueChanged, this, [this, mainWindow](qreal value) {
                d->changing = true;
                KisStudioSmoothing::setAmount(mainWindow, value / 100);
                d->changing = false;
            });
        }
        {
            // with any smoothing or none: wavering pressure is evened out on its own
            KisStudioValueRow::Range percent;
            percent.maximum = 100;
            percent.suffix = QStringLiteral("%");
            auto *pressure = addRow(i18nc("how much the pen's pressure is evened out", "Smooth pressure"), percent, options->pressureStrength() * 100, 0);
            pressure->setToolTip(i18nc("@info:tooltip", "Evens out a wavering line width"));
            connect(pressure, &KisStudioValueRow::valueChanged, this, [change](qreal value) {
                change([value](KisSmoothingOptions &options) {
                    options.setPressureStrength(value / 100);
                    options.setStabilizeSensors(value > 0);
                });
            });
        }
        if (pixel) {
            addSwitch(i18nc("pixel art lines without doubled corners", "Pixel perfect"), i18nc("@info:tooltip", "No doubled pixels at corners"),
                      type == KisSmoothingOptions::PIXEL_PERFECT, [mainWindow](bool on) {
                          KisStudioSmoothing::setType(mainWindow, on ? KisSmoothingOptions::PIXEL_PERFECT : KisSmoothingOptions::STEADY);
                      });
        }
    }

    // a stroke held still at its end becomes a clean shape
    if (QAction *shapes = d->mainWindow ? d->mainWindow->actionCollection()->action(QStringLiteral("stroke_shapes")) : nullptr) {
        addSwitch(i18nc("strokes become clean shapes", "Shapes"), shapes->toolTip(), shapes->isChecked(),
                  [shapes](bool on) { shapes->setChecked(on); }, shapes);
    }
    if (guides) {
        // snapping to the image's guides: off, or how strongly
        auto *line = new QWidget(this);
        auto *lineLayout = new QHBoxLayout(line);
        lineLayout->setContentsMargins(0, 0, 0, 0);
        lineLayout->setSpacing(KisModernStyle::hairline);
        KisStudioValueRow::Range percent;
        percent.maximum = 100;
        percent.suffix = QStringLiteral("%");
        const bool snapping = tool->property("assistantSnapping").toBool();
        auto *snap = new KisStudioValueRow(i18nc("lines drawn are pulled onto the image's guides", "Snap to guides"), line);
        snap->setRange(percent);
        snap->setValue(snapping ? tool->property("magnetism").toInt() / 10.0 : 0);
        snap->setValueText(snapping ? QString() : i18nc("snapping is off", "Off"));
        snap->setDefaultValue(0);
        snap->setToolTip(i18nc("@info:tooltip", "0% off → 100% on the guide"));
        const QPointer<QObject> target(tool);
        connect(snap, &KisStudioValueRow::valueChanged, this, [target, snap](qreal value) {
            if (!target) return;
            if (value > 0) target->setProperty("magnetism", qRound(value * 10));
            target->setProperty("assistantSnapping", value > 0);
            snap->setValueText(value > 0 ? QString() : i18nc("snapping is off", "Off"));
        });
        lineLayout->addWidget(snap, 1);
        auto *more = new QToolButton(line);
        more->setAutoRaise(true);
        more->setText(QStringLiteral("⋯"));
        more->setToolTip(i18nc("@info:tooltip", "More snapping"));
        more->setPopupMode(QToolButton::InstantPopup);
        auto *menu = new QMenu(more);
        QAction *single = menu->addAction(i18nc("@action:inmenu", "Snap to single line"));
        single->setCheckable(true);
        single->setChecked(tool->property("onlyOneAssistant").toBool());
        connect(single, &QAction::toggled, this, [target](bool on) {
            if (target) target->setProperty("onlyOneAssistant", on);
        });
        QAction *eraser = menu->addAction(i18nc("@action:inmenu", "Snap eraser"));
        eraser->setCheckable(true);
        eraser->setChecked(tool->property("snapEraser").toBool());
        connect(eraser, &QAction::toggled, this, [target](bool on) {
            if (target) target->setProperty("snapEraser", on);
        });
        more->setMenu(menu);
        lineLayout->addWidget(more);
        d->layout->addWidget(line);
    }

    // the brush tool's options are all here; Dyna and Multibrush have more of their own
    if (KisStudioTools::activeToolId() != QLatin1String("KritaShape/KisToolBrush")) {
        auto *rest = new KisStudioValueRow(i18nc("the rest of the tool's options", "Tool options"), this);
        rest->setDraggable(false);
        rest->setValueText(QStringLiteral("›"));
        connect(rest, &KisStudioValueRow::clicked, this, [mainWindow]() { Q_EMIT KisStudioSmoothing::instance()->sigToolOptionsRequested(mainWindow); });
        d->layout->addSpacing(KisModernStyle::space1);
        d->layout->addWidget(rest);
    }

    d->layout->activate();
    Q_EMIT sigResized();
}

#include "KisStudioSmoothing.moc"
