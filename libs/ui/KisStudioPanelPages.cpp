/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioPanelPages.h"

#include "KisStudioHistoryPage.h"

#include <QAbstractItemView>
#include <QAction>
#include <QSharedPointer>
#include <kis_config.h>
#include "KisSettingsRegistry.h"
#include <QCoreApplication>
#include <QBoxLayout>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QLinearGradient>
#include <QAbstractButton>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>

#include <kactioncollection.h>
#include <klocalizedstring.h>

#include <KisModernStyle.h>
#include <KisSentenceCase.h>
#include <KoColor.h>
#include <KoColorSpaceRegistry.h>
#include <kis_color_button.h>
#include <kis_icon_utils.h>

#include "KisMainWindow.h"
#include "KisPart.h"
#include "widgets/KisStudioColorField.h"
#include "widgets/KisStudioValueRow.h"

namespace
{

/// Keeps a control of Krita's panel out of sight while the page is there, also when the panel shows it again
class Kept : public QObject
{
public:
    explicit Kept(QWidget *widget)
        : QObject(widget)
        , m_widget(widget)
        , m_wasHidden(widget->isHidden())
    {
        widget->installEventFilter(this);
        widget->hide();
    }

    void giveBack()
    {
        m_widget->removeEventFilter(this);
        m_widget->setVisible(!m_wasHidden);
        deleteLater();
    }

    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::ShowToParent) {
            // the panel showing it means it would be shown without the page
            m_wasHidden = false;
            QPointer<QWidget> widget = m_widget;
            QTimer::singleShot(0, m_widget, [widget]() {
                if (widget) widget->hide();
            });
        }
        return false;
    }

private:
    QWidget *m_widget;
    bool m_wasHidden;
};

qreal valueOf(QAbstractSpinBox *spin)
{
    if (auto *whole = qobject_cast<QSpinBox *>(spin)) return whole->value();
    if (auto *real = qobject_cast<QDoubleSpinBox *>(spin)) return real->value();
    return 0;
}

void setValueOf(QAbstractSpinBox *spin, qreal value)
{
    if (auto *whole = qobject_cast<QSpinBox *>(spin)) whole->setValue(qRound(value));
    else if (auto *real = qobject_cast<QDoubleSpinBox *>(spin)) real->setValue(value);
}

/// The page: what it added and what it hid, to be undone together
class Page : public QWidget
{
public:
    explicit Page(QWidget *parent)
        : QWidget(parent)
    {
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(KisModernStyle::space1 + KisModernStyle::hairline);
    }

    void keep(QWidget *widget)
    {
        if (widget) m_kept << new Kept(widget);
    }

    std::function<void()> undo()
    {
        QPointer<Page> page = this;
        QList<QPointer<Kept>> kept;
        for (Kept *one : m_kept) kept << one;
        return [page, kept]() {
            for (const QPointer<Kept> &one : kept) {
                if (one) one->giveBack();
            }
            if (page) page->deleteLater();
        };
    }

private:
    QList<Kept *> m_kept;
};

template <typename T>
T *named(QWidget *root, const char *name)
{
    return root->findChild<T *>(QLatin1String(name));
}

