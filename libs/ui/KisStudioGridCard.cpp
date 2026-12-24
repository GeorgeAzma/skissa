/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioGridCard.h"

#include <QPainter>
#include <QPointer>
#include <QVBoxLayout>
#include <QtMath>

#include <cmath>
#include <functional>

#include <klocalizedstring.h>

#include <KisModernStyle.h>

#include "KisDocument.h"
#include "KisView.h"
#include "KisViewManager.h"
#include "canvas/kis_grid_config.h"
#include "canvas/kis_grid_manager.h"
#include "kis_config.h"
#include "widgets/KisStudioChips.h"
#include "widgets/KisStudioPopup.h"
#include "widgets/KisStudioValueRow.h"

namespace
{
/// The angle at which a cube's three sides look equal
constexpr qreal isometricAngle = 30;

void change(KisViewManager *manager, const std::function<void(KisGridConfig &)> &edit)
{
    if (!manager || !manager->document()) return;
    KisGridConfig config = manager->document()->gridConfig();
    edit(config);
    manager->gridManager()->setGridConfig(config);
}

void setSize(KisGridConfig &config, int side)
{
    if (config.gridType() == KisGridConfig::GRID_RECTANGULAR) {
        config.setSpacing(QPoint(side, side));
    } else {
        config.setCellSize(side);
        config.setCellSpacing(side);
    }
}

void drawGrid(QPainter &painter, const QRectF &rect, bool isometric)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(painter.pen().color(), 1.2));
    const qreal side = qMin(rect.width(), rect.height()) * 0.7;
    const QRectF box(rect.center() - QPointF(side, side) / 2, QSizeF(side, side));
    painter.setClipRect(box.adjusted(-1, -1, 1, 1), Qt::IntersectClip);
    if (isometric) {
        const qreal rise = side * std::tan(qDegreesToRadians(isometricAngle));
        for (int i = -1; i <= 4; ++i) {
            const qreal y = box.top() + side * i / 3;
            painter.drawLine(QPointF(box.left(), y), QPointF(box.right(), y + rise));
            painter.drawLine(QPointF(box.left(), y), QPointF(box.right(), y - rise));
        }
    } else {
        for (int i = 0; i <= 3; ++i) {
            const qreal at = side * i / 3;
            painter.drawLine(box.topLeft() + QPointF(at, 0), box.bottomLeft() + QPointF(at, 0));
            painter.drawLine(box.topLeft() + QPointF(0, at), box.topRight() + QPointF(0, at));
        }
    }
    painter.restore();
}
}

