/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioGuides.h"

#include <cmath>

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QBoxLayout>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>

#include <KConfigGroup>
#include <KSharedConfig>

#include <KisModernStyle.h>
#include <kis_icon_utils.h>
#include <KisSettingsRegistry.h>
#include <KoToolManager.h>
#include <kactioncollection.h>
#include <klocalizedstring.h>

#include "KisDocument.h"
#include "KisMainWindow.h"
#include "KisStudioBarButtons.h"
#include "KisStudioGridCard.h"
#include "KisStudioItems.h"
#include "KisStudioSymmetry.h"
#include "KisStudioToolRail.h"
#include "KisView.h"
#include "KisViewManager.h"
#include "canvas/kis_canvas2.h"
#include "canvas/kis_coordinates_converter.h"
#include "canvas/kis_grid_config.h"
#include "kis_painting_assistants_decoration.h"
#include "tool/kis_tool.h"
#include "widgets/KisStudioChips.h"
#include "widgets/KisStudioPopup.h"
#include "widgets/KisStudioValueRow.h"

namespace
{

const QString guideToolId = QStringLiteral("KisAssistantTool");
constexpr int panelWidth = 296;
constexpr int tileHeight = 56;

enum Kind { Mirror, Radial, Tile, Line, Perspective, Ellipse, Curve, Grid, None = -1 };

struct Way {
    QString type;
    QString name;
};

/// The guides of a kind, as Krita's types
QVector<Way> waysOf(int kind)
{
    switch (kind) {
    case Line:
        return {{QStringLiteral("ruler"), i18nc("a line guide between two points", "Segment")},
                {QStringLiteral("infinite ruler"), i18nc("a line guide through two points, without end", "Endless")},
                {QStringLiteral("parallel ruler"), i18nc("lines parallel to a guide", "Parallel")}};
    case Perspective:
        return {{QStringLiteral("vanishing point"), i18nc("perspective guide", "1 point")},
                {QStringLiteral("two point"), i18nc("perspective guide", "2 point")},
                {QStringLiteral("perspective"), i18nc("perspective guide: a grid on a plane", "Grid")},
                {QStringLiteral("fisheye-point"), i18nc("perspective guide", "Fisheye")},
                {QStringLiteral("curvilinear-perspective"), i18nc("perspective guide: curved lines", "Curved")}};
    case Ellipse:
        return {{QStringLiteral("ellipse"), i18nc("an ellipse guide", "Ellipse")},
                {QStringLiteral("concentric ellipse"), i18nc("ellipses inside each other", "Concentric")},
                {QStringLiteral("perspective ellipse"), i18nc("an ellipse on a plane in perspective", "In perspective")}};
    case Curve:
        return {{QStringLiteral("spline"), i18nc("a guide: a spline", "Curve")}};
    default:
        return {};
    }
}

int kindOf(const QString &type)
{
    for (int kind : {Line, Perspective, Ellipse, Curve}) {
        for (const Way &way : waysOf(kind)) {
            if (way.type == type) return kind;
        }
    }
    return None;
}

KConfigGroup remembered()
{
    return KSharedConfig::openConfig()->group(QStringLiteral("StudioGuides"));
}

/// The way a kind was last laid, so it is laid again
QString rememberedWay(int kind)
{
    const QVector<Way> ways = waysOf(kind);
    const QString type = remembered().readEntry(QStringLiteral("way%1").arg(kind), ways.first().type);
    return kindOf(type) == kind ? type : ways.first().type;
}

QPen line(const QColor &ink, qreal width)
{
    return QPen(ink, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
}

/// A guide of Krita's type \p id, drawn as it lies on the canvas
void paintGuide(QPainter &p, qreal s, const QString &id, const QColor &ink)
{
    const QPen pen = line(ink, 1.4 * s);
    QPen thin = line(ink, 1.0 * s);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    auto dot = [&p, ink, s](qreal x, qreal y) {
        p.save();
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        p.drawEllipse(QPointF(x * s, y * s), 2.0 * s, 2.0 * s);
        p.restore();
    };
    auto seg = [&p, s](qreal x1, qreal y1, qreal x2, qreal y2) { p.drawLine(QPointF(x1 * s, y1 * s), QPointF(x2 * s, y2 * s)); };
    if (id == QLatin1String("ruler")) {
        seg(4, 16, 16, 4);
        dot(4, 16);
        dot(16, 4);
    } else if (id == QLatin1String("infinite ruler")) {
        seg(1, 19, 19, 1);
        dot(7, 13);
        dot(13, 7);
    } else if (id == QLatin1String("parallel ruler")) {
        seg(3, 12, 12, 3);
        dot(3, 12);
        dot(12, 3);
        p.setPen(thin);
        seg(7, 17, 17, 7);
    } else if (id == QLatin1String("vanishing point")) {
        p.setPen(thin);
        for (qreal x : {1.0, 7.0, 13.0, 19.0}) seg(10, 6, x, 18);
        dot(10, 6);
    } else if (id == QLatin1String("two point")) {
        p.setPen(thin);
        seg(2, 7, 18, 7);
        for (qreal y : {10.0, 17.0}) {
            seg(2, 7, 10, y);
            seg(18, 7, 10, y);
        }
        p.setPen(pen);
        seg(10, 10, 10, 17);
        dot(2, 7);
        dot(18, 7);
    } else if (id == QLatin1String("perspective")) {
        QPolygonF quad({QPointF(6 * s, 4 * s), QPointF(14 * s, 4 * s), QPointF(18.5 * s, 16 * s), QPointF(1.5 * s, 16 * s)});
        p.drawPolygon(quad);
        p.setPen(thin);
        seg(10, 4, 10, 16);
        seg(3.8, 9.6, 16.2, 9.6);
    } else if (id == QLatin1String("fisheye-point")) {
        p.drawEllipse(QPointF(10 * s, 10 * s), 8 * s, 8 * s);
        p.setPen(thin);
        p.drawEllipse(QPointF(10 * s, 10 * s), 3.5 * s, 8 * s);
        seg(2, 10, 18, 10);
    } else if (id == QLatin1String("curvilinear-perspective")) {
        p.setPen(thin);
        for (qreal r : {5.0, 9.0}) p.drawArc(QRectF((10 - r) * s, (10 - r) * s, 2 * r * s, 2 * r * s), 20 * 16, 140 * 16);
        for (qreal r : {5.0, 9.0}) p.drawArc(QRectF((10 - r) * s, (10 - r) * s, 2 * r * s, 2 * r * s), 200 * 16, 140 * 16);
        p.setPen(pen);
        seg(1, 10, 19, 10);
    } else if (id == QLatin1String("ellipse")) {
        // tilted, held by its axis' ends
        p.save();
        p.translate(10 * s, 10 * s);
        p.rotate(-30);
        p.drawEllipse(QPointF(0, 0), 8.5 * s, 4.5 * s);
        p.restore();
        dot(10 + 7.36, 10 - 4.25);
        dot(10 - 7.36, 10 + 4.25);
    } else if (id == QLatin1String("concentric ellipse")) {
        p.drawEllipse(QPointF(10 * s, 10 * s), 8.5 * s, 6 * s);
        p.setPen(thin);
        p.drawEllipse(QPointF(10 * s, 10 * s), 4.5 * s, 3 * s);
    } else if (id == QLatin1String("perspective ellipse")) {
        p.setPen(thin);
        p.drawPolygon(QPolygonF({QPointF(6 * s, 4 * s), QPointF(14 * s, 4 * s), QPointF(19 * s, 16 * s), QPointF(1 * s, 16 * s)}));
        p.setPen(pen);
        p.drawEllipse(QRectF(4 * s, 5.5 * s, 12 * s, 9 * s));
    } else {
        QPainterPath curve;
        curve.moveTo(3 * s, 16 * s);
        curve.cubicTo(3 * s, 4 * s, 17 * s, 16 * s, 17 * s, 4 * s);
        p.drawPath(curve);
        p.setPen(thin);
        seg(3, 16, 3, 9);
        seg(17, 4, 17, 11);
        dot(3, 16);
        dot(17, 4);
    }
}

void paintKind(QPainter &p, qreal s, int kind, const QColor &ink)
{
    p.setPen(line(ink, 1.4 * s));
    p.setBrush(Qt::NoBrush);
    const QPointF c(10 * s, 10 * s);
    switch (kind) {
    case Mirror:
        p.drawLine(QPointF(10 * s, 3 * s), QPointF(10 * s, 17 * s));
        p.drawArc(QRectF(3 * s, 5 * s, 6 * s, 10 * s), 90 * 16, 180 * 16);
        p.drawArc(QRectF(11 * s, 5 * s, 6 * s, 10 * s), 270 * 16, 180 * 16);
        break;
    case Radial:
        for (int i = 0; i < 6; i++) {
            const qreal a = i * M_PI / 3;
            const QPointF out(std::cos(a), std::sin(a));
            p.drawLine(c + out * 2.5 * s, c + out * 7.5 * s);
        }
        break;
    case Tile:
        for (int i = 0; i < 4; i++) {
            p.drawPath(KisModernStyle::squircle(QRectF((3.5 + 7 * (i % 2)) * s, (3.5 + 7 * (i / 2)) * s, 6 * s, 6 * s), 1.4 * s));
        }
        break;
    case Grid:
        for (qreal at : {6.0, 14.0}) {
            p.drawLine(QPointF(at * s, 2 * s), QPointF(at * s, 18 * s));
            p.drawLine(QPointF(2 * s, at * s), QPointF(18 * s, at * s));
        }
        break;
    default:
        paintGuide(p, s, rememberedWay(kind), ink);
        break;
    }
}

/// \p draw on a 20 px grid, in the middle of a tile
std::function<void(QPainter &, const QRectF &)> picture(const std::function<void(QPainter &, qreal, const QColor &)> &draw)
{
    return [draw](QPainter &p, const QRectF &rect) {
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        const qreal side = qMin(26.0, qMin(rect.width(), rect.height()));
        p.translate(rect.center() - QPointF(side, side) / 2);
        draw(p, side / 20.0, p.pen().color());
        p.restore();
    };
}

KisCanvas2 *canvasOf(KisMainWindow *window)
{
    KisViewManager *view = window ? window->viewManager() : nullptr;
    return view && view->document() ? view->canvasBase() : nullptr;
}

KisPaintingAssistantsDecorationSP decorationOf(KisCanvas2 *canvas)
{
    return canvas ? canvas->paintingAssistantsDecoration() : KisPaintingAssistantsDecorationSP();
}

KoToolBase *guideTool(KisCanvas2 *canvas)
{
    KisViewManager *view = canvas ? canvas->viewManager() : nullptr;
    return view && view->toolManager() ? view->toolManager()->toolById(canvas, guideToolId) : nullptr;
}

/// The guides tool whose handles answer now, though another tool is in hand
QPointer<KoToolBase> answering;

bool isOnGuide(KoToolBase *tool, const QPointF &documentPoint, bool linesToo)
{
    bool on = false;
    QMetaObject::invokeMethod(tool, "isOnGuide", Qt::DirectConnection, Q_RETURN_ARG(bool, on), Q_ARG(QPointF, documentPoint), Q_ARG(bool, linesToo));
    return on;
}

class GuidesPopup : public KisStudioPopup
{
public:
    explicit GuidesPopup(KisMainWindow *window)
        : KisStudioPopup(window)
        , m_window(window)
        , m_canvas(canvasOf(window))
        , m_tool(guideTool(m_canvas))
    {
        setObjectName(QStringLiteral("studioGuidesPopup"));
        auto *layout = new QVBoxLayout(this);
        layout->setSpacing(KisModernStyle::space2);
        fitLayout(layout, KisModernStyle::space3);

        m_kinds = new KisStudioChips(this);
        m_kinds->setTileColumns(4, tileHeight);
        layout->addWidget(m_kinds);
        connect(m_kinds, &KisStudioChips::clicked, this, [this](int kind) { pick(kind); });

        makeSymmetry(layout);
        makeGuides(layout);
        makeGrid(layout);

        for (int i = 0; i < layout->count(); i++) layout->itemAt(i)->widget()->setFixedWidth(panelWidth);

        m_later.setSingleShot(true);
        connect(&m_later, &QTimer::timeout, this, [this]() { refresh(); });
        if (KisPaintingAssistantsDecorationSP decoration = decorationOf(m_canvas)) {
            // the page follows the guide taken in hand on the canvas, once the press is through
            connect(decoration.data(), &KisPaintingAssistantsDecoration::selectedAssistantChanged, this, [this]() {
                m_follow = true;
                m_later.start(0);
            });
            connect(decoration.data(), &KisPaintingAssistantsDecoration::assistantChanged, this, [this]() { m_later.start(0); });
        }
        connect(KisStudioSymmetry::instance(), &KisStudioSymmetry::changed, this, [this]() { m_later.start(0); });
        for (const char *name : {"hmirror_action", "vmirror_action", "view_grid", "view_toggle_painting_assistants", "view_ruler",
                                 "view_show_guides", "view_snap_to_guides", "view_lock_guides"}) {
            if (QAction *action = this->action(name)) connect(action, &QAction::toggled, this, [this]() { m_later.start(0); });
        }

        if (KisStudioSymmetry::isOn(window->actionCollection())) m_kind = KisStudioSymmetry::instance()->mode();
        m_follow = m_kind == None;

        // the canvas is worked on with the panel open: a press on a guide's handle takes it, any other closes the
        // panel and paints
        setKeeps([this](QWidget *widget, const QPoint &global) {
            if (!m_canvas || !m_tool || widget != m_canvas->canvasWidget()) return false;
            const QPointF at = m_canvas->coordinatesConverter()->widgetToDocument(QPointF(widget->mapFromGlobal(global)));
            return isOnGuide(m_tool, at, QApplication::mouseButtons().testFlag(Qt::RightButton));
        });
        refresh();
    }

private:
    QAction *action(const char *name) const { return m_window->actionCollection()->action(QLatin1String(name)); }

    void trigger(const char *name)
    {
        if (QAction *found = action(name)) found->trigger();
    }

    KisPaintingAssistantSP chosen() const
    {
        KisPaintingAssistantsDecorationSP decoration = decorationOf(m_canvas);
        return decoration ? decoration->selectedAssistant() : KisPaintingAssistantSP();
    }

    KisStudioValueRow *row(QVBoxLayout *into, const QString &name, qreal from, qreal to, const QString &suffix, qreal initial, int decimals = 0)
    {
        auto *made = new KisStudioValueRow(name, into->parentWidget());
        KisStudioValueRow::Range range;
        range.minimum = from;
        range.maximum = to;
        range.suffix = suffix;
        range.decimals = decimals;
        made->setRange(range);
        made->setDefaultValue(initial);
        into->addWidget(made);
        return made;
    }

    QVBoxLayout *page(QVBoxLayout *into)
    {
        auto *widget = new QWidget(this);
        auto *layout = new QVBoxLayout(widget);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(KisModernStyle::space1);
        into->addWidget(widget);
        return layout;
    }

    void makeSymmetry(QVBoxLayout *into)
    {
        KisStudioSymmetry *symmetry = KisStudioSymmetry::instance();
        QVBoxLayout *mirror = page(into);
        m_mirror = mirror->parentWidget();
        m_axes = new KisStudioChips(m_mirror);
        m_axes->setTabs(true);
        mirror->addWidget(m_axes);
        connect(m_axes, &KisStudioChips::clicked, this, [this, symmetry](int index) {
            const bool across = symmetry->mirrorAcross() != (index == 0);
            const bool down = symmetry->mirrorDown() != (index == 1);
            symmetry->setMirrorAxes(across, down);
            KisStudioSymmetry::setOn(m_window->actionCollection(), true);
            refresh();
        });

        const QString px = i18nc("pixels after a number", " px");
        QVBoxLayout *radial = page(into);
        m_radial = radial->parentWidget();
        m_copies = row(radial, i18nc("radial symmetry", "Copies"), 2, KisStudioSymmetry::maximumCopies, QString(), 6);
        connect(m_copies, &KisStudioValueRow::valueChanged, this, [symmetry](qreal value) { symmetry->setCopies(qRound(value)); });
        m_flipped = new KisStudioChips(m_radial);
        m_flipped->setSwitches(true);
        radial->addWidget(m_flipped);
        connect(m_flipped, &KisStudioChips::clicked, this, [symmetry]() { symmetry->setMirrored(!symmetry->mirrored()); });

        QVBoxLayout *tile = page(into);
        m_tile = tile->parentWidget();
        m_acrossGap = row(tile, i18nc("tile spacing", "Across"), 0, 4000, px, 0);
        m_downGap = row(tile, i18nc("tile spacing", "Down"), 0, 4000, px, 0);
        for (KisStudioValueRow *gap : {m_acrossGap, m_downGap}) {
            KisStudioValueRow::Range range = gap->range();
            range.size = true;
            gap->setRange(range);
            connect(gap, &KisStudioValueRow::valueChanged, this, [this, symmetry]() {
                symmetry->setSpacing(QSize(qRound(m_acrossGap->value()), qRound(m_downGap->value())));
            });
        }
    }

    template<typename T>
    T *option(const char *name) const
    {
        for (const QPointer<QWidget> &widget : qAsConst(m_options)) {
            if (T *found = widget ? widget->findChild<T *>(QLatin1String(name)) : nullptr) return found;
        }
        return nullptr;
    }

    void makeGuides(QVBoxLayout *into)
    {
        if (m_tool) m_options = m_tool->optionWidgets();
        QVBoxLayout *guide = page(into);
        m_guide = guide->parentWidget();
        m_ways = new KisStudioChips(m_guide);
        guide->addWidget(m_ways);
        connect(m_ways, &KisStudioChips::clicked, this, [this](int index) {
            // the chosen guide becomes that kind of guide
            KisPaintingAssistantSP guide = chosen();
            lay(waysOf(m_kind).value(index).type, guide && kindOf(guide->id()) == m_kind);
        });

        // the chosen guide's own values, as its tool has them
        struct Value {
            const char *source;
            QString name;
            QString suffix;
            qreal from, to, initial;
            int decimals;
        };
        const QString degrees = QStringLiteral("°");
        const QVector<Value> values = {
            {"vanishingPointAngleSpinbox", i18nc("how far apart a perspective guide's lines are", "Lines every"), degrees, 1, 90, 15, 0},
            {"twoPointDensitySpinbox", i18nc("how dense a perspective guide's lines are", "Density"), QString(), 0.1, 4, 1, 2},
            {"subdivisionsSpinbox", i18nc("how many parts a guide is divided in", "Divided in"), QString(), 0, 20, 0, 0},
            {"minorSubdivisionsSpinbox", i18nc("how many parts each part of a guide is divided in", "Each part in"), QString(), 1, 5, 1, 0},
            {"fixedLengthSpinbox", i18nc("a ruler's", "Length"), QString(), 0, 5000, 0, 0},
            {"assistantsGlobalOpacitySlider", i18nc("how strongly the guides show", "Opacity"), QStringLiteral("%"), 0, 100, 100, 0},
        };
        for (const Value &value : values) {
            QPointer<QAbstractSpinBox> source = option<QAbstractSpinBox>(value.source);
            if (!source) continue;
            KisStudioValueRow *made = row(guide, value.name, value.from, value.to, value.suffix, value.initial, value.decimals);
            connect(made, &KisStudioValueRow::valueChanged, this, [source](qreal to) {
                if (auto *whole = qobject_cast<QSpinBox *>(source)) whole->setValue(qRound(to));
                else if (auto *real = qobject_cast<QDoubleSpinBox *>(source)) real->setValue(to);
            });
            m_values.append({source, made});
        }

        m_switches = new KisStudioChips(m_guide);
        m_switches->setSwitches(true);
        guide->addWidget(m_switches);
        connect(m_switches, &KisStudioChips::clicked, this, [this](int index) {
            if (index < 0 || index >= m_switched.size()) return;
            const auto flip = m_switched[index];
            flip();
            m_later.start(0);
        });

        // what is for all of them
        m_all = new QWidget(this);
        auto *all = new QHBoxLayout(m_all);
        all->setContentsMargins(0, 0, 0, 0);
        all->setSpacing(KisModernStyle::space1);
        m_actions = new KisStudioChips(m_all);
        all->addWidget(m_actions, 1);
        connect(m_actions, &KisStudioChips::clicked, this, [this](int index) {
            if (index == 0) trigger("view_toggle_painting_assistants");
            else if (index == 1) QMetaObject::invokeMethod(m_tool, "removeChosenGuide", Qt::DirectConnection);
            m_later.start(0);
        });
        auto *more = new QToolButton(m_all);
        more->setAutoRaise(true);
        more->setIcon(KisIconUtils::loadIcon(QStringLiteral("studio_more")));
        auto *menu = new QMenu(more);
        const auto clickOn = [this, menu](const QString &text, const char *name) {
            QPointer<QAbstractButton> source = option<QAbstractButton>(name);
            if (!source) return;
            connect(menu->addAction(text), &QAction::triggered, source, [source]() { source->click(); });
        };
        clickOn(i18nc("guides: choose a color for them", "Color…"), "assistantsColor");
        menu->addSeparator();
        clickOn(i18nc("guides: open a saved set", "Open…"), "loadAssistantButton");
        clickOn(i18nc("guides: save them as a set", "Save…"), "saveAssistantButton");
        menu->addSeparator();
        clickOn(i18nc("guides: remove every guide", "Delete all"), "deleteAllAssistantsButton");
        connect(more, &QToolButton::clicked, menu, [more, menu]() { menu->popup(more->mapToGlobal(QPoint(0, more->height()))); });
        all->addWidget(more);
        into->addWidget(m_all);
    }

    void makeGrid(QVBoxLayout *into)
    {
        QVBoxLayout *grid = page(into);
        m_grid = grid->parentWidget();
        grid->addWidget(KisStudioGridCard::page(m_window->viewManager(), m_grid, [this]() { refit(); }));
        m_rulers = new KisStudioChips(m_grid);
        grid->addWidget(m_rulers);
        connect(m_rulers, &KisStudioChips::clicked, this, [this](int index) {
            static const char *const names[] = {"view_ruler", "view_show_guides", "view_snap_to_guides", "view_lock_guides"};
            trigger(names[qBound(0, index, 3)]);
            m_later.start(0);
        });
    }

    void lay(const QString &type, bool replace)
    {
        if (!m_tool || type.isEmpty()) return;
        KConfigGroup group = remembered();
        group.writeEntry(QStringLiteral("way%1").arg(m_kind), type);
        KisSettingsRegistry::instance()->scheduleSync();
        QMetaObject::invokeMethod(m_tool, "layGuide", Qt::DirectConnection, Q_ARG(QString, type), Q_ARG(bool, replace));
        refresh();
        relight();
    }

    void relight()
    {
        if (auto *rail = m_window->findChild<KisStudioToolRail *>()) QMetaObject::invokeMethod(rail, "updateActiveSlot");
    }

    /// Symmetry and the grid are on or off; a guide is laid
    void pick(int kind)
    {
        KisKActionCollection *actions = m_window->actionCollection();
        KisStudioSymmetry *symmetry = KisStudioSymmetry::instance();
        const bool shown = m_kind == kind;
        m_kind = kind;
        m_follow = false;
        if (kind <= Tile) {
            const bool on = KisStudioSymmetry::isOn(actions) && symmetry->mode() == kind;
            if (!on) symmetry->setMode(KisStudioSymmetry::Mode(kind));
            KisStudioSymmetry::setOn(actions, !on);
            if (on) m_kind = None;
        } else if (kind == Grid) {
            QAction *grid = action("view_grid");
            // lit but its page away: the first click brings the page
            if (grid && !(grid->isChecked() && !shown)) grid->trigger();
        } else {
            lay(rememberedWay(kind), false);
            return;
        }
        refresh();
        relight();
    }

    void refresh()
    {
        KisKActionCollection *actions = m_window->actionCollection();
        KisStudioSymmetry *symmetry = KisStudioSymmetry::instance();
        KisPaintingAssistantSP guide = chosen();
        if (m_follow && guide && kindOf(guide->id()) != None) m_kind = kindOf(guide->id());
        m_follow = false;

        const bool symmetryOn = KisStudioSymmetry::isOn(actions);
        QAction *gridAction = action("view_grid");
        const QStringList names = {i18nc("symmetry mode", "Mirror"), i18nc("symmetry mode", "Radial"), i18nc("symmetry mode", "Tile"),
                                   i18nc("a guide: a ruler", "Line"), i18nc("a guide", "Perspective"), i18nc("a guide", "Ellipse"),
                                   i18nc("a guide: a spline", "Curve"), i18nc("lines over the picture", "Grid")};
        QVector<KisStudioChips::Chip> kinds;
        for (int kind = Mirror; kind <= Grid; kind++) {
            KisStudioChips::Chip chip;
            chip.text = names[kind];
            chip.on = kind <= Tile ? symmetryOn && symmetry->mode() == kind : kind == Grid && gridAction && gridAction->isChecked();
            chip.picture = picture([kind](QPainter &p, qreal s, const QColor &ink) { paintKind(p, s, kind, ink); });
            chip.pictureKey = kind <= Tile || kind == Grid ? kind + 1 : 100 + qint64(qHash(rememberedWay(kind)));
            kinds << chip;
        }
        m_kinds->setChips(kinds);
        m_kinds->setCurrent(m_kind);

        m_mirror->setVisible(m_kind == Mirror);
        m_radial->setVisible(m_kind == Radial);
        m_tile->setVisible(m_kind == Tile);
        m_grid->setVisible(m_kind == Grid);
        const QVector<Way> ways = waysOf(m_kind);
        m_guide->setVisible(!ways.isEmpty());
        m_all->setVisible(!ways.isEmpty());

        if (m_kind == Mirror) {
            KisStudioChips::Chip across, down;
            across.text = i18nc("mirror axis", "Left ↔ right");
            across.on = symmetry->mirrorAcross();
            down.text = i18nc("mirror axis", "Top ↕ bottom");
            down.on = symmetry->mirrorDown();
            m_axes->setChips({across, down});
        } else if (m_kind == Radial) {
            m_copies->setValue(symmetry->copies());
            KisStudioChips::Chip flipped;
            flipped.text = i18nc("radial symmetry", "Kaleidoscope");
            flipped.toolTip = i18nc("@info:tooltip radial symmetry", "Every other copy flipped, like a snowflake");
            flipped.on = symmetry->mirrored();
            m_flipped->setChips({flipped});
        } else if (m_kind == Tile) {
            m_acrossGap->setValue(symmetry->spacing().width());
            m_downGap->setValue(symmetry->spacing().height());
        } else if (m_kind == Grid) {
            QVector<KisStudioChips::Chip> rulers;
            const QVector<QPair<const char *, QString>> switches = {
                {"view_ruler", i18nc("@option:check", "Rulers")},
                {"view_show_guides", i18nc("lines pulled out of the rulers", "Ruler lines")},
                {"view_snap_to_guides", i18nc("lines pulled out of the rulers", "Snap to them")},
                {"view_lock_guides", i18nc("lines pulled out of the rulers", "Lock")},
            };
            for (const auto &entry : switches) {
                KisStudioChips::Chip chip;
                chip.text = entry.second;
                QAction *source = action(entry.first);
                chip.on = source && source->isChecked();
                chip.disabled = !source;
                rulers << chip;
            }
            m_rulers->setChips(rulers);
        } else if (!ways.isEmpty()) {
            refreshGuide(ways, guide && kindOf(guide->id()) == m_kind ? guide : KisPaintingAssistantSP());
        }
        refit();
    }

    void refreshGuide(const QVector<Way> &ways, KisPaintingAssistantSP guide)
    {
        const QString current = guide ? guide->id() : rememberedWay(m_kind);
        QVector<KisStudioChips::Chip> chips;
        for (const Way &way : ways) {
            KisStudioChips::Chip chip;
            chip.text = way.name;
            chip.on = guide && way.type == current;
            const QString type = way.type;
            chip.picture = picture([type](QPainter &p, qreal s, const QColor &ink) { paintGuide(p, s, type, ink); });
            chip.pictureKey = 100 + qint64(qHash(type));
            chips << chip;
        }
        m_ways->setTileColumns(qMax(1, ways.size()), tileHeight);
        m_ways->setChips(chips);
        m_ways->setVisible(ways.size() > 1);

        for (const auto &value : qAsConst(m_values)) {
            if (!value.first) continue;
            // the options show what the chosen guide has
            const bool all = value.first->objectName() == QLatin1String("assistantsGlobalOpacitySlider");
            value.second->setVisible(all || (guide && !value.first->isHidden()));
            if (auto *whole = qobject_cast<QSpinBox *>(value.first)) value.second->setValue(whole->value());
            else if (auto *real = qobject_cast<QDoubleSpinBox *>(value.first)) value.second->setValue(real->value());
        }

        QVector<KisStudioChips::Chip> switches;
        m_switched.clear();
        const auto mirror = [this, &switches](const QString &text, const char *name, bool shown) {
            QPointer<QAbstractButton> source = option<QAbstractButton>(name);
            if (!source || !shown) return;
            KisStudioChips::Chip chip;
            chip.text = text;
            chip.on = source->isChecked();
            switches << chip;
            m_switched << [source]() { if (source) source->click(); };
        };
        mirror(i18nc("a perspective guide's vertical lines", "Verticals too"), "twoPointUseVerticalCheckbox", current == QLatin1String("two point") && guide);
        mirror(i18nc("a ruler that keeps its length", "Fixed length"), "fixedLengthCheckbox",
               guide && (current == QLatin1String("ruler") || current == QLatin1String("infinite ruler")));
        if (KisPaintingAssistantSP held = guide; held && held->canBeLocal()) {
            KisStudioChips::Chip chip;
            chip.text = i18nc("a guide that works only in an area", "Only in an area");
            chip.on = held->isLocal();
            switches << chip;
            m_switched << [this, held]() {
                // its area is made with it
                QPointer<QAbstractButton> source = option<QAbstractButton>("localAssistantCheckbox");
                if (source && source->isChecked() == held->isLocal()) source->click();
                lay(held->id(), true);
            };
        }
        KisViewManager *view = m_window->viewManager();
        QPointer<KoToolBase> tool = view && view->toolManager() ? view->toolManager()->toolById(m_canvas, view->toolManager()->activeToolId()) : nullptr;
        if (tool && tool->property("assistantSnapping").isValid()) {
            KisStudioChips::Chip chip;
            chip.text = i18nc("strokes are pulled onto the guides", "Snap");
            chip.on = tool->property("assistantSnapping").toBool();
            switches << chip;
            m_switched << [tool]() { if (tool) tool->setProperty("assistantSnapping", !tool->property("assistantSnapping").toBool()); };
        }
        m_switches->setChips(switches);
        m_switches->setVisible(!switches.isEmpty());

        KisStudioChips::Chip show, remove;
        QAction *eye = action("view_toggle_painting_assistants");
        show.text = i18nc("show the guides on the picture", "Show");
        show.on = eye && eye->isChecked();
        remove.text = i18nc("remove the guide", "Delete");
        QVector<KisStudioChips::Chip> bottom = {show};
        if (guide) bottom << remove;
        m_actions->setChips(bottom);
    }

    /// Its height follows the page, its top left corner stays
    void refit()
    {
        layout()->activate();
        const int width = layout()->totalSizeHint().width();
        resize(width, layout()->hasHeightForWidth() ? layout()->totalHeightForWidth(width) : layout()->totalSizeHint().height());
        if (isVisible()) keepOnScreen();
        update();
    }

    KisMainWindow *m_window;
    QPointer<KisCanvas2> m_canvas;
    QPointer<KoToolBase> m_tool;
    QList<QPointer<QWidget>> m_options;
    int m_kind {None};
    /// The page goes to the chosen guide's at the next refresh
    bool m_follow {false};
    QTimer m_later;

    KisStudioChips *m_kinds {nullptr};
    QWidget *m_mirror {nullptr};
    KisStudioChips *m_axes {nullptr};
    QWidget *m_radial {nullptr};
    KisStudioValueRow *m_copies {nullptr};
    KisStudioChips *m_flipped {nullptr};
    QWidget *m_tile {nullptr};
    KisStudioValueRow *m_acrossGap {nullptr};
    KisStudioValueRow *m_downGap {nullptr};
    QWidget *m_guide {nullptr};
    KisStudioChips *m_ways {nullptr};
    QVector<QPair<QPointer<QAbstractSpinBox>, KisStudioValueRow *>> m_values;
    KisStudioChips *m_switches {nullptr};
    QVector<std::function<void()>> m_switched;
    QWidget *m_all {nullptr};
    KisStudioChips *m_actions {nullptr};
    QWidget *m_grid {nullptr};
    KisStudioChips *m_rulers {nullptr};
};

QPointer<GuidesPopup> openPopup;

} // namespace

void KisStudioGuides::open(KisMainWindow *window, QWidget *anchor, Qt::Edge edge)
{
    if (!canvasOf(window)) return;
    if (openPopup) openPopup->close();
    if (!anchor) {
        // where its button is, if it is anywhere
        const QString name = QString(KisStudioItems::symmetryKey()).replace(QLatin1Char(':'), QLatin1Char('_'));
        for (QToolButton *button : window->findChildren<QToolButton *>()) {
            if (button->isVisible() && button->objectName().endsWith(name)) anchor = button;
        }
    }
    openPopup = new GuidesPopup(window);
    QObject::connect(openPopup.data(), &QObject::destroyed, window, [window]() {
        openPopup = nullptr;
        sync(window);
    });
    sync(window);
    if (anchor) {
        openPopup->popupBeside(anchor, edge);
    } else {
        QWidget *canvas = canvasOf(window)->canvasWidget();
        openPopup->popupAt(canvas->mapToGlobal(QPoint((canvas->width() - openPopup->width()) / 2, canvas->height() / 8)));
    }
}

void KisStudioGuides::sync(KisMainWindow *window)
{
    KisCanvas2 *canvas = canvasOf(window);
    KisPaintingAssistantsDecorationSP decoration = decorationOf(canvas);
    KisViewManager *view = window ? window->viewManager() : nullptr;
    const bool moving = view && view->toolManager() && view->toolManager()->activeToolId() == QLatin1String("KisToolTransform")
        && decoration && decoration->assistantVisibility() && !decoration->assistants().isEmpty();
    KoToolBase *tool = decoration && (openPopup || moving) ? guideTool(canvas) : nullptr;
    const auto answer = [](KoToolBase *tool, bool on) {
        QMetaObject::invokeMethod(tool, "setHandlesOnly", Qt::DirectConnection, Q_ARG(bool, on));
    };
    if (answering && answering != tool) answer(answering, false);
    answering = tool;
    if (tool) answer(tool, true);
}

KisTool *KisStudioGuides::toolAt(KoCanvasBase *canvas, const QPointF &documentPoint, bool linesToo)
{
    if (!answering || answering->canvas() != canvas || !isOnGuide(answering, documentPoint, linesToo)) return nullptr;
    return dynamic_cast<KisTool *>(answering.data());
}

bool KisStudioGuides::isOn(KisMainWindow *window)
{
    if (!window) return false;
    if (KisStudioSymmetry::isOn(window->actionCollection())) return true;
    KisPaintingAssistantsDecorationSP decoration = decorationOf(canvasOf(window));
    return decoration && decoration->assistantVisibility() && !decoration->assistants().isEmpty();
}
