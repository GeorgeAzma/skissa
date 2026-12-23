/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioCanvasHud.h"
#include "KisStudioGestures.h"

#include "KisStudioKeyHints.h"
#include "KisStudioKritaCheck.h"
#include "KisStudioPeek.h"
#include <kis_image.h>
#include <kis_image_animation_interface.h>
#include "KisStudioGlide.h"
#include "KisStudioGridCard.h"

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QEvent>
#include <QHBoxLayout>
#include <QStackedWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QProgressBar>
#include <QStatusBar>
#include <QStyleOptionToolButton>
#include <QElapsedTimer>
#include <QTimer>
#include <QToolButton>
#include <QWheelEvent>
#include <QtMath>

#include <cmath>
#include <tuple>

#include <KoCanvasController.h>
#include <kactioncollection.h>
#include <kis_config.h>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisPart.h"
#include "KisSettingsRegistry.h"
#include "KisStudioBarButtons.h"
#include "KisStudioGlass.h"
#include "KisStudioItemCard.h"
#include "KisStudioLayout.h"
#include "KisView.h"
#include "KisViewManager.h"
#include "KisStudioSolo.h"
#include "KisStudioViewGlide.h"
#include "kis_node_manager.h"
#include "kis_canvas_resource_provider.h"
#include "kis_image.h"
#include "canvas/kis_canvas2.h"
#include "canvas/kis_canvas_controller.h"
#include "canvas/kis_coordinates_converter.h"
#include "kis_selection_manager.h"
#include "opengl/KisOpenGLUpdateInfoBuilder.h"
#include <KisModernStyle.h>
#include <kis_icon_utils.h>
#include <kis_painting_assistants_decoration.h>

namespace {

const QString spotKey = QStringLiteral("StudioLayoutViewPillSpot");
const QString shownKey = QStringLiteral("StudioViewPill");
/// Where the panels and bars are, the pill's place among them (see KisStudioLayout::arrangementNow())
const QString arrangementKey = QStringLiteral("StudioLayoutArrangement");

/// The pill's place as saved, or \p fallback
QPointF savedSpot(const QPointF &fallback)
{
    const QStringList spot = KisConfig(true).readEntry<QString>(spotKey, QString()).split(QLatin1Char(','));
    if (spot.size() != 2) return fallback;
    return QPointF(qBound(0.0, spot[0].toDouble(), 1.0), qBound(0.0, spot[1].toDouble(), 1.0));
}

QToolButton *hudButton(QWidget *parent)
{
    auto *button = new QToolButton(parent);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setIconSize(QSize(16, 16));
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    return button;
}

/// Shows a value as a semibold number with a smaller, fainter unit on the same baseline (the zoom's %, the turn's °)
class NumberButton : public QToolButton
{
public:
    using QToolButton::QToolButton;

    QSize sizeHint() const override
    {
        const QSize plain = QToolButton::sizeHint();
        const int padding = plain.width() - fontMetrics().horizontalAdvance(text());
        return QSize(qMax(0, padding) + qCeil(textWidth(numberFont(), unitFont())), plain.height());
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        QStyleOptionToolButton option;
        initStyleOption(&option);
        option.text.clear();
        style()->drawComplexControl(QStyle::CC_ToolButton, &option, &painter, this);

        const QFont number = numberFont();
        const QFont unit = unitFont();
        const QFontMetricsF numberMetrics(number);
        const QFontMetricsF unitMetrics(unit);
        // center on the digits' height rather than the font's
        const qreal baseline = rect().center().y() + 0.5 + numberMetrics.capHeight() / 2;
        qreal x = (width() - textWidth(number, unit)) / 2;
        QColor ink = palette().color(QPalette::ButtonText);
        const QColor faint = KisModernStyle::secondaryInk(ink);
        for (const Run &run : runs()) {
            painter.setFont(run.number ? number : unit);
            painter.setPen(run.number ? ink : faint);
            painter.drawText(QPointF(x, baseline), run.text);
            x += (run.number ? numberMetrics : unitMetrics).horizontalAdvance(run.text) + (run.number ? 0 : 0.5);
        }
    }

private:
    struct Run {
        QString text;
        bool number;
    };

    /// Splits the text into number runs (digits and separators) and the rest
    QList<Run> runs() const
    {
        QList<Run> runs;
        Q_FOREACH (const QChar c, text()) {
            const bool number = c.isDigit() || c == QLatin1Char('.') || c == QLatin1Char(',') || c == QLatin1Char('-') || c == QChar(0x2212);
            if (runs.isEmpty() || runs.last().number != number) {
                runs.append({QString(), number});
            }
            runs.last().text += c;
        }
        return runs;
    }

    qreal textWidth(const QFont &number, const QFont &unit) const
    {
        qreal sum = 0;
        for (const Run &run : runs()) {
            sum += QFontMetricsF(run.number ? number : unit).horizontalAdvance(run.text) + (run.number ? 0 : 0.5);
        }
        return sum;
    }

    QFont numberFont() const
    {
        return KisModernStyle::textFont(font(), 1.0, QFont::DemiBold);
    }