std::function<void()> onionSkinsPage(QWidget *content)
{
    auto *box = qobject_cast<QBoxLayout *>(content->layout());
    QWidget *tint = named<QWidget>(content, "doubleTintFactor");
    if (!box || !tint) return {};
    auto *page = new Page(content);
    for (const char *name : {"btnShowHide", "lblPrevColor", "lblNextColor", "btnBackwardColor", "btnForwardColor", "doubleTintFactor", "line"}) {
        page->keep(named<QWidget>(content, name));
    }
    // shown without the panel's own disclosure, as always shown
    KisStudioValueRow::Range percent;
    percent.maximum = 100;
    percent.suffix = QStringLiteral("%");
    auto *spin = qobject_cast<QAbstractSpinBox *>(tint);
    if (spin) {
        // the row follows a control that is kept hidden: it is shown by itself
        auto *row = new KisStudioValueRow(i18nc("onion skins: how strongly frames are tinted", "Tint"), page);
        row->setClickSetsValue(true);
        row->setRange(percent);
        row->setDefaultValue(75);
        row->setValue(valueOf(spin));
        QPointer<QAbstractSpinBox> target = spin;
        QObject::connect(row, &KisStudioValueRow::valueChanged, page, [target](qreal value) {
            if (target) setValueOf(target, value);
        });
        if (auto *real = qobject_cast<QDoubleSpinBox *>(spin)) {
            QObject::connect(real, QOverload<double>::of(&QDoubleSpinBox::valueChanged), row, [row](double value) { row->setValue(value); });
        }
        page->layout()->addWidget(row);
    }
    const QVector<QPair<QString, const char *>> colors = {{i18nc("onion skins: tint of the frames before", "Before"), "btnBackwardColor"},
                                                          {i18nc("onion skins: tint of the frames after", "After"), "btnForwardColor"}};
    for (const auto &color : colors) {
        auto *button = named<KisColorButton>(content, color.second);
        if (!button) continue;
        auto *row = new QWidget(page);
        auto *rowLayout = new QHBoxLayout(row);
        // the name where the value rows' names are
        rowLayout->setContentsMargins(KisModernStyle::space1 + KisModernStyle::hairline, 0, 0, 0);
        rowLayout->addWidget(new QLabel(color.first, row), 1);
        auto *field = new KisStudioColorField(row);
        field->setColor(button->color().toQColor());
        QPointer<KisColorButton> target = button;
        QObject::connect(field, &KisStudioColorField::colorChanged, page, [target](const QColor &picked) {
            if (!target) return;
            target->setColor(KoColor(picked, KoColorSpaceRegistry::instance()->rgb8()));
        });
        QObject::connect(button, &KisColorButton::changed, field, [field](const KoColor &now) { field->setColor(now.toQColor()); });
        rowLayout->addWidget(field);
        page->layout()->addWidget(row);
    }
    // under the frames' bars, above the filter by color label
    QWidget *filter = named<QWidget>(content, "colorFilterGroupbox");
    const int at = filter ? box->indexOf(filter) : -1;
    box->insertWidget(at >= 0 ? at : box->count(), page);
    return page->undo();
}

/// The animation panels' title bars without Krita's lock and float buttons, which the Studio places itself
std::function<void()> animationTitleBar(QDockWidget *dock)
{
    QWidget *bar = dock->titleBarWidget();
    if (!bar) return {};
    QList<QPointer<QWidget>> hidden;
    Q_FOREACH (QWidget *button, bar->findChildren<QWidget *>()) {
        if (button->inherits("KoDockWidgetTitleBarButton") && !button->isHidden()) hidden << button;
    }
    const QList<QPushButton *> pushes = bar->findChildren<QPushButton *>();
    // the float button comes before the close button
    if (!pushes.isEmpty() && !pushes.first()->isHidden()) hidden << pushes.first();
    for (const QPointer<QWidget> &widget : hidden) widget->hide();
    // the onion skins' settings open under the timeline's onion button
    QPointer<QDockWidget> onion = dock->window() ? dock->window()->findChild<QDockWidget *>(QStringLiteral("OnionSkinsDocker")) : nullptr;
    if (QWidget *button = bar->findChild<QWidget *>(QStringLiteral("btnOnionSkinsMenu")); button && onion) {
        onion->setProperty("studioAnchor", QVariant::fromValue<QObject *>(button));
    }
    // its title in sentence case, as Skissa's text is
    QList<QPair<QPointer<QLabel>, QString>> titles;
    Q_FOREACH (QLabel *title, bar->findChildren<QLabel *>(QString(), Qt::FindDirectChildrenOnly)) {
        titles << qMakePair(QPointer<QLabel>(title), title->text());
        title->setText(KisSentenceCase::of(title->text()));
    }
    return [hidden, titles, onion]() {
        if (onion) onion->setProperty("studioAnchor", QVariant());
        for (const QPointer<QWidget> &widget : hidden) {
            if (widget) widget->show();
        }
        for (const auto &title : titles) {
            if (title.first) title.first->setText(title.second);
        }
    };
}

