/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "KisStudioGridPage.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

#include <KisModernStyle.h>
#include <klocalizedstring.h>
#include <widgets/KisStudioChips.h>
#include <widgets/KisStudioColorField.h>
#include <widgets/KisStudioValueRow.h>

#include "kis_grid_config.h"
#include "kis_guides_config.h"

namespace
{
/// A drawn line's style as small pictures of it, and its color
struct LineRow {
    QWidget *widget {nullptr};
    KisStudioChips *styles {nullptr};
    KisStudioColorField *color {nullptr};
};

constexpr int styleSide = 24;

void showStyle(KisStudioChips *chips, int style, int styles)
{
    QVector<KisStudioChips::Chip> all;
    const QStringList names {i18nc("a line's style", "Solid"), i18nc("a line's style", "Dashed"), i18nc("a line's style", "Dotted"), i18nc("a line's style", "None")};
    for (int i = 0; i < styles; i++) {
        KisStudioChips::Chip chip;
        chip.toolTip = names[i];
        chip.on = i == style;
        const QColor ink = chips->palette().color(QPalette::WindowText);
        chip.picture = [i, ink](QPainter &painter, const QRectF &rect) {
            painter.save();
            painter.setRenderHint(QPainter::Antialiasing, true);
            QPen pen(ink, 1.75, Qt::SolidLine, Qt::RoundCap);
            const QRectF box = rect.adjusted(5, 5, -5, -5);
            if (i == 1) pen.setDashPattern({2.0, 2.2});
            if (i == 2) pen.setDashPattern({0.01, 2.2});
            painter.setPen(pen);
            painter.drawLine(i == 3 ? QLineF(box.center() - QPointF(3, 3), box.center() + QPointF(3, 3))
                                    : QLineF(box.left(), rect.center().y(), box.right(), rect.center().y()));
            if (i == 3) painter.drawLine(QLineF(box.center() + QPointF(-3, 3), box.center() + QPointF(3, -3)));
            painter.restore();
        };
        all << chip;
    }
    chips->setChips(all);
}
} // namespace

struct KisStudioGridPage::Private {
    KisGridConfig grid;
    KisGuidesConfig guides;
    bool rulers {false};

    KisStudioChips *gridSwitches {nullptr};
    KisStudioChips *types {nullptr};
    KisStudioValueRow *width {nullptr};
    KisStudioValueRow *height {nullptr};
    KisStudioValueRow *cell {nullptr};
    KisStudioValueRow *left {nullptr};
    KisStudioValueRow *right {nullptr};
    KisStudioValueRow *parts {nullptr};
    KisStudioValueRow *offsetX {nullptr};
    KisStudioValueRow *offsetY {nullptr};
    LineRow lines;
    LineRow between;
    LineRow upright;

    KisStudioChips *guideSwitches {nullptr};
    LineRow guideLines;
    QPushButton *clear {nullptr};
};