    QFont unitFont() const
    {
        return KisModernStyle::textFont(font(), 0.8);
    }
};

} // namespace

struct KisStudioCanvasHud::Private
{
    KisMainWindow *mainWindow {nullptr};
    bool active {false};
    /// The view's zoom as shown, 1 at 100%
    qreal zoomLevel {1.0};

    QWidget *progressBox {nullptr};
    QPointer<QWidget> progress;

    /// A mode that changes what a stroke does or what the view shows; shown while on, and a click turns it off
    struct Badge {
        QToolButton *button {nullptr};
        QPointer<QAction> action;
    };
    Badge alphaLock;
    Badge mirrorX;
    Badge mirrorY;
    Badge isolateLayer;
    Badge isolateGroup;
    Badge wrapAround;
    Badge softProof;
    Badge grid;
    /// The pixel grid shown or not, while zoomed in far enough to see it
    QToolButton *pixelGrid {nullptr};
    /// Onion skins turned on or off, while the image is animated
    QToolButton *onionSkins {nullptr};
    /// The selection's outline shown or not, while there is a selection
    QToolButton *selectionOutline {nullptr};
    /// The image's guides shown or not, while it has some
    QToolButton *guides {nullptr};

    QAction *valueView {nullptr};
    /// The actions whose buttons show a look while held and keep it when clicked
    QVector<QPointer<QAction>> peeks;
    /// The look as it was when its button was pressed, and how long it has been held
    bool peekWasOn {false};
    QElapsedTimer peekHeld;

    /// The look \p watched shows while held, if it is one of those buttons
    QAction *peekOf(QObject *watched) const
    {
        auto *button = qobject_cast<QToolButton *>(watched);
        QAction *action = button ? button->defaultAction() : nullptr;
        return action && action->isEnabled() && peeks.contains(action) ? action : nullptr;
    }
    QToolButton *rotation {nullptr};
    QToolButton *zoom {nullptr};
    /// Buttons added to it
    KisStudioBarButtons *buttons {nullptr};

    /// Where it was dragged to, as shares of the room it has (see KisStudioLayout::spotShare()); bottom right at first
    QPointF spot {1, 1};
    KisStudioGlide *glide {nullptr};
    /// Where the pointer alone puts it, while dragged
    std::optional<QPoint> byPointer;
    bool pressed {false};
    bool moving {false};
    QPoint pressPos;
    QPoint grab;

    QList<QMetaObject::Connection> viewConnections;

    /// Where its corner can go, as offset and extent: the canvas area less a margin
    QRect room(const QWidget *hud) const
    {
        const QWidget *area = hud->parentWidget();
        const int margin = 10;
        // above the timeline along the bottom
        const int timeline = area->property("studioTimelineReach").toInt();
        return QRect(margin, margin, area->width() - 2 * margin - hud->width(), area->height() - 2 * margin - hud->height() - timeline);
    }

    QAction *action(const char *name) const
    {
        return mainWindow->actionCollection()->action(QLatin1String(name));
    }

    void trigger(const char *name) const
    {
        if (QAction *found = action(name)) {
            found->trigger();
        }
    }

    /// The whole picture upright, and back to the place it was called from
    QPointer<QAction> fit;
    QPointer<KisView> wholeOf;
    KisStudioViewGlide::Place whole;
    KisStudioViewGlide::Place before;

    bool seesWhole() const
    {
        if (!wholeOf || wholeOf != mainWindow->activeView()) return false;
        KisStudioViewGlide::Place place = whole;
        // still fitted when a panel or the window made it another size
        const KisStudioViewGlide::Place now = KisStudioViewGlide::placeOf(wholeOf);
        if (now.mode == whole.mode && now.mode != KoZoomMode::ZOOM_CONSTANT) place.zoom = now.zoom;
        return KisStudioViewGlide::isAt(wholeOf, place);
    }

    void leftWhole()
    {
        if (fit && fit->isChecked() && !seesWhole()) fit->setChecked(false);
    }

    void toggleWhole()
    {
        KisView *view = mainWindow->activeView();
        if (!view) {
            fit->setChecked(false);
            return;
        }
        if (seesWhole()) {
            fit->setChecked(false);
            KisStudioViewGlide::goTo(view, before);
            return;
        }
        before = KisStudioViewGlide::placeOf(view);
        KisStudioViewGlide::glide(view, [this]() {
            trigger("reset_canvas_rotation");
            trigger("zoom_to_fit");
        });
        wholeOf = view;
        whole = KisStudioViewGlide::placeOf(view);
        fit->setChecked(true);
    }
};