/// The timeline as a panel of the Studio's own: the docker shows its Studio timeline while this property is set
std::function<void()> studioTimeline(QDockWidget *dock)
{
    QWidget *bar = dock->titleBarWidget();
    if (bar && bar->inherits("KisUtilityTitleBar")) return animationTitleBar(dock);
    dock->setProperty("studioTimeline", true);
    // the onion skins' settings open under its onion button
    QPointer<QDockWidget> onion = dock->window() ? dock->window()->findChild<QDockWidget *>(QStringLiteral("OnionSkinsDocker")) : nullptr;
    if (QWidget *button = dock->findChild<QWidget *>(QStringLiteral("btnOnionSkinsMenu")); button && onion) {
        onion->setProperty("studioAnchor", QVariant::fromValue<QObject *>(button));
    }
    QPointer<QDockWidget> timeline = dock;
    return [timeline, onion]() {
        if (onion) onion->setProperty("studioAnchor", QVariant());
        if (timeline) timeline->setProperty("studioTimeline", false);
    };
}

/// Lets a right-click put the view back to the whole image
/// Keeps a widget over the whole of the one it watches
class Cover : public QObject
{
public:
    Cover(QWidget *under, QWidget *over)
        : QObject(under)
        , m_over(over)
    {
        under->installEventFilter(this);
        over->setGeometry(under->rect());
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::Resize && m_over) m_over->setGeometry(static_cast<QWidget *>(watched)->rect());
        return false;
    }

private:
    QPointer<QWidget> m_over;
};

/// The time-lapse's controls over the bottom of the overview's picture, on a fade into the panel: shown while the
/// pointer is on the picture, and while recording (they are its sign)
class ControlsOnPicture : public QObject
{
public:
    ControlsOnPicture(QWidget *picture, QWidget *controls)
        : QObject(picture)
        , m_picture(picture)
        , m_controls(controls)
        , m_fade(new QWidget(picture))
    {
        m_fade->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_fade->installEventFilter(this);
        controls->setParent(picture);
        controls->setProperty("studioOverlay", true);
        // hover moves tell where the pointer is: entering is not always sent
        picture->setAttribute(Qt::WA_Hover, true);
        picture->installEventFilter(this);
        controls->installEventFilter(this);
        Q_FOREACH (QAbstractButton *button, controls->findChildren<QAbstractButton *>()) {
            if (!button->isCheckable()) continue;
            m_record = button;
            connect(button, &QAbstractButton::toggled, this, [this]() { update(); });
            break;
        }
        place();
        update();
    }

    ~ControlsOnPicture() override
    {
        delete m_fade.data();
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_fade && event->type() == QEvent::Paint) {
            // the panel's ink fading in under the controls, so they read on any picture
            QPainter painter(m_fade);
            QLinearGradient fade(0, 0, 0, m_fade->height());
            QColor ink = m_fade->palette().color(QPalette::Window);
            for (int i = 0; i <= 4; i++) {
                const qreal t = i / 4.0;
                ink.setAlphaF(0.6 * t * t);
                fade.setColorAt(t, ink);
            }
            painter.fillRect(m_fade->rect(), fade);
            return true;
        }
        switch (event->type()) {
        case QEvent::Resize:
        case QEvent::LayoutRequest:
            place();
            break;
        case QEvent::Enter:
        case QEvent::HoverEnter:
        case QEvent::HoverMove:
        case QEvent::MouseMove:
            if (!m_hovered) {
                m_hovered = true;
                update();
            }
            break;
        case QEvent::Leave:
        case QEvent::HoverLeave:
            // leaving the picture, not going onto the controls over it
            if (watched == m_picture && m_hovered) {
                QTimer::singleShot(0, this, [this]() {
                    m_hovered = m_controls && m_controls->underMouse();
                    update();
                });
            }
            break;
        default:
            break;
        }
        return false;
    }