KisStudioGridPage::KisStudioGridPage(QWidget *parent)
    : QWidget(parent)
    , d(new Private)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(KisModernStyle::space1);

    auto value = [this, layout](const QString &name, qreal least, qreal most, int decimals, const QString &suffix, qreal reset,
                                const std::function<void(KisGridConfig &, qreal)> &write) {
        auto *row = new KisStudioValueRow(name, this);
        KisStudioValueRow::Range range;
        range.minimum = least;
        range.maximum = most;
        range.decimals = decimals;
        range.suffix = suffix;
        range.size = least > 0;
        row->setRange(range);
        row->setDefaultValue(reset);
        row->setClickSetsValue(true);
        connect(row, &KisStudioValueRow::valueChanged, this, [this, write](qreal value) {
            KisGridConfig config = d->grid;
            write(config, value);
            if (gridChanged) gridChanged(config);
        });
        layout->addWidget(row);
        return row;
    };
    auto line = [this, layout](const QString &name, const QColor &reset, const std::function<void(int)> &style, const std::function<void(const QColor &)> &color) {
        LineRow row;
        row.widget = new QWidget(this);
        auto *inner = new QHBoxLayout(row.widget);
        inner->setContentsMargins(KisModernStyle::space2, 0, 0, 0);
        inner->setSpacing(KisModernStyle::space2);
        inner->addWidget(new QLabel(name, row.widget), 1);
        row.styles = new KisStudioChips(row.widget);
        row.styles->setTileSize(styleSide);
        connect(row.styles, &KisStudioChips::clicked, this, style);
        inner->addWidget(row.styles);
        row.color = new KisStudioColorField(row.widget);
        row.color->setAlphaEnabled(true);
        row.color->setDefaultColor(reset);
        connect(row.color, &KisStudioColorField::colorChanged, this, color);
        inner->addWidget(row.color);
        layout->addWidget(row.widget);
        return row;
    };
    using Config = KisGridConfig;
    auto gridLine = [this, line](const QString &name, const QColor &reset, void (Config::*style)(Config::LineTypeInternal), void (Config::*color)(const QColor &)) {
        return line(name, reset,
            [this, style](int index) {
                Config config = d->grid;
                (config.*style)(Config::LineTypeInternal(index));
                if (gridChanged) gridChanged(config);
            },
            [this, color](const QColor &chosen) {
                Config config = d->grid;
                (config.*color)(chosen);
                if (gridChanged) gridChanged(config);
            });
    };

    d->gridSwitches = new KisStudioChips(this);
    d->gridSwitches->setSwitches(true);
    connect(d->gridSwitches, &KisStudioChips::clicked, this, [this](int index) {
        Config config = d->grid;
        if (index == 0) config.setShowGrid(!config.showGrid());
        else config.setSnapToGrid(!config.snapToGrid());
        if (gridChanged) gridChanged(config);
    });
    layout->addWidget(d->gridSwitches);

    d->types = new KisStudioChips(this);
    d->types->setTabs(true);
    connect(d->types, &KisStudioChips::clicked, this, [this](int index) {
        Config config = d->grid;
        config.setGridType(index == 0 ? Config::GRID_RECTANGULAR : Config::GRID_ISOMETRIC);
        // only the squares snap
        if (index != 0) config.setSnapToGrid(false);
        if (gridChanged) gridChanged(config);
    });
    layout->addWidget(d->types);

    const Config defaults;
    const QString px = i18nc("pixels after a number", " px");
    const QString degrees = QStringLiteral("°");
    // the two sizes go together while they are linked, as in the files
    auto size = [this](Config &config, int width, int height) {
        const QPoint before = config.spacing();
        if (config.spacingAspectLocked() && before.x() > 0 && before.y() > 0) {
            if (width != before.x()) height = qMax(1, qRound(qreal(width) * before.y() / before.x()));
            else if (height != before.y()) width = qMax(1, qRound(qreal(height) * before.x() / before.y()));
        }
        config.setSpacing(QPoint(width, height));
    };
    d->width = value(i18nc("a grid cell's", "Width"), 1, 1000, 0, px, defaults.spacing().x(),
                     [size](Config &config, qreal value) { size(config, qRound(value), config.spacing().y()); });
    d->height = value(i18nc("a grid cell's", "Height"), 1, 1000, 0, px, defaults.spacing().y(),
                      [size](Config &config, qreal value) { size(config, config.spacing().x(), qRound(value)); });
    d->cell = value(i18nc("an isometric grid's cell", "Size"), 1, 1000, 0, px, defaults.cellSize(), [](Config &config, qreal value) {
        config.setCellSize(qRound(value));
        config.setCellSpacing(qRound(value));
    });
    d->left = value(i18nc("an isometric grid's angle", "Left angle"), 0, 89, 0, degrees, defaults.angleLeft(),
                    [](Config &config, qreal value) { config.setAngleLeft(value); });
    d->right = value(i18nc("an isometric grid's angle", "Right angle"), 0, 89, 0, degrees, defaults.angleRight(),
                     [](Config &config, qreal value) { config.setAngleRight(value); });
    d->parts = value(i18nc("how many parts a grid's cell is divided in", "Divided in"), 1, 16, 0, QString(), defaults.subdivision(),
                     [](Config &config, qreal value) { config.setSubdivision(qRound(value)); });
    auto move = [](Config &config, const QPoint &offset) {
        config.setOffset(offset);
        config.setOffsetActive(!offset.isNull());
    };
    d->offsetX = value(i18nc("a grid moved sideways", "Across"), 0, 500, 0, px, 0,
                       [move](Config &config, qreal value) { move(config, QPoint(qRound(value), config.offsetActive() ? config.offset().y() : 0)); });
    d->offsetY = value(i18nc("a grid moved down", "Down"), 0, 500, 0, px, 0,
                       [move](Config &config, qreal value) { move(config, QPoint(config.offsetActive() ? config.offset().x() : 0, qRound(value))); });
    d->lines = gridLine(i18nc("a grid's", "Lines"), defaults.colorMain(), &Config::setLineTypeMain, &Config::setColorMain);
    d->between = gridLine(i18nc("a grid's lines within a cell", "Between"), defaults.colorSubdivision(), &Config::setLineTypeSubdivision, &Config::setColorSubdivision);
    d->upright = gridLine(i18nc("an isometric grid's upright lines", "Upright"), defaults.colorVertical(), &Config::setLineTypeVertical, &Config::setColorVertical);

    layout->addSpacing(KisModernStyle::space3);

    d->guideSwitches = new KisStudioChips(this);
    d->guideSwitches->setSwitches(true);
    connect(d->guideSwitches, &KisStudioChips::clicked, this, [this](int index) {
        if (index == 0) {
            if (rulersChanged) rulersChanged(!d->rulers);
            return;
        }
        KisGuidesConfig config = d->guides;
        if (index == 1) config.setShowGuides(!config.showGuides());
        else if (index == 2) config.setSnapToGuides(!config.snapToGuides());
        else config.setLockGuides(!config.lockGuides());
        if (guidesChanged) guidesChanged(config);
    });
    layout->addWidget(d->guideSwitches);
    d->guideLines = line(i18nc("the guides'", "Lines"), KisGuidesConfig().guidesColor(),
        [this](int index) {
            KisGuidesConfig config = d->guides;
            config.setGuidesLineType(KisGuidesConfig::LineTypeInternal(index));
            if (guidesChanged) guidesChanged(config);
        },
        [this](const QColor &color) {
            KisGuidesConfig config = d->guides;
            config.setGuidesColor(color);
            if (guidesChanged) guidesChanged(config);
        });
    d->clear = new QPushButton(i18nc("@action:button", "Remove guides"), this);
    connect(d->clear, &QPushButton::clicked, this, [this]() {
        if (guidesCleared) guidesCleared();
    });
    layout->addWidget(d->clear);
    layout->addStretch(1);
    refresh();
}