KisStudioCanvasHud::KisStudioCanvasHud(KisMainWindow *mainWindow)
    : QWidget(mainWindow->centralWidget())
    , d(new Private)
{
    d->mainWindow = mainWindow;
    setObjectName(QStringLiteral("studioCanvasHud"));
    setAttribute(Qt::WA_TranslucentBackground);
    d->glide = new KisStudioGlide(this);

    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(KisModernStyle::space2, KisModernStyle::space1, KisModernStyle::space2, KisModernStyle::space1);
    layout->setSpacing(KisModernStyle::hairline);

    d->progressBox = new QWidget(this);
    auto *progressLayout = new QHBoxLayout(d->progressBox);
    progressLayout->setContentsMargins(0, 0, KisModernStyle::space1, 0);
    d->progressBox->hide();
    layout->addWidget(d->progressBox);

    for (auto [badge, name, tip] : {std::make_tuple(&d->alphaLock, "preserve_alpha", i18nc("@info:tooltip", "Alpha lock: paints only on what's already painted")),
                                    std::make_tuple(&d->mirrorX, "hmirror_action", i18nc("@info:tooltip", "Mirrored painting, across")),
                                    std::make_tuple(&d->mirrorY, "vmirror_action", i18nc("@info:tooltip", "Mirrored painting, up and down")),
                                    std::make_tuple(&d->isolateLayer, "isolate_active_layer", i18nc("@info:tooltip", "Only this layer shows")),
                                    std::make_tuple(&d->isolateGroup, "isolate_active_group", i18nc("@info:tooltip", "Only this group shows")),
                                    std::make_tuple(&d->wrapAround, "wrap_around_mode", i18nc("@info:tooltip", "Wrap around: the image tiles")),
                                    std::make_tuple(&d->softProof, "softProof", i18nc("@info:tooltip", "Soft proofing: colors as printed")),
                                    std::make_tuple(&d->grid, "view_grid", i18nc("@info:tooltip", "Grid"))}) {
        badge->action = d->action(name);
        badge->button = hudButton(this);
        badge->button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        badge->button->setCheckable(true);
        badge->button->setChecked(true);
        badge->button->setToolTip(tip);
        badge->button->hide();
        if (QAction *action = badge->action) {
            badge->button->setIcon(action->icon());
            connect(badge->button, &QToolButton::clicked, action, [action]() { if (action->isChecked()) action->trigger(); });
            connect(action, &QAction::toggled, this, &KisStudioCanvasHud::updateBadges);
        }
        layout->addWidget(badge->button);
    }
    d->grid.button->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(d->grid.button, &QWidget::customContextMenuRequested, this, [this]() {
        KisStudioGridCard::show(d->mainWindow ? d->mainWindow->viewManager() : nullptr, d->grid.button);
    });
    // what is only seen sometimes: shown when it can be, lit while on
    d->pixelGrid = hudButton(this);
    d->pixelGrid->setToolButtonStyle(Qt::ToolButtonIconOnly);
    d->pixelGrid->setCheckable(true);
    d->pixelGrid->setToolTip(i18nc("@info:tooltip", "Pixel grid"));
    d->pixelGrid->hide();
    if (QAction *show = d->action("view_pixel_grid")) {
        d->pixelGrid->setIcon(show->icon());
        connect(d->pixelGrid, &QToolButton::clicked, show, [show]() { show->trigger(); });
        connect(show, &QAction::toggled, this, &KisStudioCanvasHud::updateBadges);
    }
    layout->addWidget(d->pixelGrid);
    d->onionSkins = hudButton(this);
    d->onionSkins->setToolButtonStyle(Qt::ToolButtonIconOnly);
    d->onionSkins->setToolTip(i18nc("@info:tooltip", "Onion skins on or off"));
    d->onionSkins->hide();
    connect(d->onionSkins, &QToolButton::clicked, this, [this]() {
        if (QAction *toggle = d->action("toggle_onion_skin")) toggle->trigger();
    });
    layout->addWidget(d->onionSkins);
    d->selectionOutline = hudButton(this);
    d->selectionOutline->setToolButtonStyle(Qt::ToolButtonIconOnly);
    d->selectionOutline->setCheckable(true);
    d->selectionOutline->hide();
    if (QAction *show = d->action("toggle_display_selection")) d->selectionOutline->setIcon(show->icon());
    connect(d->selectionOutline, &QToolButton::clicked, this, [this]() { d->trigger("toggle_display_selection"); });
    layout->addWidget(d->selectionOutline);
    // guides are seen while painting along them and in the way otherwise: shown or hidden here, lit while shown
    d->guides = hudButton(this);
    d->guides->setObjectName(QStringLiteral("studio_hud_guides"));
    d->guides->setToolButtonStyle(Qt::ToolButtonIconOnly);
    d->guides->setCheckable(true);
    d->guides->setIcon(KisIconUtils::loadIcon(QStringLiteral("studio_guides")));
    d->guides->hide();
    if (QAction *show = d->action("view_toggle_painting_assistants")) {
        d->guides->setChecked(show->isChecked());
        connect(d->guides, &QToolButton::clicked, show, [this, show]() {
            show->trigger();
            d->guides->setChecked(show->isChecked());
        });
        connect(show, &QAction::toggled, this, &KisStudioCanvasHud::updateBadges);
    }
    layout->addWidget(d->guides);
    if (KisSelectionManager *selections = mainWindow->viewManager() ? mainWindow->viewManager()->selectionManager() : nullptr) {
        connect(selections, &KisSelectionManager::currentSelectionChanged, this, &KisStudioCanvasHud::updateBadges);
        connect(selections, &KisSelectionManager::displaySelectionChanged, this, &KisStudioCanvasHud::updateBadges);
    }

    // shows the image in grayscale, to judge its values
    auto *valueView = new QAction(KisIconUtils::loadIcon(QStringLiteral("studio_value")), i18nc("@action", "Value view"), mainWindow);
    valueView->setObjectName(QStringLiteral("studio_value_view"));
    valueView->setCheckable(true);
    valueView->setToolTip(i18nc("@info:tooltip the value view button", "Grayscale"));
    valueView->setShortcutContext(Qt::WindowShortcut);
    KisStudioShortcuts::restore(valueView);
    mainWindow->actionCollection()->addAction(valueView->objectName(), valueView);
    connect(valueView, &QAction::toggled, this, [](bool on) {
        KisOpenGLUpdateInfoBuilder::setValueView(on);
        // value view applies to every window, so keep all their buttons in sync
        Q_FOREACH (QPointer<KisMainWindow> window, KisPart::instance()->mainWindows()) {
            QAction *other = window ? window->actionCollection()->action(QStringLiteral("studio_value_view")) : nullptr;
            if (other) other->setChecked(on);
        }
        Q_FOREACH (QPointer<KisView> view, KisPart::instance()->views()) {
            KisCanvas2 *canvas = view ? view->canvasBase() : nullptr;
            if (canvas) canvas->updateCanvas();
        }
    });
    // a press shows it at once: let go quickly it stays, held it was only a look (eventFilter)
    KisStudioKeyHints::install();
    KisStudioPeek::springBack(valueView);
    if (QAction *mirror = d->action("mirror_canvas")) KisStudioPeek::springBack(mirror);
    KisStudioGestures::install(mainWindow);
    // the picture blurred, to judge big shapes and values; a key only
    auto *squint = new QAction(KisIconUtils::loadIcon(QStringLiteral("studio_squint")), i18nc("@action", "Squint"), mainWindow);
    squint->setObjectName(QStringLiteral("studio_squint"));
    squint->setToolTip(i18nc("@info:tooltip the squint button", "Blurred, to judge shapes and values"));
    squint->setCheckable(true);
    squint->setShortcutContext(Qt::WindowShortcut);
    KisStudioShortcuts::restore(squint);
    mainWindow->actionCollection()->addAction(squint->objectName(), squint);
    connect(squint, &QAction::toggled, this, [mainWindow](bool on) {
        KisView *view = mainWindow->activeView();
        KisStudioPeek::setSquint(view ? view->canvasBase() : nullptr, on);
    });
    KisStudioPeek::springBack(squint);
    // two layers chosen: on shows the lower in place of the upper, held it is a look; picking another layer ends it
    auto *compare = new QAction(i18nc("@action show one of two chosen layers in place of the other, in turn", "Compare layers"), mainWindow);
    compare->setObjectName(QStringLiteral("studio_compare_layers"));
    compare->setCheckable(true);
    compare->setShortcut(QKeySequence(Qt::ALT | Qt::Key_C));
    compare->setShortcutContext(Qt::WindowShortcut);
    KisStudioShortcuts::restore(compare);
    mainWindow->actionCollection()->addAction(compare->objectName(), compare);
    connect(compare, &QAction::toggled, this, [mainWindow](bool on) {
        KisView *view = mainWindow->activeView();
        KisViewManager *manager = mainWindow->viewManager();
        if (!view || !manager || !manager->nodeManager()) return;
        KisStudioSolo::compare(view->image(), on ? manager->nodeManager()->selectedNodes() : KisNodeList());
    });
    KisStudioPeek::springBack(compare);
    if (KisViewManager *manager = mainWindow->viewManager()) {
        connect(manager->canvasResourceProvider(), &KisCanvasResourceProvider::sigNodeChanged, this, [mainWindow, compare]() {
            if (compare->isChecked()) {
                compare->setChecked(false);
                return;
            }
            KisView *view = mainWindow->activeView();
            if (view) KisStudioSolo::compare(view->image(), KisNodeList());
        });
    }
    // what of the image upstream Krita shows otherwise; only when asked
    auto *kritaCheck = new QAction(i18nc("@action how the image opens in upstream Krita", "Opens in Krita"), mainWindow);
    kritaCheck->setObjectName(QStringLiteral("studio_krita_check"));
    kritaCheck->setShortcutContext(Qt::WindowShortcut);
    KisStudioShortcuts::restore(kritaCheck);
    mainWindow->actionCollection()->addAction(kritaCheck->objectName(), kritaCheck);
    connect(kritaCheck, &QAction::triggered, this, [mainWindow]() {
        KisStudioKritaCheck::show(mainWindow->viewManager());
    });
    // the whole picture, upright, in one key, and the same key goes back to where the work was
    auto *fit = new QAction(i18nc("@action fit the image in the view and turn it upright", "Fit and straighten"), mainWindow);
    fit->setObjectName(QStringLiteral("studio_fit_view"));
    fit->setShortcutContext(Qt::WindowShortcut);
    fit->setCheckable(true);
    KisStudioShortcuts::restore(fit);
    mainWindow->actionCollection()->addAction(fit->objectName(), fit);
    connect(fit, &QAction::triggered, this, [this]() { d->toggleWhole(); });
    KisStudioPeek::springBack(fit);
    d->fit = fit;
    d->valueView = valueView;
    // looks at the picture that go when let go, if held (eventFilter)
    d->peeks = {valueView, squint};
    if (QAction *mirror = d->action("mirror_canvas")) d->peeks << mirror;

    // its buttons, pinned and unpinned as the top bar's (mirror, grayscale and squint by default); made once their
    // actions are
    d->buttons = new KisStudioBarButtons(mainWindow, this, KisStudioBarButtons::ViewPill);
    d->buttons->installEventFilter(this);
    for (QAbstractButton *button : d->buttons->findChildren<QAbstractButton *>(QString(), Qt::FindDirectChildrenOnly)) {
        button->installEventFilter(this);
    }
    layout->addWidget(d->buttons);

    // shown only while the canvas is rotated; a click resets the rotation
    d->rotation = new NumberButton(this);
    d->rotation->setAutoRaise(true);
    d->rotation->setFocusPolicy(Qt::NoFocus);
    d->rotation->setToolButtonStyle(Qt::ToolButtonTextOnly);
    d->rotation->setObjectName(QStringLiteral("studio_hud_rotation"));
    d->rotation->setToolTip(i18nc("@info:tooltip", "Rotation\nClick: straighten\nScroll: turn"));
    connect(d->rotation, &QToolButton::clicked, this, [this]() {
        KisStudioViewGlide::glide(d->mainWindow->activeView(), [this]() { d->trigger("reset_canvas_rotation"); });
    });
    layout->addWidget(d->rotation);

    // no menu: a click goes to 100%, and from there to fit the window; the wheel zooms
    d->zoom = new NumberButton(this);
    d->zoom->setObjectName(QStringLiteral("studio_hud_zoom"));
    d->zoom->setAutoRaise(true);
    d->zoom->setFocusPolicy(Qt::NoFocus);
    d->zoom->setToolButtonStyle(Qt::ToolButtonTextOnly);
    d->zoom->setToolTip(i18nc("@info:tooltip", "Zoom\nClick: 100% ↔ fit\nScroll: zoom\nDrag: move"));
    d->zoom->installEventFilter(this);
    connect(d->zoom, &QToolButton::clicked, this, [this]() {
        // what shows as 100% counts as 100%
        const char *there = qRound(d->zoomLevel * 100.0) == 100 ? "zoom_to_fit" : "zoom_to_100pct";
        KisStudioViewGlide::glide(d->mainWindow->activeView(), [this, there]() { d->trigger(there); });
    });
    layout->addWidget(d->zoom);

    // a drag on any of its own buttons moves the pill
    for (QToolButton *button : {d->alphaLock.button, d->mirrorX.button, d->mirrorY.button, d->isolateLayer.button, d->isolateGroup.button,
                                d->wrapAround.button, d->softProof.button, d->grid.button, d->pixelGrid, d->onionSkins, d->selectionOutline,
                                d->guides, d->rotation}) {
        button->installEventFilter(this);
    }
    d->spot = savedSpot(d->spot);
    connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, this, [this](const QString &id) {
        if (id == shownKey) viewChanged();
        // an undo or redo of where the bars are
        if (id == arrangementKey && !d->moving) {
            const QPointF spot = savedSpot(QPointF(1, 1));
            if (spot != d->spot) {
                d->spot = spot;
                if (isVisible()) reposition();
            }
        }
    });

    parentWidget()->installEventFilter(this);
    if (QAction *canvasOnly = d->action("view_show_canvas_only")) {
        connect(canvasOnly, &QAction::toggled, this, &KisStudioCanvasHud::viewChanged);
    }
    connect(mainWindow, &KisMainWindow::activeViewChanged, this, &KisStudioCanvasHud::viewChanged);
    // home (the start page) over the images, or back
    if (auto *pages = qobject_cast<QStackedWidget *>(mainWindow->centralWidget())) {
        connect(pages, &QStackedWidget::currentChanged, this, &KisStudioCanvasHud::viewChanged);
    }
    // when the last document closes no view becomes active; only the view manager reports it
    if (KisViewManager *viewManager = mainWindow->viewManager()) {
        connect(viewManager, &KisViewManager::viewChanged, this, &KisStudioCanvasHud::viewChanged);
    }
    hide();
}