private:
    void place()
    {
        if (!m_picture || !m_controls) return;
        const int side = KisModernStyle::space2;
        const int height = m_controls->sizeHint().height();
        const QRect at(side, m_picture->height() - height - side, m_picture->width() - 2 * side, height);
        m_controls->setGeometry(at);
        if (m_fade) m_fade->setGeometry(0, at.top() - side, m_picture->width(), m_picture->height() - at.top() + side);
    }

    void update()
    {
        if (!m_picture || !m_controls) return;
        const bool shown = m_hovered || (m_record && m_record->isChecked());
        m_controls->setVisible(shown);
        if (m_fade) {
            m_fade->setVisible(shown);
            m_fade->raise();
        }
        m_controls->raise();
        place();
    }

    QPointer<QWidget> m_picture;
    QPointer<QWidget> m_controls;
    QPointer<QWidget> m_fade;
    QPointer<QAbstractButton> m_record;
    bool m_hovered {false};
};

class FitOnRightClick : public QObject
{
public:
    using QObject::QObject;

    // a right drag turns the view (the overview's own); a right click without one fits and straightens it
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::ContextMenu) return true;
        if (event->type() != QEvent::MouseButtonPress && event->type() != QEvent::MouseButtonRelease && event->type() != QEvent::MouseMove) {
            return false;
        }
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (event->type() == QEvent::MouseButtonPress) {
            if (mouse->button() == Qt::RightButton) {
                m_pressAt = mouse->pos();
                m_turned = false;
            }
        } else if (event->type() == QEvent::MouseMove) {
            if ((mouse->buttons() & Qt::RightButton) && (mouse->pos() - m_pressAt).manhattanLength() >= KisModernStyle::dragDistance(mouse)) {
                m_turned = true;
            }
        } else if (mouse->button() == Qt::RightButton && !m_turned) {
            KisMainWindow *window = KisPart::instance()->currentMainwindow();
            // straightened before it fits, so a turned view ends as an upright one does
            if (QAction *action = window ? window->actionCollection()->action(QStringLiteral("studio_fit_view")) : nullptr) action->trigger();
        }
        return false;
    }

private:
    QPoint m_pressAt;
    bool m_turned {false};
};

/// The time-lapse under the overview's picture, its frames shown over the picture while its line is dragged
std::function<void()> withTimelapse(QDockWidget *dock, QWidget *content, QWidget *picture)
{
    QWidget *window = dock->window();
    QDockWidget *recorder = window ? window->findChild<QDockWidget *>(QStringLiteral("RecorderDocker")) : nullptr;
    QWidget *page = recorder ? recorder->widget() : nullptr;
    auto *pageLayout = page ? qobject_cast<QBoxLayout *>(page->layout()) : nullptr;
    QWidget *controls = page ? page->findChild<QWidget *>(QStringLiteral("timelapseControls")) : nullptr;
    QWidget *preview = page ? page->findChild<QWidget *>(QStringLiteral("timelapsePreview")) : nullptr;
    if (!pageLayout || !controls || !preview) return {};

    auto *box = new QWidget;
    auto *layout = new QVBoxLayout(box);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(KisModernStyle::space2);
    layout->addWidget(content, 1);
    preview->setParent(picture);
    preview->setProperty("studioOverlay", true);
    preview->hide();
    auto *cover = new Cover(picture, preview);
    // over the picture rather than under it: the picture keeps the panel's whole height
    auto *onPicture = new ControlsOnPicture(picture, controls);
    dock->setWidget(box);

    QPointer<QDockWidget> panel = dock;
    QPointer<QWidget> shownContent = content;
    QPointer<QWidget> merged = box;
    QPointer<QWidget> theirPage = page;
    QPointer<QWidget> theirControls = controls;
    QPointer<QWidget> theirPreview = preview;
    QPointer<Cover> covering = cover;
    QPointer<ControlsOnPicture> overlaid = onPicture;
    return [panel, shownContent, merged, theirPage, theirControls, theirPreview, covering, overlaid]() {
        if (covering) covering->deleteLater();
        if (overlaid) delete overlaid.data();
        if (theirControls) {
            theirControls->setProperty("studioOverlay", false);
            theirControls->show();
        }
        if (panel && shownContent) panel->setWidget(shownContent);
        auto *pageLayout = theirPage ? qobject_cast<QBoxLayout *>(theirPage->layout()) : nullptr;
        if (pageLayout && theirPreview) {
            theirPreview->setProperty("studioOverlay", false);
            pageLayout->insertWidget(0, theirPreview);
            theirPreview->show();
        }
        if (pageLayout && theirControls) pageLayout->insertWidget(1, theirControls);
        if (merged) merged->deleteLater();
    };
}