KisStudioGridPage::~KisStudioGridPage() = default;

void KisStudioGridPage::setGrid(const KisGridConfig &config)
{
    d->grid = config;
    refresh();
}

void KisStudioGridPage::setGuides(const KisGuidesConfig &config)
{
    d->guides = config;
    refresh();
}

void KisStudioGridPage::setRulers(bool shown)
{
    d->rulers = shown;
    refresh();
}

void KisStudioGridPage::refresh()
{
    const KisGridConfig &grid = d->grid;
    const bool squares = grid.gridType() == KisGridConfig::GRID_RECTANGULAR;
    auto chip = [](const QString &text, bool on, bool disabled = false) {
        KisStudioChips::Chip chip;
        chip.text = text;
        chip.on = on;
        chip.disabled = disabled;
        return chip;
    };
    QVector<KisStudioChips::Chip> switches {chip(i18nc("@option:check", "Grid"), grid.showGrid())};
    if (squares) switches << chip(i18nc("@option:check", "Snap to grid"), grid.snapToGrid());
    d->gridSwitches->setChips(switches);
    d->types->setChips({chip(i18nc("a grid's shape", "Squares"), squares), chip(i18nc("a grid's shape", "Isometric"), !squares)});

    d->width->setValue(grid.spacing().x());
    d->height->setValue(grid.spacing().y());
    d->cell->setValue(grid.gridType() == KisGridConfig::GRID_ISOMETRIC_LEGACY ? grid.cellSpacing() : grid.cellSize());
    d->left->setValue(grid.angleLeft());
    d->right->setValue(grid.angleRight());
    d->parts->setValue(grid.subdivision());
    d->offsetX->setValue(grid.offsetActive() ? grid.offset().x() : 0);
    d->offsetY->setValue(grid.offsetActive() ? grid.offset().y() : 0);
    // what shapes the grid, while there is one
    const bool used = grid.showGrid() || grid.snapToGrid();
    for (QWidget *widget : {static_cast<QWidget *>(d->types), static_cast<QWidget *>(d->parts), static_cast<QWidget *>(d->offsetX),
                            static_cast<QWidget *>(d->offsetY), d->lines.widget}) {
        widget->setVisible(used);
    }
    d->width->setVisible(used && squares);
    d->height->setVisible(used && squares);
    d->cell->setVisible(used && !squares);
    d->left->setVisible(used && !squares);
    d->right->setVisible(used && !squares);

    showStyle(d->lines.styles, int(grid.lineTypeMain()), 3);
    d->lines.color->setColor(grid.colorMain());
    showStyle(d->between.styles, int(grid.lineTypeSubdivision()), 3);
    d->between.color->setColor(grid.colorSubdivision());
    d->between.widget->setVisible(used && grid.subdivision() > 1);
    showStyle(d->upright.styles, int(grid.lineTypeVertical()), 4);
    d->upright.color->setColor(grid.colorVertical());
    d->upright.widget->setVisible(used && !squares);

    d->guideSwitches->setChips({chip(i18nc("@option:check", "Rulers"), d->rulers), chip(i18nc("@option:check", "Guides"), d->guides.showGuides()),
                                chip(i18nc("@option:check", "Snap to guides"), d->guides.snapToGuides()),
                                chip(i18nc("@option:check", "Lock guides"), d->guides.lockGuides())});
    showStyle(d->guideLines.styles, int(d->guides.guidesLineType()), 3);
    d->guideLines.color->setColor(d->guides.guidesColor());
    d->guideLines.widget->setVisible(d->guides.showGuides() && d->guides.hasGuides());
    d->clear->setVisible(d->guides.hasGuides());
}