KisStudioCanvasHud::~KisStudioCanvasHud() = default;

void KisStudioCanvasHud::setActive(bool active)
{
    if (d->active == active) {
        return;
    }
    d->active = active;

    QStatusBar *statusBar = d->mainWindow->statusBar();
    if (active) {
        QWidget *progress = statusBar ? statusBar->findChild<QWidget *>(QStringLiteral("ProgressBar")) : nullptr;
        if (progress) {
            statusBar->removeWidget(progress);
            d->progressBox->layout()->addWidget(progress);
            progress->show();
            d->progress = progress;
            // the bar shows and hides itself; the box only takes space while the bar is visible
            if (QProgressBar *bar = progress->findChild<QProgressBar *>()) {
                bar->installEventFilter(this);
                d->progressBox->setVisible(!bar->isHidden());
            }
        }
    } else {
        // the value view button leaves with the Studio layout, so value view is turned off
        if (d->valueView) d->valueView->setChecked(false);
        if (d->progress && statusBar) {
            if (QProgressBar *bar = d->progress->findChild<QProgressBar *>()) {
                bar->removeEventFilter(this);
            }
            d->progressBox->layout()->removeWidget(d->progress);
            statusBar->addWidget(d->progress);
            d->progress->show();
        }
        d->progress = nullptr;
        d->progressBox->hide();
    }
    viewChanged();
}