/// The overview as the picture alone, its view frame dragged; zoom, turning and mirroring are on the canvas
std::function<void()> overviewPage(QDockWidget *dock, QWidget *content)
{
    QWidget *picture = nullptr;
    Q_FOREACH (QWidget *child, content->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
        if (child->inherits("OverviewWidget")) picture = child;
    }
    if (!picture) return {};
    QPointer<QWidget> page = content;
    QPointer<QWidget> shown = picture;
    const int minimum = picture->minimumHeight();
    auto relayout = [page]() {
        if (!page) return;
        QResizeEvent resize(page->size(), page->size());
        QCoreApplication::sendEvent(page, &resize);
    };
    content->setProperty("studioPictureOnly", true);
    // on the panel's glass rather than on a box of its own
    picture->setAutoFillBackground(false);
    picture->setMinimumHeight(140);
    auto *fit = new FitOnRightClick(picture);
    picture->installEventFilter(fit);
    relayout();
    QPointer<FitOnRightClick> filter = fit;
    const std::function<void()> timelapse = withTimelapse(dock, content, picture);
    return [page, shown, minimum, filter, relayout, timelapse]() {
        if (timelapse) timelapse();
        if (filter) filter->deleteLater();
        if (shown) {
            shown->setAutoFillBackground(true);
            shown->setMinimumHeight(minimum);
        }
        if (page) page->setProperty("studioPictureOnly", false);
        relayout();
    };
}

/// The palette inside the color panel, under its picker
std::function<void()> colorPage(QDockWidget *dock)
{
    QWidget *window = dock->window();
    QDockWidget *palette = window ? window->findChild<QDockWidget *>(QStringLiteral("PaletteDocker")) : nullptr;
    QWidget *swatches = palette ? palette->widget() : nullptr;
    QWidget *slot = dock->findChild<QWidget *>(QStringLiteral("studioPaletteSlot"));
    if (!swatches || !slot || !slot->layout()) return {};
    slot->layout()->addWidget(swatches);
    swatches->show();
    QPointer<QDockWidget> theirs = palette;
    QPointer<QWidget> moved = swatches;
    return [theirs, moved]() {
        if (theirs && moved) theirs->setWidget(moved);
    };
}

