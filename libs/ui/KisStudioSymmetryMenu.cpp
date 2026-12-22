/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioSymmetryMenu.h"

#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <algorithm>
#include <cmath>

#include <KisModernStyle.h>
#include <kactioncollection.h>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisStudioSymmetry.h"

namespace
{

/// Icon for a symmetry mode: mirror, radial or tile
QIcon symmetryIcon(int mode, const QColor &ink)
{
    QIcon icon;
    for (int size : {20, 40}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const qreal s = size / 20.0;
        QPen pen(ink, 1.4 * s);
        pen.setCapStyle(Qt::RoundCap);
        painter.setPen(pen);
        const QPointF c(10 * s, 10 * s);
        switch (mode) {
        case KisStudioSymmetry::Mirror:
            painter.drawLine(QPointF(10 * s, 3 * s), QPointF(10 * s, 17 * s));
            painter.drawArc(QRectF(3 * s, 5 * s, 6 * s, 10 * s), 90 * 16, 180 * 16);
            painter.drawArc(QRectF(11 * s, 5 * s, 6 * s, 10 * s), 270 * 16, 180 * 16);
            break;
        case KisStudioSymmetry::Radial:
            for (int i = 0; i < 6; i++) {
                const qreal a = i * M_PI / 3;
                painter.drawLine(c + QPointF(2.5 * s * std::cos(a), 2.5 * s * std::sin(a)), c + QPointF(7.5 * s * std::cos(a), 7.5 * s * std::sin(a)));
            }
            break;
        default:
            for (int i = 0; i < 4; i++) {
                painter.drawPath(KisModernStyle::squircle(QRectF((3.5 + 7 * (i % 2)) * s, (3.5 + 7 * (i / 2)) * s, 6 * s, 6 * s), 1.4 * s));
            }
            break;
        }
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

} // namespace

QMenu *KisStudioSymmetryMenu::of(KisMainWindow *mainWindow)
{
    const QString name = QStringLiteral("studioSymmetryMenu");
    if (auto *made = mainWindow->findChild<QMenu *>(name, Qt::FindDirectChildrenOnly)) return made;
    // the window's, not a button's: rearranging a strip remakes its buttons
    auto *menu = new QMenu(mainWindow);
    menu->setObjectName(name);
    auto *panel = new QWidget(menu);
    panel->setFixedWidth(230);
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(KisModernStyle::space3, KisModernStyle::space2, KisModernStyle::space3, KisModernStyle::space2);
    layout->setSpacing(KisModernStyle::space2);
    KisStudioSymmetry *symmetry = KisStudioSymmetry::instance();
    KisKActionCollection *actions = mainWindow->actionCollection();
    // the menu's own text color, as it sits on its own glass rather than its strip's
    const QColor ink = menu->palette().color(QPalette::WindowText);

    auto toggle = [panel](const QIcon &icon, const QString &text) {
        auto *button = new QToolButton(panel);
        button->setCheckable(true);
        button->setAutoRaise(true);
        button->setIcon(icon);
        button->setIconSize(QSize(20, 20));
        button->setText(text);
        button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
        button->setFocusPolicy(Qt::NoFocus);
        // buttons in a row share its width equally
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        return button;
    };
    auto row = [](QWidget *parent, const QString &label, QWidget *control) {
        auto *line = new QWidget(parent);
        auto *lineLayout = new QHBoxLayout(line);
        lineLayout->setContentsMargins(0, 0, 0, 0);
        lineLayout->addWidget(new QLabel(label, line));
        lineLayout->addStretch(1);
        control->setFixedWidth(96);
        lineLayout->addWidget(control);
        return line;
    };

    // picking a mode also turns symmetry on
    auto *modes = new QHBoxLayout();
    modes->setSpacing(KisModernStyle::hairline);
    auto *modeGroup = new QButtonGroup(panel);
    const QStringList modeNames = {i18nc("symmetry mode", "Mirror"), i18nc("symmetry mode", "Radial"), i18nc("symmetry mode", "Tile")};
    const QStringList modeTips = {
        i18nc("@info:tooltip symmetry mode", "Each stroke and its reflection"),
        i18nc("@info:tooltip symmetry mode", "Copies around a center, like a flower"),
        i18nc("@info:tooltip symmetry mode", "Each stroke repeats across the image, like wallpaper"),
    };
    for (int mode = KisStudioSymmetry::Mirror; mode <= KisStudioSymmetry::Tile; mode++) {
        QToolButton *button = toggle(symmetryIcon(mode, ink), modeNames[mode]);
        button->setToolTip(modeTips[mode]);
        modeGroup->addButton(button, mode);
        modes->addWidget(button);
    }
    layout->addLayout(modes);

    // mirror: which axes to use (Krita's mirror axes, moved and rotated on the canvas)
    auto *mirrorPage = new QWidget(panel);
    auto *mirrorLayout = new QHBoxLayout(mirrorPage);
    mirrorLayout->setContentsMargins(0, 0, 0, 0);
    QAction *acrossAction = actions->action(QStringLiteral("hmirror_action"));
    QAction *downAction = actions->action(QStringLiteral("vmirror_action"));
    QToolButton *across = toggle(acrossAction ? acrossAction->icon() : QIcon(), i18nc("mirror axis", "Across"));
    QToolButton *down = toggle(downAction ? downAction->icon() : QIcon(), i18nc("mirror axis", "Down"));
    across->setToolTip(i18nc("@info:tooltip mirror axis", "Left ↔ right"));
    down->setToolTip(i18nc("@info:tooltip mirror axis", "Top ↕ bottom"));
    mirrorLayout->setSpacing(KisModernStyle::hairline);
    mirrorLayout->addWidget(across);
    mirrorLayout->addWidget(down);
    layout->addWidget(mirrorPage);

    // radial: number of copies, and whether neighbouring copies are mirrored
    auto *radialPage = new QWidget(panel);
    auto *radialLayout = new QVBoxLayout(radialPage);
    radialLayout->setContentsMargins(0, 0, 0, 0);
    auto *copies = new QSpinBox(radialPage);
    copies->setRange(2, KisStudioSymmetry::maximumCopies);
    radialLayout->addWidget(row(radialPage, i18nc("radial symmetry", "Copies"), copies));
    auto *mirrored = new QCheckBox(i18nc("radial symmetry", "Kaleidoscope"), radialPage);
    mirrored->setToolTip(i18nc("@info:tooltip radial symmetry", "Every other copy flipped, like a snowflake"));
    radialLayout->addWidget(mirrored);
    layout->addWidget(radialPage);

    // tile: spacing between copies
    auto *tilePage = new QWidget(panel);
    auto *tileLayout = new QVBoxLayout(tilePage);
    tileLayout->setContentsMargins(0, 0, 0, 0);
    auto spacingBox = [tilePage]() {
        auto *box = new QSpinBox(tilePage);
        box->setRange(0, 20000);
        box->setSingleStep(10);
        box->setSuffix(i18nc("pixels", " px"));
        box->setSpecialValueText(i18nc("tile spacing of 0", "None"));
        return box;
    };
    QSpinBox *spacingX = spacingBox();
    QSpinBox *spacingY = spacingBox();
    spacingX->setToolTip(i18nc("@info:tooltip tile spacing", "Gap between copies side by side"));
    spacingY->setToolTip(i18nc("@info:tooltip tile spacing", "Gap between copies above and below"));
    tileLayout->addWidget(row(tilePage, i18nc("tile spacing", "Across"), spacingX));
    tileLayout->addWidget(row(tilePage, i18nc("tile spacing", "Down"), spacingY));
    layout->addWidget(tilePage);

    // give the pages one height, since the open menu doesn't resize when they switch
    const int pageHeight = std::max({mirrorPage->sizeHint().height(), radialPage->sizeHint().height(), tilePage->sizeHint().height()});
    for (QWidget *page : {mirrorPage, radialPage, tilePage}) {
        page->setFixedHeight(pageHeight);
        page->layout()->setAlignment(Qt::AlignTop);
    }

    auto *action = new QWidgetAction(menu);
    action->setDefaultWidget(panel);
    menu->addAction(action);

    // sync the controls with the current settings when the menu opens and on every change
    auto show = [=]() {
        const int mode = symmetry->mode();
        if (QAbstractButton *button = modeGroup->button(mode)) button->setChecked(true);
        mirrorPage->setVisible(mode == KisStudioSymmetry::Mirror);
        radialPage->setVisible(mode == KisStudioSymmetry::Radial);
        tilePage->setVisible(mode == KisStudioSymmetry::Tile);
        across->setChecked(symmetry->mirrorAcross());
        down->setChecked(symmetry->mirrorDown());
        const QSignalBlocker blockCopies(copies), blockMirrored(mirrored), blockX(spacingX), blockY(spacingY);
        copies->setValue(symmetry->copies());
        mirrored->setChecked(symmetry->mirrored());
        spacingX->setValue(symmetry->spacing().width());
        spacingY->setValue(symmetry->spacing().height());
    };
    QObject::connect(menu, &QMenu::aboutToShow, panel, show);
    QObject::connect(modeGroup, QOverload<int>::of(&QButtonGroup::buttonClicked), panel, [actions, symmetry, show](int mode) {
        symmetry->setMode(KisStudioSymmetry::Mode(mode));
        KisStudioSymmetry::setOn(actions, true);
        show();
    });
    auto axes = [actions, symmetry, across, down]() {
        symmetry->setMirrorAxes(across->isChecked(), down->isChecked());
        if (symmetry->mode() == KisStudioSymmetry::Mirror) KisStudioSymmetry::setOn(actions, true);
        across->setChecked(symmetry->mirrorAcross());
        down->setChecked(symmetry->mirrorDown());
    };
    QObject::connect(across, &QToolButton::clicked, panel, axes);
    QObject::connect(down, &QToolButton::clicked, panel, axes);
    QObject::connect(copies, QOverload<int>::of(&QSpinBox::valueChanged), panel, [symmetry](int value) { symmetry->setCopies(value); });
    QObject::connect(mirrored, &QCheckBox::toggled, panel, [symmetry](bool on) { symmetry->setMirrored(on); });
    auto spacing = [symmetry, spacingX, spacingY]() { symmetry->setSpacing(QSize(spacingX->value(), spacingY->value())); };
    QObject::connect(spacingX, QOverload<int>::of(&QSpinBox::valueChanged), panel, spacing);
    QObject::connect(spacingY, QOverload<int>::of(&QSpinBox::valueChanged), panel, spacing);
    return menu;
}