void KisStudioCanvasHud::viewChanged()
{
    Q_FOREACH (const QMetaObject::Connection &connection, d->viewConnections) {
        disconnect(connection);
    }
    d->viewConnections.clear();

    // while the last document closes the window's active view is still set, but the view manager has none
    KisViewManager *viewManager = d->mainWindow->viewManager();
    KisView *view = viewManager && viewManager->canvasBase() ? d->mainWindow->activeView() : nullptr;
    // canvas-only means only the canvas, and home (the start page) shows no canvas
    QAction *canvasOnly = d->action("view_show_canvas_only");
    if (!view || !d->active || (canvasOnly && canvasOnly->isChecked()) || d->mainWindow->isWelcomeScreenShown()
        || !KisConfig(true).readEntry(shownKey, true)) {
        hide();
        return;
    }

    KisCanvasController *controller = view->canvasController();
    if (controller) {
        d->viewConnections << connect(controller->proxyObject, &KoCanvasControllerProxyObject::effectiveZoomChanged,
                                      this, &KisStudioCanvasHud::updateZoom);
        d->viewConnections << connect(controller->proxyObject, &KoCanvasControllerProxyObject::documentRotationChanged,
                                      this, &KisStudioCanvasHud::updateRotation);
        // moved on from the whole picture: the key shows it anew, from here
        auto moved = [this]() { d->leftWhole(); };
        d->viewConnections << connect(controller->proxyObject, &KoCanvasControllerProxyObject::effectiveZoomChanged, this, moved);
        d->viewConnections << connect(controller->proxyObject, &KoCanvasControllerProxyObject::documentRotationChanged, this, moved);
        d->viewConnections << connect(controller->proxyObject, &KoCanvasControllerProxyObject::canvasOffsetChanged, this, moved);
    }
    d->leftWhole();
    if (KisCanvas2 *canvas = view->canvasBase()) {
        // the guides' button comes and goes with them
        if (KisPaintingAssistantsDecorationSP guides = canvas->paintingAssistantsDecoration()) {
            d->viewConnections << connect(guides.data(), &KisPaintingAssistantsDecoration::assistantChanged, this, &KisStudioCanvasHud::updateBadges);
        }
        updateZoom(canvas->coordinatesConverter()->effectiveZoom());
        updateRotation(canvas->rotationAngle());
        // the grayscale is drawn by the OpenGL canvas alone
        if (d->valueView) d->valueView->setEnabled(canvas->canvasIsOpenGL());
    }

    updateBadges();
    show();
    KisStudioLayout::keepAbove(this);
    reposition();
}