QWidget *KisStudioGridCard::page(KisViewManager *manager, QWidget *parent, const std::function<void()> &resized)
{
    QPointer<KisViewManager> view(manager);

    auto *popup = new QWidget(parent);
    auto *layout = new QVBoxLayout(popup);
    layout->setSpacing(KisModernStyle::space1);
    layout->setContentsMargins(0, 0, 0, 0);

    auto *shape = new KisStudioChips(popup);
    shape->setMinimumWidth(220);
    shape->setTileColumns(2, 44);
    layout->addWidget(shape);

    auto *size = new KisStudioValueRow(i18nc("the size of the grid's squares", "Size"), popup);
    KisStudioValueRow::Range pixels;
    pixels.minimum = 2;
    pixels.maximum = 1000;
    pixels.suffix = i18nc("pixels, after a number", " px");
    pixels.size = true;
    size->setRange(pixels);
    layout->addWidget(size);

    auto *parts = new KisStudioValueRow(i18nc("a stronger grid line after this many", "Strong line every"), popup);
    KisStudioValueRow::Range count;
    count.minimum = 1;
    count.maximum = 10;
    parts->setRange(count);
    parts->setDefaultValue(2);
    layout->addWidget(parts);

    auto *angle = new KisStudioValueRow(i18nc("how steep the lines of an isometric grid are", "Angle"), popup);
    KisStudioValueRow::Range degrees;
    degrees.minimum = 5;
    degrees.maximum = 80;
    degrees.suffix = QStringLiteral("°");
    angle->setRange(degrees);
    angle->setDefaultValue(isometricAngle);
    layout->addWidget(angle);

    auto *snap = new KisStudioChips(popup);
    snap->setSwitches(true);
    layout->addWidget(snap);

    const auto refresh = [=]() {
        if (!view || !view->document()) return;
        const KisGridConfig config = view->document()->gridConfig();
        const bool isometric = config.gridType() != KisGridConfig::GRID_RECTANGULAR;
        KisStudioChips::Chip square, slanted, snapping;
        square.text = i18nc("a grid of squares", "Square");
        square.on = !isometric;
        square.picture = [](QPainter &painter, const QRectF &rect) { drawGrid(painter, rect, false); };
        square.pictureKey = 1;
        slanted.text = i18nc("a grid of slanted lines", "Isometric");
        slanted.on = isometric;
        slanted.picture = [](QPainter &painter, const QRectF &rect) { drawGrid(painter, rect, true); };
        slanted.pictureKey = 2;
        shape->setChips({square, slanted});
        size->setDefaultValue(KisConfig(true).getDefaultGridSpacing(true).x());
        size->setValue(isometric ? config.cellSize() : config.spacing().x());
        parts->setValue(config.subdivision());
        angle->setValue(config.angleLeft());
        angle->setVisible(isometric);
        snapping.text = i18nc("strokes and shapes snap to the grid", "Snap");
        snapping.on = config.snapToGrid();
        snap->setChips({snapping});
    };
    refresh();

    QObject::connect(shape, &KisStudioChips::clicked, popup, [=](int index) {
        change(view, [index](KisGridConfig &config) {
            const bool was = config.gridType() != KisGridConfig::GRID_RECTANGULAR;
            const bool isometric = index == 1;
            if (was == isometric) return;
            config.setGridType(isometric ? KisGridConfig::GRID_ISOMETRIC : KisGridConfig::GRID_RECTANGULAR);
            // one size, kept across shapes
            if (isometric) setSize(config, config.spacing().x());
            else setSize(config, config.cellSize());
            // Krita starts at 45, which is a square grid turned
            if (isometric && qFuzzyCompare(config.angleLeft(), 45.0) && qFuzzyCompare(config.angleRight(), 45.0)) {
                config.setAngleLeft(isometricAngle);
                config.setAngleRight(isometricAngle);
            }
        });
        refresh();
        if (resized) resized();
    });
    QObject::connect(size, &KisStudioValueRow::valueChanged, popup, [=](qreal value) {
        change(view, [value](KisGridConfig &config) {
            setSize(config, qMax(1, qRound(value)));
        });
    });
    QObject::connect(parts, &KisStudioValueRow::valueChanged, popup, [=](qreal value) {
        change(view, [value](KisGridConfig &config) { config.setSubdivision(qMax(1, qRound(value))); });
    });
    QObject::connect(angle, &KisStudioValueRow::valueChanged, popup, [=](qreal value) {
        change(view, [value](KisGridConfig &config) {
            config.setAngleLeft(value);
            config.setAngleRight(value);
        });
    });
    QObject::connect(snap, &KisStudioChips::clicked, popup, [=]() {
        change(view, [](KisGridConfig &config) { config.setSnapToGrid(!config.snapToGrid()); });
        refresh();
    });

    return popup;
}

void KisStudioGridCard::show(KisViewManager *manager, QWidget *anchor)
{
    if (!manager || !manager->document() || !anchor) return;
    auto *popup = new KisStudioPopup(anchor->window());
    popup->setObjectName(QStringLiteral("studio_grid_card"));
    auto *layout = new QVBoxLayout(popup);
    popup->fitLayout(layout, KisModernStyle::space2);
    layout->addWidget(page(manager, popup, [popup]() {
        // grown upward, off the pill it stands on
        const int bottom = popup->geometry().bottom();
        popup->layout()->activate();
        popup->adjustSize();
        popup->move(popup->x(), bottom - popup->height() + 1);
        popup->keepOnScreen();
    }));
    popup->popupBeside(anchor, Qt::TopEdge);
}