/// The overview as the references' first tab (setting StudioOverviewInReferences): its page moves into the
/// references' view; dragging its tab out, or opening the Overview panel, gives it a panel of its own again, and
/// the Overview panel dropped on the references' tabs puts it back
std::function<void()> referencesPage(QDockWidget *dock)
{
    QWidget *window = dock->window();
    QWidget *view = dock->findChild<QWidget *>(QStringLiteral("SkissaReferencesView"));
    QDockWidget *overviewDock = window ? window->findChild<QDockWidget *>(QStringLiteral("OverviewDocker")) : nullptr;
    if (!view || !overviewDock) return {};
    QPointer<QWidget> target = view;
    QPointer<QDockWidget> overview = overviewDock;
    auto held = QSharedPointer<QPointer<QWidget>>::create();
    auto *keeper = new QObject(view);

    // the overview's page back in its own panel
    auto giveBack = [target, overview, held]() {
        QWidget *page = held->data();
        if (!page) return;
        *held = nullptr;
        if (target) target->setProperty("studioOverview", QVariant::fromValue<QWidget *>(nullptr));
        if (overview) {
            QWidget *placeholder = overview->widget();
            overview->setWidget(page);
            page->show();
            if (placeholder && placeholder != page) placeholder->deleteLater();
        }
    };
    auto sync = [target, overview, held, giveBack]() {
        if (!target || !overview) return;
        const bool joined = KisConfig(true).readEntry("StudioOverviewInReferences", true);
        if (!joined) {
            giveBack();
            return;
        }
        if (held->data() || !overview->widget()) return;
        QWidget *page = overview->widget();
        overview->setWidget(new QWidget);
        overview->hide();
        *held = page;
        target->setProperty("studioOverview", QVariant::fromValue<QWidget *>(page));
    };

    // the tab dragged out: the overview's own panel, shown
    auto *out = new QAction(keeper);
    QObject::connect(out, &QAction::triggered, keeper, [window]() {
        KisSettingsRegistry::instance()->setValue(QStringLiteral("StudioOverviewInReferences"), false);
        QAction *toggle = window ? window->findChild<QAction *>(QStringLiteral("studio_panel_OverviewDocker")) : nullptr;
        if (toggle) toggle->trigger();
    });
    view->setProperty("studioOverviewOut", QVariant::fromValue<QObject *>(out));
    // the Overview panel dropped among the tabs: its tab again
    auto *in = new QAction(keeper);
    QObject::connect(in, &QAction::triggered, keeper, []() {
        KisSettingsRegistry::instance()->setValue(QStringLiteral("StudioOverviewInReferences"), true);
    });
    view->setProperty("studioOverviewIn", QVariant::fromValue<QObject *>(in));
    // the Overview panel opened while joined: it leaves the references
    QObject::connect(overviewDock, &QDockWidget::visibilityChanged, keeper, [held](bool visible) {
        if (visible && held->data()) KisSettingsRegistry::instance()->setValue(QStringLiteral("StudioOverviewInReferences"), false);
    });
    QObject::connect(KisSettingsRegistry::instance(), &KisSettingsRegistry::valueChanged, keeper, [sync](const QString &id) {
        if (id == QLatin1String("StudioOverviewInReferences")) sync();
    });
    // after every panel has its page: the overview's (with the time-lapse) is the one moved
    QTimer::singleShot(0, keeper, sync);
    QPointer<QObject> keeping = keeper;
    return [keeping, giveBack]() {
        giveBack();
        if (keeping) delete keeping.data();
    };
}

} // namespace

std::function<void()> KisStudioPanelPages::apply(QDockWidget *dock)
{
    QWidget *content = dock ? dock->widget() : nullptr;
    if (!content) return {};
    const QString id = dock->objectName();
    if (id == QLatin1String("OnionSkinsDocker")) return onionSkinsPage(content);
    if (id == QLatin1String("History")) return KisStudioHistoryPage::apply(dock);
    if (id == QLatin1String("OverviewDocker")) return overviewPage(dock, content);
    if (id == QLatin1String("ReferencesDocker")) return referencesPage(dock);
    if (id == QLatin1String("StudioColor")) return colorPage(dock);
    if (id == QLatin1String("TimelineDocker")) return studioTimeline(dock);
    if (id == QLatin1String("AnimationCurvesDocker")) return animationTitleBar(dock);
    return {};
}