void KisStudioCanvasHud::updateBadges()
{
    bool changed = false;
    auto showIf = [&changed](QToolButton *button, bool on) {
        if (button->isVisibleTo(button->parentWidget()) == on) return;
        button->setVisible(on);
        changed = true;
    };
    for (const Private::Badge *badge : {&d->alphaLock, &d->mirrorX, &d->mirrorY, &d->isolateLayer, &d->isolateGroup, &d->wrapAround, &d->softProof, &d->grid}) {
        showIf(badge->button, badge->action && badge->action->isChecked());
    }
    QAction *pixelGrid = d->action("view_pixel_grid");
    showIf(d->pixelGrid, pixelGrid && d->zoomLevel >= KisConfig(true).getPixelGridDrawingThreshold());
    if (pixelGrid) d->pixelGrid->setChecked(pixelGrid->isChecked());
    QAction *onion = d->action("toggle_onion_skin");
    KisImageSP image = d->mainWindow->viewManager() ? d->mainWindow->viewManager()->image() : nullptr;
    showIf(d->onionSkins, onion && image && image->animationInterface()->hasAnimation());
    if (onion && d->onionSkins->icon().isNull()) d->onionSkins->setIcon(onion->icon());
    KisSelectionManager *selections = d->mainWindow->viewManager() ? d->mainWindow->viewManager()->selectionManager() : nullptr;
    // like the guides: there while there is a selection, lit while its outline shows
    const bool hasSelection = selections && selections->haveAnySelectionWithPixels();
    showIf(d->selectionOutline, hasSelection);
    if (hasSelection) {
        const bool shown = selections->displaySelection();
        d->selectionOutline->setChecked(shown);
        d->selectionOutline->setToolTip(shown ? i18nc("@info:tooltip the selection outline button, while it shows", "Selection outline\nClick: hide")
                                             : i18nc("@info:tooltip the selection outline button, while hidden", "Selection outline hidden\nClick: show"));
    }
    KisCanvas2 *canvas = d->mainWindow->viewManager() ? d->mainWindow->viewManager()->canvasBase() : nullptr;
    const bool hasGuides = canvas && canvas->paintingAssistantsDecoration() && !canvas->paintingAssistantsDecoration()->assistants().isEmpty();
    showIf(d->guides, hasGuides);
    if (QAction *show = d->action("view_toggle_painting_assistants")) {
        d->guides->setChecked(show->isChecked());
        d->guides->setToolTip(show->isChecked() ? i18nc("@info:tooltip the guides button, while they show", "Guides\nClick: hide")
                                                : i18nc("@info:tooltip the guides button, while hidden", "Guides hidden\nClick: show"));
    }
    if (changed && isVisible()) reposition();
}

void KisStudioCanvasHud::updateZoom(qreal zoom)
{
    const bool pixelsBefore = d->zoomLevel >= KisConfig(true).getPixelGridDrawingThreshold();
    d->zoomLevel = zoom;
    // the pixel grid's button comes and goes with the zoom it shows at
    if ((zoom >= KisConfig(true).getPixelGridDrawingThreshold()) != pixelsBefore) updateBadges();
    // a zoom gesture reports every step, most of them showing the same number
    const QString text = i18nc("zoom level, %1 is the percentage", "%1%", QString::number(zoom * 100.0, 'f', zoom < 0.1 ? 1 : 0));
    if (text == d->zoom->text()) return;
    d->zoom->setText(text);
    reposition();
}

void KisStudioCanvasHud::updateRotation(qreal angle)
{
    qreal normalized = std::fmod(angle, 360.0);
    if (normalized > 180.0) normalized -= 360.0;
    if (normalized < -180.0) normalized += 360.0;
    const bool rotated = qAbs(normalized) > 0.05;
    const QString text = i18nc("canvas rotation, %1 is the angle", "%1°", QString::number(normalized, 'f', 0));
    if (rotated == d->rotation->isVisibleTo(this) && text == d->rotation->text()) return;
    d->rotation->setVisible(rotated);
    d->rotation->setText(text);
    reposition();
}

void KisStudioCanvasHud::reposition()
{
    if (!parentWidget()) {
        return;
    }
    adjustSize();
    // anywhere that is free: off the bars, the tool rail and the panels, the least it takes (while dragged too,
    // so it shows where it will stay)
    const QRect room = d->room(this);
    const QSize grown = KisStudioLayout::spotGrowth(this);
    const QPoint wanted(room.left() + KisStudioLayout::spotOffset(d->spot.x(), room.width(), grown.width()),
                        room.top() + KisStudioLayout::spotOffset(d->spot.y(), room.height(), grown.height()));
    const QRect at = KisStudioLayout::clearOfOthers(this, QRect(wanted, size()), room);
    d->glide->moveTo(at.topLeft(), d->byPointer);
    KisStudioLayout::keepAbove(this);
}

bool KisStudioCanvasHud::drag(QMouseEvent *event, QWidget *from)
{
    const QPoint global = event->globalPos();
    switch (event->type()) {
    case QEvent::MouseButtonPress:
        if (event->button() != Qt::LeftButton) return false;
        d->pressed = true;
        d->moving = false;
        d->pressPos = global;
        d->grab = mapFromGlobal(global);
        return false;
    case QEvent::MouseMove: {
        if (!d->pressed || !(event->buttons() & Qt::LeftButton)) return false;
        // pens wobble, so only a clear move counts as a drag
        if (!d->moving) {
            if ((global - d->pressPos).manhattanLength() <= KisModernStyle::dragDistance(event)) return false;
            d->moving = true;
            raise();
            if (auto *button = qobject_cast<QAbstractButton *>(from)) button->setDown(false);
            setCursor(Qt::ClosedHandCursor);
        }
        // caught by the edges, the corners and the middle as it goes, so it shows where it will stay
        const QRect room = d->room(this);
        const QPoint at = parentWidget()->mapFromGlobal(global) - d->grab;
        const QSize grown = KisStudioLayout::spotGrowth(this);
        d->spot = QPointF(KisStudioLayout::spotShare(at.x() - room.left(), room.width(), grown.width()),
                          KisStudioLayout::spotShare(at.y() - room.top(), room.height(), grown.height()));
        d->byPointer = QPoint(qBound(room.left(), at.x(), room.left() + room.width()), qBound(room.top(), at.y(), room.top() + room.height()));
        reposition();
        d->byPointer.reset();
        return true;
    }
    case QEvent::MouseButtonRelease:
        if (event->button() != Qt::LeftButton || !d->pressed) return false;
        d->pressed = false;
        if (!d->moving) return false;
        d->moving = false;
        unsetCursor();
        if (auto *button = qobject_cast<QAbstractButton *>(from)) button->setDown(false);
        KisSettingsRegistry::writeLater(spotKey, QString(QString::number(d->spot.x()) + QLatin1Char(',') + QString::number(d->spot.y())));
        // part of where the bars are: a step of the undo history, as a move of the rail is
        KisSettingsRegistry::instance()->setValue(arrangementKey, KisStudioLayout::arrangementNow());
        return true;
    default:
        return false;
    }
}

void KisStudioCanvasHud::mousePressEvent(QMouseEvent *event)
{
    drag(event, this);
    event->accept();
}

void KisStudioCanvasHud::mouseMoveEvent(QMouseEvent *event)
{
    drag(event, this);
}

void KisStudioCanvasHud::mouseReleaseEvent(QMouseEvent *event)
{
    drag(event, this);
}

void KisStudioCanvasHud::contextMenuEvent(QContextMenuEvent *event)
{
    event->accept();
    d->buttons->showRestoreCard(event->globalPos(), {[](KisStudioItemCard *card) {
        card->addHeaderCommand({KisIconUtils::loadIcon(QStringLiteral("studio_hidden")), i18nc("@info:tooltip", "Hide"),
                          []() { KisSettingsRegistry::instance()->setValue(shownKey, false); }});
    }});
}

bool KisStudioCanvasHud::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget() && (event->type() == QEvent::Resize || event->type() == QEvent::LayoutRequest)) {
        reposition();
    } else if (watched == d->buttons) {
        // its buttons came or went
        if (event->type() == QEvent::LayoutRequest) QTimer::singleShot(0, this, &KisStudioCanvasHud::reposition);
        // a drag on one moves the pill, as on the pill's own buttons, before the button picks itself up
        if (event->type() == QEvent::ChildAdded) {
            if (auto *button = qobject_cast<QAbstractButton *>(static_cast<QChildEvent *>(event)->child())) button->installEventFilter(this);
        }
    } else if (watched != parentWidget()
               && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonRelease)
               && drag(static_cast<QMouseEvent *>(event), qobject_cast<QWidget *>(watched))) {
        // only on itself: a press another pill let through to the canvas area isn't its drag
        // a press on a look that became a move of the pill was no click: what it showed goes
        QAction *peek = d->peekOf(watched);
        if (peek && event->type() == QEvent::MouseButtonRelease && !d->peekWasOn) peek->setChecked(false);
        return true;
    } else if (d->peekOf(watched)
               && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick || event->type() == QEvent::MouseButtonRelease)
               && static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
        // a press shows it at once: let go quickly it stays, held it was only a look; a second quick press is a press
        // too, let through the button would go down and never come up
        QAction *peek = d->peekOf(watched);
        if (event->type() != QEvent::MouseButtonRelease) {
            d->peekWasOn = peek->isChecked();
            d->peekHeld.start();
            if (!d->peekWasOn) peek->setChecked(true);
        } else if (d->peekWasOn || d->peekHeld.elapsed() >= KisModernStyle::holdInterval()) {
            // a click while on turns it off; held, it was a look
            peek->setChecked(false);
        }
        return true;
    } else if (watched == d->rotation && event->type() == QEvent::Wheel) {
        // to the next whole 15° each notch, 1° with Shift
        auto *wheel = static_cast<QWheelEvent *>(event);
        const int steps = KisModernStyle::wheelSteps(wheel, watched);
        KisView *view = d->mainWindow->activeView();
        KisCanvasController *controller = view ? view->canvasController() : nullptr;
        if (steps && controller && view->canvasBase()) {
            const qreal step = wheel->modifiers() & Qt::ShiftModifier ? 1.0 : 15.0;
            const qreal angle = view->canvasBase()->rotationAngle();
            const qreal from = steps > 0 ? std::floor(angle / step + 0.001) : std::ceil(angle / step - 0.001);
            controller->rotateCanvas((from + steps) * step - angle);
        }
        return true;
    } else if (watched == d->zoom && event->type() == QEvent::Wheel) {
        // one zoom step per wheel notch, however fine the wheel
        const int steps = KisModernStyle::wheelSteps(static_cast<QWheelEvent *>(event), watched);
        for (int i = 0; i < qAbs(steps); i++) {
            d->trigger(steps > 0 ? "view_zoom_in" : "view_zoom_out");
        }
        return true;
    } else if (qobject_cast<QProgressBar *>(watched)
               && (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent)) {
        // ShowToParent, because Show only arrives while the box is already visible
        d->progressBox->setVisible(event->type() == QEvent::ShowToParent);
        reposition();
    }
    return QWidget::eventFilter(watched, event);
}

void KisStudioCanvasHud::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF pill = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const QPainterPath shape = KisStudioGlass::paint(painter, this, pill, pill.height() / 2);
    QColor border = palette().color(QPalette::WindowText);
    border.setAlphaF(0.14);
    KisStudioGlass::paintBorder(painter, this, shape, border);
}
