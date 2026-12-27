/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioToolStrip.h"

#include "KisStudioOptionRows.h"
#include "KisStudioTiles.h"
#include "KisSelectionGestures.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QPushButton>
#include <QComboBox>
#include <QDockWidget>
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>
#include <QTimer>
#include <QBoxLayout>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include "KisStudioBarButtons.h"
#include <QButtonGroup>
#include <QActionGroup>
#include <QStackedWidget>
#include <QLineEdit>
#include <QAbstractSlider>
#include <KisOptionCollectionWidget.h>


#include <KisAngleSelector.h>
#include <kis_color_button.h>
#include <KisModernStyle.h>
#include <KisOptionButtonStrip.h>
#include <KoGroupButton.h>

#include "widgets/kis_selection_options.h"
#include "widgets/kis_cmb_idlist.h"
#include "KisStudioScrubber.h"
#include "KisStudioSelectionAdjust.h"
#include "KisStudioSelectionHandles.h"
#include "widgets/KisStudioGradientStrip.h"

#include <klocalizedstring.h>

#include <QMenu>
#include <QSpinBox>
#include <QDoubleSpinBox>

#include <KisMainWindow.h>
#include <KisPart.h>
#include <KisViewManager.h>
#include <kis_image.h>
#include <KisSentenceCase.h>
#include <kactioncollection.h>
#include <kis_icon_utils.h>
#include <kis_canvas2.h>
#include <kis_coordinates_converter.h>
#include <kis_slider_spin_box.h>
#include <kis_painting_assistants_decoration.h>
#include <ksharedconfig.h>
#include <kis_config.h>
#include <kis_config_notifier.h>
#include "KisSettingsRegistry.h"
#include <kconfiggroup.h>

#include <functional>

#include <KoCanvasResourceProvider.h>
#include <KoStopGradient.h>
#include <memory>
#include <KoSvgTextProperties.h>
#include <KoSvgTextPropertyData.h>
#include <kis_canvas_resource_provider.h>

#include "KisStudioFontPicker.h"
#include "KisStudioPaint.h"
#include "KisStudioSymbols.h"
#include "widgets/KisStudioPopup.h"
#include "KisStudioTools.h"

namespace {

const QString fillToolId = QStringLiteral("KritaFill/KisToolFill");
const QString gradientToolId = QStringLiteral("KritaFill/KisToolGradient");
const QString areaToolId = QStringLiteral("KisToolSelectContiguous");
const QString sameColorToolId = QStringLiteral("KisToolSelectSimilar");

/// A picture drawn on a 20 px grid, \p draw given the painter and the scale
QIcon drawnIcon(const std::function<void(QPainter &, qreal)> &draw)
{
    QIcon icon;
    for (int size : {20, 40}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        draw(painter, size / 20.0);
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

QPen line(const QColor &ink, qreal width)
{
    QPen pen(ink, width);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    return pen;
}

/// Two layers, the front one filled
QIcon layersIcon(const QColor &ink)
{
    return drawnIcon([ink](QPainter &p, qreal s) {
        p.setPen(line(ink, 1.4 * s));
        p.setBrush(Qt::NoBrush);
        p.drawPath(KisModernStyle::squircle(QRectF(6 * s, 3 * s, 10 * s, 10 * s), 2.5 * s));
        p.setBrush(ink);
        p.drawPath(KisModernStyle::squircle(QRectF(3 * s, 6 * s, 10 * s, 10 * s), 2.5 * s));
    });
}

/// A frame of \p ratio (width over height), dashed when free (0)
QIcon aspectIcon(const QColor &ink, qreal ratio)
{
    return drawnIcon([ink, ratio](QPainter &p, qreal s) {
        QPen pen = line(ink, 1.4 * s);
        if (ratio <= 0) pen.setDashPattern({2.0, 1.6});
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        const qreal r = ratio > 0 ? ratio : 1.3;
        const qreal w = r >= 1 ? 16 : 16 * r;
        const qreal h = r >= 1 ? 16 / r : 16;
        p.drawPath(KisModernStyle::squircle(QRectF((10 - w / 2) * s, (10 - h / 2) * s, w * s, h * s), 2 * s));
    });
}

/// A small picture: the whole image
QIcon imageIcon(const QColor &ink)
{
    return drawnIcon([ink](QPainter &p, qreal s) {
        p.setPen(line(ink, 1.4 * s));
        p.setBrush(Qt::NoBrush);
        p.drawPath(KisModernStyle::squircle(QRectF(2.5 * s, 4 * s, 15 * s, 12 * s), 2.5 * s));
        p.drawPolyline(QPolygonF({QPointF(4.5 * s, 14 * s), QPointF(8.5 * s, 9.5 * s), QPointF(11 * s, 12 * s), QPointF(13 * s, 10 * s), QPointF(15.5 * s, 13 * s)}));
    });
}

QIcon checkIcon(const QColor &ink)
{
    return drawnIcon([ink](QPainter &p, qreal s) {
        p.setPen(line(ink, 2 * s));
        p.drawPolyline(QPolygonF({QPointF(4 * s, 10.5 * s), QPointF(8.5 * s, 15 * s), QPointF(16 * s, 5.5 * s)}));
    });
}

/// A shape's fill: none, the foreground color, the background color or a pattern
QIcon fillIcon(const QColor &ink, const QColor &paper, int fill)
{
    return drawnIcon([ink, paper, fill](QPainter &p, qreal s) {
        const QRectF r(3 * s, 3 * s, 14 * s, 14 * s);
        const QPainterPath shape = KisModernStyle::squircle(r, 3.5 * s);
        if (fill == 1) p.fillPath(shape, ink);
        if (fill == 2) p.fillPath(shape, paper);
        if (fill == 3) {
            p.save();
            p.setClipPath(shape);
            for (int y = 0; y < 4; y++) {
                for (int x = 0; x < 4; x++) {
                    if ((x + y) % 2) p.fillRect(QRectF(r.left() + x * 3.5 * s, r.top() + y * 3.5 * s, 3.5 * s, 3.5 * s), ink);
                }
            }
            p.restore();
        }
        QPen pen = line(ink, 1.2 * s);
        if (fill == 0) pen.setDashPattern({2.0, 1.6});
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);
        p.drawPath(shape);
    });
}

/// A shape's outline: none, the brush, or the brush in the background color
QIcon outlineIcon(const QColor &ink, const QColor &paper, int outline)
{
    return drawnIcon([ink, paper, outline](QPainter &p, qreal s) {
        const QPainterPath shape = KisModernStyle::squircle(QRectF(4 * s, 4 * s, 12 * s, 12 * s), 3 * s);
        if (outline == 0) {
            QPen pen = line(ink, 1.2 * s);
            pen.setDashPattern({2.0, 1.6});
            p.setPen(pen);
        } else {
            // a thick line, with a thin ink edge when it is the (paler) background color
            p.setPen(line(ink, 3.2 * s));
            p.drawPath(shape);
            if (outline == 2) p.setPen(line(paper, 1.6 * s));
        }
        p.setBrush(Qt::NoBrush);
        p.drawPath(shape);
    });
}

/// The widget of \p root a KisOptionCollectionWidget keeps under \p id (it names the wrapper, not the widget)
template <typename T>
T *withId(QWidget *root, const QString &id)
{
    Q_FOREACH (T *widget, root->findChildren<T *>()) {
        if (widget->parent() && widget->parent()->property("id").toString() == id) return widget;
    }
    return nullptr;
}

/// The id of the KisOptionCollectionWidget section a widget is in, e.g. "sectionAction"
QString sectionId(QObject *object)
{
    for (; object; object = object->parent()) {
        const QVariant id = object->property("id");
        if (id.isValid() && id.toString().startsWith(QLatin1String("section"))) {
            return id.toString();
        }
    }
    return QString();
}

KisOptionButtonStrip *stripInSection(QWidget *root, const QString &section)
{
    Q_FOREACH (KisOptionButtonStrip *strip, root->findChildren<KisOptionButtonStrip *>()) {
        if (sectionId(strip) == section) {
            return strip;
        }
    }
    return nullptr;
}

QIcon gradientShapeIcon(int shape, const QColor &ink, const QColor &paper)
{
    QIcon icon;
    for (int size : {20, 40}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(0, 0, size, size).adjusted(size * 0.08, size * 0.08, -size * 0.08, -size * 0.08);
        QPainterPath clip;
        clip.addPath(KisModernStyle::squircle(r, size * 0.16));
        painter.setClipPath(clip);
        switch (shape) {
        case 0: { // linear
            QLinearGradient g(r.topLeft(), r.topRight());
            g.setColorAt(0, ink);
            g.setColorAt(1, paper);
            painter.fillRect(r, g);
            break;
        }
        case 1: { // bi-linear
            QLinearGradient g(r.topLeft(), r.topRight());
            g.setColorAt(0, paper);
            g.setColorAt(0.5, ink);
            g.setColorAt(1, paper);
            painter.fillRect(r, g);
            break;
        }
        case 2: { // radial
            QRadialGradient g(r.center(), r.width() * 0.62);
            g.setColorAt(0, ink);
            g.setColorAt(1, paper);
            painter.fillRect(r, g);
            break;
        }
        case 3: { // square
            const int steps = 8;
            for (int i = 0; i < steps; i++) {
                const qreal t = qreal(i) / (steps - 1);
                const qreal inset = r.width() / 2 * t;
                painter.fillRect(r.adjusted(inset, inset, -inset, -inset),
                                 QColor::fromRgbF(paper.redF() + (ink.redF() - paper.redF()) * t,
                                                  paper.greenF() + (ink.greenF() - paper.greenF()) * t,
                                                  paper.blueF() + (ink.blueF() - paper.blueF()) * t));
            }
            break;
        }
        default: { // conical
            QConicalGradient g(r.center(), 90);
            g.setColorAt(0, ink);
            g.setColorAt(1, paper);
            painter.fillRect(r, g);
            break;
        }
        }
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

/// Two opposite arrows
QIcon reverseIcon(const QColor &ink)
{
    QIcon icon;
    for (int size : {20, 40}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const qreal s = size / 20.0;
        QPen pen(ink, 1.5 * s);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        painter.setPen(pen);
        painter.drawLine(QPointF(4 * s, 7 * s), QPointF(16 * s, 7 * s));
        painter.drawPolyline(QPolygonF({QPointF(13 * s, 4 * s), QPointF(16 * s, 7 * s), QPointF(13 * s, 10 * s)}));
        painter.drawLine(QPointF(4 * s, 13 * s), QPointF(16 * s, 13 * s));
        painter.drawPolyline(QPolygonF({QPointF(7 * s, 10 * s), QPointF(4 * s, 13 * s), QPointF(7 * s, 16 * s)}));
        painter.end();
        icon.addPixmap(pixmap);
    }
    return icon;
}

/// The window \p widget is in, whose tools and image it shows (the active window may be another)
KisMainWindow *windowOf(const QWidget *widget)
{
    if (auto *window = qobject_cast<KisMainWindow *>(widget->window())) return window;
    return KisPart::instance()->currentMainwindow();
}

/// Keeps a widget's mirror on the strip away while the widget can't be used
class ShownWhileEnabled : public QObject
{
public:
    ShownWhileEnabled(QWidget *source, QWidget *mirror)
        : QObject(mirror)
        , m_mirror(mirror)
    {
        source->installEventFilter(this);
        mirror->setVisible(source->isEnabled());
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (event->type() == QEvent::EnabledChange) m_mirror->setVisible(static_cast<QWidget *>(watched)->isEnabled());
        return QObject::eventFilter(watched, event);
    }

private:
    QWidget *m_mirror;
};

/// Keeps a part of a tool's options out of sight while the bar does what it did, even when the tool shows it again
class Tucked : public QObject
{
public:
    explicit Tucked(QWidget *widget)
        : QObject(widget)
        , m_widget(widget)
    {
        widget->installEventFilter(this);
        hide(widget);
    }

    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::ShowToParent) {
            QPointer<QWidget> widget = m_widget;
            QTimer::singleShot(0, m_widget, [widget]() {
                if (widget) hide(widget);
            });
        }
        return false;
    }

    /// Hidden for the bar's sake, not the tool's
    static void hide(QWidget *widget)
    {
        widget->setProperty("studioTucking", true);
        widget->hide();
        widget->setProperty("studioTucking", false);
    }

private:
    QWidget *m_widget;
};

/// Keeps a part of a tool's options out of sight while \p when holds; apply() after it may have changed
class TuckedWhile : public QObject
{
public:
    TuckedWhile(QWidget *widget, std::function<bool()> when)
        : QObject(widget)
        , m_widget(widget)
        , m_when(when)
    {
        widget->installEventFilter(this);
        apply();
    }

    void apply()
    {
        if (m_when()) {
            Tucked::hide(m_widget);
        } else {
            m_widget->show();
        }
    }

    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::ShowToParent && m_when()) {
            QPointer<QWidget> widget = m_widget;
            QTimer::singleShot(0, m_widget, [widget]() {
                if (widget) Tucked::hide(widget);
            });
        }
        // what it depends on changed (a switch turned on enables it)
        if (event->type() == QEvent::EnabledChange) {
            QPointer<TuckedWhile> self = this;
            QTimer::singleShot(0, this, [self]() {
                if (self) self->apply();
            });
        }
        return false;
    }

private:
    QWidget *m_widget;
    std::function<bool()> m_when;
};

/// The title the tool options panel shows over \p widget, one of its options
QLabel *headerOf(QWidget *widget)
{
    if (!widget || !widget->parentWidget() || widget->windowTitle().isEmpty()) return nullptr;
    Q_FOREACH (QLabel *label, widget->parentWidget()->findChildren<QLabel *>(QString(), Qt::FindDirectChildrenOnly)) {
        if (label->text() == widget->windowTitle()) return label;
    }
    return nullptr;
}

void tuck(QWidget *widget)
{
    if (!widget || widget->property("studioTucked").toBool()) return;
    widget->setProperty("studioTucked", true);
    new Tucked(widget);
}

/// The label naming \p field in its row: a form's label, a grid's first column, or the label just before it in a row
QLabel *captionOf(QWidget *field)
{
    QWidget *parent = field ? field->parentWidget() : nullptr;
    if (!parent) return nullptr;
    Q_FOREACH (QLayout *layout, parent->findChildren<QLayout *>()) {
        const int at = layout->indexOf(field);
        if (at < 0) continue;
        if (auto *form = qobject_cast<QFormLayout *>(layout)) return qobject_cast<QLabel *>(form->labelForField(field));
        if (auto *grid = qobject_cast<QGridLayout *>(layout)) {
            int row = 0, column = 0, rows = 0, columns = 0;
            grid->getItemPosition(at, &row, &column, &rows, &columns);
            QLayoutItem *first = column > 0 ? grid->itemAtPosition(row, 0) : nullptr;
            return first ? qobject_cast<QLabel *>(first->widget()) : nullptr;
        }
        if (qobject_cast<QBoxLayout *>(layout) && at > 0) return qobject_cast<QLabel *>(layout->itemAt(at - 1)->widget());
    }
    return nullptr;
}

/// Tucks \p field with the label naming it
void tuckRow(QWidget *field)
{
    if (!field) return;
    tuck(field);
    tuck(captionOf(field));
}

/// Tucks \p field: its row of an option collection (KisOptionCollectionWidget), or itself with its label
void tuckOption(QWidget *field)
{
    if (!field) return;
    if (field->parentWidget() && field->parentWidget()->property("id").isValid()) {
        tuck(field->parentWidget());
    } else {
        tuckRow(field);
    }
}

/// Hides \p strip's section header, and the section with it while nothing else in it shows
void tuckSection(KisOptionButtonStrip *strip)
{
    auto *section = strip ? qobject_cast<KisOptionCollectionWidgetWithHeader *>(strip->parentWidget()) : nullptr;
    if (!section || section->property("studioTucked").toBool()) return;
    QWidget *wrapper = section;
    while (wrapper && !qobject_cast<KisOptionCollectionWidget *>(wrapper->parentWidget())) wrapper = wrapper->parentWidget();
    if (!wrapper) return;
    section->setProperty("studioTucked", true);
    auto *collection = qobject_cast<KisOptionCollectionWidget *>(wrapper->parentWidget());
    const QString id = wrapper->property("id").toString();
    // what else it holds goes on without the title, which named the buttons
    tuck(section->findChild<QLabel *>(QString(), Qt::FindDirectChildrenOnly));
    auto update = [section, collection, id]() {
        section->setPrimaryWidgetVisible(false);
        collection->setWidgetVisible(id, section->numberOfVisibleWidgets() > 0);
    };
    update();
    // a fill with a pattern shows its scale and turn there
    Q_FOREACH (KoGroupButton *button, strip->buttons()) {
        QObject::connect(button, &QAbstractButton::toggled, section, update);
    }
}

/// True for a control a person can change
bool isInput(const QWidget *widget)
{
    return qobject_cast<const QAbstractButton *>(widget) || qobject_cast<const QAbstractSpinBox *>(widget)
           || qobject_cast<const QComboBox *>(widget) || qobject_cast<const QAbstractSlider *>(widget)
           || qobject_cast<const QLineEdit *>(widget);
}

/// True while something in \p root can be changed on the tool's card
bool holdsInputs(const QWidget *root)
{
    Q_FOREACH (QWidget *widget, root->findChildren<QWidget *>()) {
        if (isInput(widget) && widget->isVisibleTo(root) && widget->isEnabledTo(root)) return true;
    }
    return false;
}

/// Tucks \p field, a number few need, while it is \p usual: set to something else it stays, so nothing set is hidden
template <typename Spin>
void leaveOut(Spin *field, double usual)
{
    if (field && qAbs(field->value() - usual) < 1e-6) tuckOption(field);
}

/// What \p field's row on the card is called, and the value a right click puts back
void nameRow(QWidget *field, const QString &name, const QVariant &usual = QVariant())
{
    if (!field) return;
    if (!name.isEmpty()) field->setProperty(KisStudioOptionRows::nameProperty, name);
    if (usual.isValid()) field->setProperty(KisStudioOptionRows::defaultProperty, usual);
}

/// The options left of a fill, on the Fill tool and on Enclose and fill
void tidyFill(QWidget *options)
{
    if (KisOptionButtonStrip *reference = stripInSection(options, QStringLiteral("sectionReference"))) {
        reference->setProperty(KisStudioOptionRows::switchProperty, i18nc("fill: areas found on every layer, not this one alone", "All layers"));
        // by color labels, the third, is chosen nowhere in the Studio
        if (reference->buttons().size() > 2 && reference->button(2)->isChecked()) reference->button(1)->click();
    }
    Q_FOREACH (QComboBox *areas, options->findChildren<QComboBox *>()) {
        if (sectionId(areas) == QLatin1String("sectionWhatToFill")) nameRow(areas, i18nc("enclose and fill: which of the areas inside are filled", "Areas"));
    }
    // a drag draws a line or a loop, and a fill stops where the color changes
    tuckSection(stripInSection(options, QStringLiteral("sectionDragFill")));
    KisOptionButtonStrip *stops = stripInSection(options, QStringLiteral("sectionRegionExtent"));
    if (stops && stops->button(0)->isChecked()) tuckSection(stops);
    leaveOut(withId<QSpinBox>(options, QStringLiteral("sliderSpread")), 100);
    leaveOut(withId<QSpinBox>(options, QStringLiteral("sliderSpecks")), 4);
    nameRow(withId<QSpinBox>(options, QStringLiteral("sliderCloseGap")), i18nc("fill: openings in the lines this wide still hold it", "Gap"), 0);
    for (const char *id : {"sliderGrow", "sliderExpand"}) nameRow(withId<QSpinBox>(options, QLatin1String(id)), i18nc("fill: grown past its edge", "Grow"), 0);
    nameRow(withId<QSpinBox>(options, QStringLiteral("sliderFeather")), i18nc("fill: how far its edge fades", "Soft edge"), 0);
    QAbstractButton *darkest = withId<QAbstractButton>(options, QStringLiteral("buttonStopGrowingAtDarkestPixel"));
    if (darkest && !darkest->isChecked()) tuckOption(darkest);
    nameRow(withId<QComboBox>(options, QStringLiteral("comboBoxCustomCompositeOp")), i18nc("a fill's blend mode", "Blend"));
    nameRow(withId<QSpinBox>(options, QStringLiteral("sliderCustomOpacity")), QString(), 100);
}

/// Whether rows can stand for every control \p form offers, so none is lost with it
bool rowsCover(const QWidget *form)
{
    Q_FOREACH (QWidget *widget, form->findChildren<QWidget *>()) {
        if (!isInput(widget) || !widget->isVisibleTo(form)) continue;
        bool covered = false;
        for (const QWidget *w = widget; w && w != form && !covered; w = w->parentWidget()) {
            covered = qobject_cast<const QAbstractSpinBox *>(w) || qobject_cast<const QCheckBox *>(w) || qobject_cast<const QComboBox *>(w)
                      || qobject_cast<const KisOptionButtonStrip *>(w) || qobject_cast<const KisAngleSelector *>(w) || qobject_cast<const KisColorButton *>(w);
        }
        if (!covered) return false;
    }
    return true;
}

/// On a tool's card, titles only tell several sections apart, and lines lie only between two that hold something
void tidySections(const QList<QPointer<QWidget>> &sections)
{
    auto held = [sections]() {
        QList<QWidget *> held;
        Q_FOREACH (const QPointer<QWidget> &section, sections) {
            if (section && !section->isHidden() && holdsInputs(section)) held << section;
        }
        return held;
    };
    QVector<QPointer<TuckedWhile>> tucked;
    Q_FOREACH (const QPointer<QWidget> &section, sections) {
        if (!section) continue;
        if (QLabel *title = headerOf(section)) {
            // the pattern's form has a title of its own
            const bool titled = section->findChild<QWidget *>(QStringLiteral("gbPatternTransform"));
            tucked << new TuckedWhile(title, [held, section, titled]() { return titled || held().size() < 2 || !held().contains(section.data()); });
        }
        // KoToolDocker puts the line right after its section, in a layout inside the card's own
        QFrame *line = nullptr;
        const QList<QGridLayout *> grids = section->parentWidget() ? section->parentWidget()->findChildren<QGridLayout *>() : QList<QGridLayout *>();
        for (QGridLayout *grid : grids) {
            const int at = grid->indexOf(section);
            QLayoutItem *next = at >= 0 ? grid->itemAt(at + 1) : nullptr;
            if (next) line = qobject_cast<QFrame *>(next->widget());
        }
        if (line && line->frameShape() == QFrame::HLine) {
            tucked << new TuckedWhile(line, [held, section]() { return !held().contains(section.data()) || section == held().last(); });
        }
    }
    // filling with a pattern brings a section of its own
    Q_FOREACH (const QPointer<QWidget> &section, sections) {
        QComboBox *fill = section ? section->findChild<QComboBox *>(QStringLiteral("cmbFill")) : nullptr;
        if (!fill) continue;
        QObject::connect(fill, QOverload<int>::of(&QComboBox::currentIndexChanged), section, [tucked]() {
            for (const QPointer<TuckedWhile> &part : tucked) {
                if (part) part->apply();
            }
        }, Qt::QueuedConnection);
    }
}

} // namespace

KisStudioToolStrip::KisStudioToolStrip(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("studioToolStrip"));
    m_layout = new QHBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(tiledSpacing);
    setProperty(tiledProperty, true);
    m_leaving = new QWidget(this);
    m_leaving->hide();
}

void KisStudioToolStrip::clear()
{
    m_more = nullptr;
    m_fill = nullptr;
    m_outline = nullptr;
    m_moreLater.clear();
    for (const QPointer<KisStudioOptionRows> &rows : qAsConst(m_rows)) {
        if (rows) rows->retire();
    }
    m_rows.clear();
    while (QLayoutItem *item = m_layout->takeAt(0)) {
        if (QWidget *widget = item->widget()) {
            // out of sight until it is deleted, which waits for an open menu or dialog: one that is told to show
            // itself meanwhile would lie over the new buttons
            widget->hide();
            widget->setParent(m_leaving);
            widget->deleteLater();
        }
        delete item;
    }
}

namespace {
/// A wider gap between groups on the bar
class StripGap : public QWidget
{
public:
    explicit StripGap(QWidget *parent) : QWidget(parent)
    {
        setFixedWidth(KisModernStyle::space1);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
};
}

void KisStudioToolStrip::addGap()
{
    if (m_layout->count() == 0) return;
    QLayoutItem *last = m_layout->itemAt(m_layout->count() - 1);
    if (last && dynamic_cast<StripGap *>(last->widget())) return;
    m_layout->addWidget(new StripGap(this));
}

QToolButton *KisStudioToolStrip::addButton(const QIcon &icon, const QString &toolTip)
{
    auto *button = new QToolButton(this);
    button->setMinimumSize(tiledSide, tiledSide);
    button->setAutoRaise(true);
    button->setCheckable(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setIconSize(QSize(20, 20));
    button->setIcon(icon);
    button->setToolTip(QString(toolTip).remove(QLatin1Char('&')));
    m_layout->addWidget(button);
    return button;
}

QToolButton *KisStudioToolStrip::mirror(QAbstractButton *source, const QIcon &icon)
{
    if (!source) {
        return nullptr;
    }
    QToolButton *button = addButton(icon.isNull() ? source->icon() : icon, source->toolTip());
    button->setChecked(source->isChecked());
    QPointer<QAbstractButton> target = source;
    connect(button, &QToolButton::clicked, this, [button, target]() {
        if (target) {
            target->click();
            button->setChecked(target->isChecked());
        }
    });
    connect(source, &QAbstractButton::toggled, button, &QToolButton::setChecked);
    return button;
}

void KisStudioToolStrip::addTransformModes(QWidget *options)
{
    // named by what they do: move and bend (Push is a tool of its own); Krita's other modes are found by name
    addGap();
    QList<QPointer<QWidget>> moves;
    const QList<QPair<const char *, QString>> shown = {
        {"freeTransformButton", i18nc("@info:tooltip transform mode", "Move")},
        {"bendButton", i18nc("@info:tooltip transform mode: pins bend the picture", "Bend")},
    };
    for (const auto &mode : shown) {
        if (QToolButton *button = mirror(options->findChild<QAbstractButton *>(QLatin1String(mode.first)))) {
            button->setToolTip(mode.second);
            moves << button;
        }
    }

    // the bar shows the modes, so the options keep only the chosen one's own
    if (QAbstractButton *free = options->findChild<QAbstractButton *>(QStringLiteral("freeTransformButton"))) {
        if (free->parentWidget() != options) tuck(free->parentWidget());
    }
    tuck(options->findChild<QWidget *>(QStringLiteral("lblTransformType")));
    // the handles on the canvas do what the numbers did; the preview is always the accurate one there is
    tuckRow(options->findChild<QWidget *>(QStringLiteral("cmbPreviewMode")));
    for (const char *name : {"topLeftButton", "middleTopButton", "topRightButton", "middleLeftButton", "centerButton", "middleRightButton",
                             "bottomLeftButton", "middleBottomButton", "bottomRightButton", "btnTransformAroundPivotPoint",
                             "freeMoveRadioButton", "freeRotationRadioButton", "freeScaleRadioButton", "freeShearRadioButton",
                             "rotationGroup", "scaleGroup", "moveGroup", "shearGroup", "quickTransformGroup"}) {
        tuck(options->findChild<QWidget *>(QLatin1String(name)));
    }
    // as tall as the mode's own page, not the tallest (Bend's and Push's pages are much taller)
    if (auto *pages = options->findChild<QStackedWidget *>(QStringLiteral("stackedWidget"))) {
        QPointer<QStackedWidget> stack = pages;
        auto fit = [stack]() {
            if (!stack) return;
            for (int i = 0; i < stack->count(); i++) {
                const QSizePolicy::Policy policy = i == stack->currentIndex() ? QSizePolicy::Preferred : QSizePolicy::Ignored;
                stack->widget(i)->setSizePolicy(policy, policy);
            }
            stack->updateGeometry();
        };
        fit();
        connect(pages, &QStackedWidget::currentChanged, pages, fit);
    }
    // flips and quarter turns, behind ⋯
    const QList<QPair<const char *, QString>> quick = {
        {"flipXButton", i18nc("transform: mirror left to right", "Flip horizontally")},
        {"flipYButton", i18nc("transform: mirror top to bottom", "Flip vertically")},
        {"rotateCCWButton", i18nc("transform: a quarter turn", "Turn left")},
        {"rotateCWButton", i18nc("transform: a quarter turn", "Turn right")},
    };
    for (const auto &command : quick) {
        if (QAbstractButton *source = options->findChild<QAbstractButton *>(QLatin1String(command.first))) {
            m_moreLater << MoreEntry{source, command.second, false};
        }
    }

    QList<QPointer<QAbstractButton>> others;
    for (const char *name : {"perspectiveTransformButton", "warpButton", "cageButton", "meshButton"}) {
        if (QAbstractButton *source = options->findChild<QAbstractButton *>(QLatin1String(name))) others << source;
    }
    if (others.isEmpty()) return;

    const QIcon moreIcon = KisIconUtils::loadIcon(QStringLiteral("studio_more"));
    QToolButton *more = addButton(moreIcon, i18nc("@info:tooltip more transform modes", "More"));
    more->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(more);
    for (const QPointer<QAbstractButton> &source : others) {
        QAction *action = menu->addAction(source->icon(), source->toolTip());
        QPointer<QAbstractButton> target = source;
        connect(action, &QAction::triggered, source, [target]() {
            if (target) target->click();
        });
        // Move's and Bend's handles do what these did: listed only while one is the mode (a mask made with it, Find)
        auto listed = [action, target]() { action->setVisible(target && target->isChecked()); };
        connect(menu, &QMenu::aboutToShow, action, listed);
        listed();
    }
    more->setMenu(menu);
    // the transform's other commands go behind it too
    m_more = more;

    // how the picture is resampled: smooth, or crisp pixels for pixel art (a pixel-art layer takes Pixel by itself)
    if (auto *filter = options->findChild<KisCmbIDList *>(QStringLiteral("cmbFilter"))) {
        QPointer<KisCmbIDList> target = filter;
        menu->addSeparator();
        auto *set = new QActionGroup(menu);
        const QList<QPair<QString, QString>> filters = {
            {QStringLiteral("Smooth"), i18nc("transform: resample smoothly", "Smooth")},
            {QStringLiteral("Pixel"), i18nc("transform: resample as crisp pixels, for pixel art", "Pixel")},
        };
        for (const auto &entry : filters) {
            QAction *action = menu->addAction(entry.second);
            action->setCheckable(true);
            set->addAction(action);
            const QString id = entry.first;
            connect(action, &QAction::triggered, filter, [target, id]() {
                if (!target) return;
                target->setCurrent(id);
                Q_EMIT target->activated(target->currentItem());
            });
            connect(menu, &QMenu::aboutToShow, action, [target, action, id]() {
                if (target) action->setChecked(target->currentItem().id() == id);
            });
        }
        tuckRow(filter);
    }

    // while one of them is the mode, ⋯ shows it, lit
    auto showMode = [more, moreIcon, others]() {
        for (const QPointer<QAbstractButton> &source : others) {
            if (source && source->isChecked()) {
                more->setIcon(source->icon());
                more->setChecked(true);
                return;
            }
        }
        more->setIcon(moreIcon);
        more->setChecked(false);
    };
    for (const QPointer<QAbstractButton> &source : others) {
        connect(source, &QAbstractButton::toggled, more, showMode);
    }
    showMode();

    addPushModes(options, menu, moves);
}

void KisStudioToolStrip::addPushModes(QWidget *options, QMenu *menu, const QList<QPointer<QWidget>> &moves)
{
    QPointer<QAbstractButton> push = options->findChild<QAbstractButton *>(QStringLiteral("liquifyButton"));
    QPointer<KisDoubleSliderSpinBox> size = options->findChild<KisDoubleSliderSpinBox *>(QStringLiteral("liquifySizeSlider"));
    QPointer<QAbstractButton> reverse = options->findChild<QAbstractButton *>(QStringLiteral("liquifyReverseDirectionChk"));
    QPointer<QAbstractButton> sizePressure = options->findChild<QAbstractButton *>(QStringLiteral("liquifySizePressureBox"));
    QPointer<QAbstractButton> amountPressure = options->findChild<QAbstractButton *>(QStringLiteral("liquifyAmountPressureBox"));
    if (!push || !size || !reverse) return;

    // while the size is Krita's to change, and not the brush's
    auto taking = QSharedPointer<bool>::create(true);

    // as a brush: pressure sets how hard it pushes, the size stays as set
    auto likeABrush = [sizePressure, amountPressure]() {
        if (sizePressure && sizePressure->isChecked()) sizePressure->setChecked(false);
        if (amountPressure && !amountPressure->isChecked()) amountPressure->setChecked(true);
    };

    // what each does, Krita's mode either way
    struct Mode {
        const char *source;
        bool reversed;
        const char *icon;
        QString name;
    };
    const QList<Mode> modes = {
        {"liquifyMove", false, "studio_push_along", i18nc("@info:tooltip Push mode: shove the picture along the stroke", "Push")},
        {"liquifyScale", false, "studio_push_grow", i18nc("@info:tooltip Push mode: swell the picture out from the brush", "Grow")},
        {"liquifyScale", true, "studio_push_shrink", i18nc("@info:tooltip Push mode: pinch the picture in to the brush", "Shrink")},
        {"liquifyRotate", false, "studio_push_twirl", i18nc("@info:tooltip Push mode: turn the picture under the brush clockwise", "Twirl")},
        {"liquifyRotate", true, "studio_push_twirl_back", i18nc("@info:tooltip Push mode: turn the picture under the brush counterclockwise", "Twirl back")},
    };

    QList<QPointer<QWidget>> own;
    addGap();
    if (m_layout->count() > 0) own << m_layout->itemAt(m_layout->count() - 1)->widget();
    QList<QPair<QPointer<QToolButton>, Mode>> buttons;
    QList<QPointer<QAbstractButton>> sources;
    for (const Mode &mode : modes) {
        QPointer<QAbstractButton> source = options->findChild<QAbstractButton *>(QLatin1String(mode.source));
        if (!source) continue;
        sources << source;
        QToolButton *button = addButton(KisIconUtils::loadIcon(QLatin1String(mode.icon)), mode.name);
        own << button;
        buttons << qMakePair(QPointer<QToolButton>(button), mode);
        const bool reversed = mode.reversed;
        connect(button, &QToolButton::clicked, this, [source, reverse, size, reversed, likeABrush, taking]() {
            if (!source || !reverse || !size) return;
            // one size for every mode, as one brush has
            const qreal kept = size->value();
            *taking = true;
            if (!source->isChecked()) source->click();
            if (reverse->isChecked() != reversed) reverse->setChecked(reversed);
            if (!qFuzzyCompare(size->value(), kept)) size->setValue(kept);
            *taking = false;
            likeABrush();
        });
    }
    // its size by ratios, as a brush's
    auto *scrubber = new KisStudioScrubber(KisStudioScrubber::Kind::Size, i18nc("@info:tooltip Push's brush size", "Size"), this);
    scrubber->setRange(size->minimum(), size->maximum());
    scrubber->setValue(size->value());
    scrubber->setDefaultValue(60);
    connect(scrubber, &KisStudioScrubber::valueCommitted, this, [size](qreal value) {
        if (size) size->setValue(value);
    });
    connect(scrubber, &KisStudioScrubber::valueChanging, this, [size](qreal value) {
        if (size) size->setValue(value);
    });
    connect(size, &KisDoubleSliderSpinBox::valueChanged, scrubber, [scrubber](qreal value) { scrubber->setValue(value); });
    const QPointer<KisMainWindow> window = windowOf(this);
    QPointer<KisStudioToolStrip> strip = this;
    scrubber->setLook([window, size, strip]() {
        KisStudioScrubber::Look look;
        look.color = strip ? strip->palette().color(QPalette::Text) : QColor(Qt::black);
        if (size) look.size = size->value();
        KisViewManager *view = window ? window->viewManager() : nullptr;
        if (KisCanvas2 *canvas = view ? view->canvasBase() : nullptr) {
            const KisCoordinatesConverter *converter = canvas->coordinatesConverter();
            look.zoom = QLineF(converter->imageToWidget(QPointF(0, 0)), converter->imageToWidget(QPointF(1, 0))).length();
        }
        return look;
    });
    m_layout->addWidget(scrubber);
    own << scrubber;

    // the size is the brush's: Push takes it as it is and gives back what it is changed to
    auto takeSize = [window, size, push, taking]() {
        KisViewManager *view = window ? window->viewManager() : nullptr;
        if (view && size && push && push->isChecked()) {
            *taking = true;
            size->setValue(view->canvasResourceProvider()->size());
        }
        *taking = false;
    };
    connect(size, &KisDoubleSliderSpinBox::valueChanged, scrubber, [window, push, taking](qreal value) {
        KisViewManager *view = window ? window->viewManager() : nullptr;
        if (*taking || !view || !push || !push->isChecked()) return;
        *taking = true;
        view->canvasResourceProvider()->setSize(value);
        *taking = false;
    });
    // Krita's own size for the mode comes first: the brush's once that is in
    connect(push, &QAbstractButton::toggled, scrubber, [scrubber, taking, takeSize]() {
        *taking = true;
        QTimer::singleShot(0, scrubber, takeSize);
    });
    QTimer::singleShot(0, scrubber, takeSize);
    if (KisViewManager *view = window ? window->viewManager() : nullptr) {
        connect(view->canvasResourceProvider()->resourceManager(), &KoCanvasResourceProvider::canvasResourceChanged, scrubber,
                [taking, takeSize](int key, const QVariant &) {
                    if (key == KoCanvasResource::Size && !*taking) takeSize();
                });
    }

    // the bar has them all: the options keep the finer ones (amount, spacing, build-up)
    if (QWidget *frame = options->findChild<QWidget *>(QStringLiteral("liquifyOptionsLayout"))) {
        tuck(frame->findChild<QWidget *>(QStringLiteral("label_2")));
        tuck(frame->findChild<QWidget *>(QStringLiteral("lblSize")));
    }
    for (const char *name : {"liquifyMove", "liquifyScale", "liquifyRotate", "liquifyOffset", "liquifyUndo", "liquifyRestoreShape",
                             "liquifySizeSlider", "liquifySizePressureBox", "liquifyAmountPressureBox", "liquifyReverseDirectionChk"}) {
        tuck(options->findChild<QWidget *>(QLatin1String(name)));
    }

    // Restore behind ⋯ while pushing, for a pen without Alt at hand
    QList<QPointer<QAction>> extras;
    if (menu) {
        extras << menu->addSeparator();
        auto *set = new QActionGroup(menu);
        const QList<QPair<const char *, QString>> others = {
            {"liquifyUndo", i18nc("Push mode: brush the picture back to how it was", "Restore")},
        };
        for (const auto &other : others) {
            QPointer<QAbstractButton> source = options->findChild<QAbstractButton *>(QLatin1String(other.first));
            if (!source) continue;
            QAction *action = menu->addAction(other.second);
            action->setCheckable(true);
            set->addAction(action);
            extras << action;
            connect(action, &QAction::triggered, source, [source, reverse, likeABrush]() {
                if (!source) return;
                if (!source->isChecked()) source->click();
                if (reverse && reverse->isEnabled() && reverse->isChecked()) reverse->setChecked(false);
                likeABrush();
            });
            connect(menu, &QMenu::aboutToShow, action, [source, action]() {
                if (source) action->setChecked(source->isChecked());
            });
        }
    }

    // Krita's mode buttons stay one of a set once tucked away from their row
    auto *set = new QButtonGroup(this);
    for (const char *name : {"liquifyMove", "liquifyScale", "liquifyRotate", "liquifyOffset", "liquifyUndo", "liquifyRestoreShape"}) {
        if (auto *source = options->findChild<QAbstractButton *>(QLatin1String(name))) set->addButton(source);
    }

    // the lit mode follows Krita's mode and direction
    auto showMode = [buttons, options = QPointer<QWidget>(options), reverse]() {
        if (!options || !reverse) return;
        for (const auto &entry : buttons) {
            if (!entry.first) continue;
            auto *source = options->findChild<QAbstractButton *>(QLatin1String(entry.second.source));
            entry.first->setChecked(source && source->isChecked() && reverse->isChecked() == entry.second.reversed);
        }
    };
    for (const QPointer<QAbstractButton> &source : sources) {
        if (source) connect(source, &QAbstractButton::toggled, this, showMode);
    }
    connect(reverse, &QAbstractButton::toggled, this, showMode);
    showMode();

    // only while Push is the mode
    auto showOwn = [own, moves, extras, push, likeABrush]() {
        const bool pushing = push && push->isChecked();
        for (const QPointer<QWidget> &widget : moves) {
            if (widget) widget->setVisible(!pushing);
        }
        for (const QPointer<QWidget> &widget : own) {
            if (widget) widget->setVisible(pushing);
        }
        for (const QPointer<QAction> &action : extras) {
            if (action) action->setVisible(pushing);
        }
        if (pushing) likeABrush();
    };
    connect(push, &QAbstractButton::toggled, this, showOwn);
    showOwn();

    // ⋯ stays the bar's last
    if (m_more) {
        m_layout->removeWidget(m_more);
        m_layout->addWidget(m_more);
    }
}

void KisStudioToolStrip::mirrorCombo(QComboBox *combo, const QVector<int> &indexes, const QVector<QIcon> &icons)
{
    if (!combo) {
        return;
    }
    QPointer<QComboBox> target = combo;
    for (int i = 0; i < indexes.size(); i++) {
        const int index = indexes[i];
        if (index >= combo->count()) {
            continue;
        }
        QToolButton *button = addButton(icons.value(i), combo->itemText(index));
        button->setChecked(combo->currentIndex() == index);
        connect(button, &QToolButton::clicked, this, [button, target, index]() {
            if (target) {
                target->setCurrentIndex(index);
                // clicking the checked button unchecks it without changing the index
                button->setChecked(target->currentIndex() == index);
            }
        });
        connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), button, [button, index](int current) {
            button->setChecked(current == index);
        });
    }
}

void KisStudioToolStrip::mirrorComboAsMenu(QComboBox *combo, const QVector<QIcon> &icons, const QString &toolTip)
{
    if (!combo) return;
    QPointer<QComboBox> target = combo;
    QToolButton *button = addButton(icons.value(combo->currentIndex()), QString());
    button->setCheckable(false);
    button->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(button);
    for (int i = 0; i < combo->count() && i < icons.size(); i++) {
        QAction *action = menu->addAction(icons[i], KisSentenceCase::of(combo->itemText(i)));
        // the picture is what the button will show
        action->setIconVisibleInMenu(true);
        connect(action, &QAction::triggered, this, [target, i]() {
            if (target) target->setCurrentIndex(i);
        });
    }
    button->setMenu(menu);
    auto show = [button, icons, toolTip, target](int index) {
        if (!target) return;
        button->setIcon(icons.value(index));
        button->setToolTip(toolTip + QLatin1Char('\n') + KisSentenceCase::of(target->itemText(index)));
    };
    show(combo->currentIndex());
    connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), button, show);
}

void KisStudioToolStrip::mirrorSpin(QSpinBox *spin, int kind, const QString &toolTip, int defaultValue)
{
    if (!spin) return;
    QPointer<QSpinBox> target = spin;
    auto *scrubber = new KisStudioScrubber(KisStudioScrubber::Kind(kind), toolTip, this);
    scrubber->setRange(spin->minimum(), spin->maximum());
    scrubber->setValue(spin->value());
    scrubber->setDefaultValue(defaultValue);
    connect(scrubber, &KisStudioScrubber::valueCommitted, this, [target](qreal value) {
        if (target) target->setValue(qRound(value));
    });
    connect(spin, QOverload<int>::of(&QSpinBox::valueChanged), scrubber, [scrubber](int value) { scrubber->setValue(value); });
    // followed while dragged: a magic wand's selection is made again as it goes
    connect(scrubber, &KisStudioScrubber::valueChanging, this, [target](qreal value) {
        if (target) target->setValue(qRound(value));
    });
    m_layout->addWidget(scrubber);
    // a row of the options of its own
    if (spin->parentWidget() && spin->parentWidget()->property("id").isValid()) tuck(spin->parentWidget());
}

void KisStudioToolStrip::addCropAspects(QWidget *options)
{
    QPointer<QDoubleSpinBox> ratio = options->findChild<QDoubleSpinBox *>(QStringLiteral("doubleRatio"));
    QPointer<QAbstractButton> lock = options->findChild<QAbstractButton *>(QStringLiteral("lockRatioButton"));
    if (!ratio || !lock) return;
    const QColor ink = palette().color(QPalette::ButtonText);
    addGap();
    // 0: free; -1: the image's own
    const QVector<qreal> ratios = {0, 1, 4.0 / 3, 16.0 / 9, -1};
    const QStringList names = {i18nc("@info:tooltip a crop of any shape", "Free"), i18nc("@info:tooltip a crop's shape", "Square"),
                               QStringLiteral("4:3"), QStringLiteral("16:9"), i18nc("@info:tooltip a crop the image's own shape", "As the image")};
    const QPointer<KisMainWindow> own = windowOf(this);
    auto imageRatio = [own]() {
        KisMainWindow *window = own.data();
        KisImageSP image = window && window->viewManager() ? KisImageSP(window->viewManager()->image()) : KisImageSP();
        return image && image->height() > 0 ? qreal(image->width()) / image->height() : 1.0;
    };
    QVector<QPointer<QToolButton>> buttons;
    for (int i = 0; i < ratios.size(); i++) {
        const qreal wanted = ratios[i];
        QToolButton *button = addButton(wanted < 0 ? imageIcon(ink) : aspectIcon(ink, wanted), names[i]);
        buttons << button;
        connect(button, &QToolButton::clicked, this, [ratio, lock, wanted, imageRatio]() {
            if (!ratio || !lock) return;
            if (wanted == 0) {
                lock->setChecked(false);
                return;
            }
            ratio->setValue(wanted < 0 ? imageRatio() : wanted);
            lock->setChecked(true);
        });
    }
    // the one that is so lit: free while unlocked, else the ratio it holds
    auto light = [buttons, ratios, ratio, lock, imageRatio]() {
        if (!ratio || !lock) return;
        bool found = false;
        for (int i = 0; i < buttons.size(); i++) {
            const qreal wanted = ratios[i] < 0 ? imageRatio() : ratios[i];
            const bool on = !found && (ratios[i] == 0 ? !lock->isChecked() : lock->isChecked() && qAbs(ratio->value() - wanted) < 0.01);
            found = found || on;
            if (buttons[i]) buttons[i]->setChecked(on);
        }
    };
    light();
    // gone with the buttons when the strip is made again
    connect(ratio, QOverload<double>::of(&QDoubleSpinBox::valueChanged), buttons.first(), light);
    connect(lock, &QAbstractButton::toggled, buttons.first(), light);
    for (const QPointer<QToolButton> &button : buttons) connect(button, &QToolButton::clicked, button, light);
}

void KisStudioToolStrip::addSelectionAdjust(bool gap)
{
    if (!m_adjust) m_adjust = new KisStudioSelectionAdjust(this);
    if (gap) addGap();
    // the selection there is, changed as the value is dragged; at rest each is named, as it is an amount to apply
    KisStudioScrubber *grow = new KisStudioScrubber(KisStudioScrubber::Kind::Grow, i18nc("@info:tooltip grow the selection", "Grow"), this);
    grow->setAccessibleName(i18nc("the selection's grow scrubber, at rest", "Grow"));
    grow->setRange(-200, 200);
    KisStudioScrubber *soft = new KisStudioScrubber(KisStudioScrubber::Kind::Soft, i18nc("@info:tooltip soften the selection's edge", "Soft edge"), this);
    soft->setAccessibleName(i18nc("the selection's soft edge scrubber, at rest", "Soft"));
    soft->setRange(0, 1000);
    for (KisStudioScrubber *scrubber : {grow, soft}) {
        const bool growing = scrubber == grow;
        connect(scrubber, &KisStudioScrubber::dragStarted, this, [this]() { m_adjust->begin(); });
        connect(scrubber, &KisStudioScrubber::valueChanging, this, [this, growing](qreal value) {
            m_adjust->set(growing ? qRound(value) : 0, growing ? 0 : qRound(value));
        });
        connect(scrubber, &KisStudioScrubber::valueCommitted, this, [this, scrubber, growing](qreal value) {
            // a step, a typed amount: at once; a drag the image ended meanwhile has nothing left to apply
            if (!m_adjust->isActive()) {
                if (m_adjust->takeInterrupted()) {
                    scrubber->setValue(0);
                    return;
                }
                m_adjust->begin();
            }
            m_adjust->set(growing ? qRound(value) : 0, growing ? 0 : qRound(value));
            m_adjust->end();
            scrubber->setValue(0);
        });
        m_layout->addWidget(scrubber);
    }
    KisMainWindow *window = KisPart::instance()->currentMainwindow();
    if (window) KisStudioSelectionHandles::attach(grow, window->viewManager(), m_adjust);
}

void KisStudioToolStrip::addSelectionCommands()
{
    // letting the selection go and turning it inside out, here only while the selection's own bar is off
    KisMainWindow *window = windowOf(this);
    if (!window) return;
    QVector<QWidget *> shown;
    QVector<QPointer<QAction>> usable;
    for (const auto &command : {qMakePair(QStringLiteral("deselect"), QStringLiteral("studio_deselect")),
                                qMakePair(QStringLiteral("invert_selection"), QStringLiteral("studio_select_invert"))}) {
        QAction *action = window->actionCollection()->action(command.first);
        if (!action) continue;
        if (shown.isEmpty() && m_layout->count() > 0) {
            auto *gap = new StripGap(this);
            m_layout->addWidget(gap);
            shown << gap;
        }
        QToolButton *button = addButton(KisIconUtils::loadIcon(command.second), KisSentenceCase::of(QString(action->text()).remove(QLatin1Char('&'))));
        button->setCheckable(false);
        shown << button;
        const QPointer<QAction> target = action;
        connect(button, &QToolButton::clicked, this, [target]() {
            if (target) target->trigger();
        });
        usable << target;
    }
    if (usable.isEmpty()) return;
    // there while there is a selection, unless the selection's own bar has them
    auto place = [shown, usable]() {
        const bool bar = KisConfig(true).selectionActionBar();
        const bool any = std::any_of(usable.cbegin(), usable.cend(), [](const QPointer<QAction> &action) { return action && action->isEnabled(); });
        for (QWidget *widget : shown) widget->setVisible(!bar && any);
    };
    place();
    for (const QPointer<QAction> &action : qAsConst(usable)) connect(action, &QAction::changed, shown.last(), place);
    connect(KisConfigNotifier::instance(), &KisConfigNotifier::configChanged, shown.last(), place);
}

void KisStudioToolStrip::setOptionWidgets(const QList<QPointer<QWidget>> &widgets)
{
    clear();
    m_options = widgets;
    QObject *text = nullptr;
    // full contrast, so the small icons' shapes read at a glance
    const QColor ink = palette().color(QPalette::ButtonText);
    const QColor paper = palette().color(QPalette::Window).darker(170);

    Q_FOREACH (const QPointer<QWidget> &widget, widgets) {
        if (!widget) {
            continue;
        }

        // a switch that can't apply now (snapping the eraser while not snapping) is away, not grey
        Q_FOREACH (QCheckBox *box, widget->findChildren<QCheckBox *>()) {
            // only the ones shown greyed now: one that is enabled, or hidden on purpose, is left as it is
            if (box->property("studioTuckedWhileOff").toBool() || box->isEnabled() || box->isHidden()
                || box->property("studioTucked").toBool()) {
                continue;
            }
            box->setProperty("studioTuckedWhileOff", true);
            QPointer<QCheckBox> watched = box;
            new TuckedWhile(box, [watched]() { return watched && !watched->isEnabled(); });
        }
        // so is a button with nothing to act on yet (Apply and Reset before anything is transformed)
        Q_FOREACH (QPushButton *button, widget->findChildren<QPushButton *>()) {
            if (button->property("studioTuckedWhileOff").toBool() || button->isHidden() || button->property("studioTucked").toBool()) {
                continue;
            }
            button->setProperty("studioTuckedWhileOff", true);
            QPointer<QPushButton> watched = button;
            new TuckedWhile(button, [watched]() { return watched && !watched->isEnabled(); });
        }

        // the names written in values ("Close Gap: Auto")
        auto named = [](const QString &text) {
            const int colon = text.indexOf(QLatin1Char(':'));
            return colon < 0 ? text : KisSentenceCase::of(text.left(colon)) + text.mid(colon);
        };
        Q_FOREACH (QSpinBox *value, widget->findChildren<QSpinBox *>()) {
            value->setPrefix(named(value->prefix()));
            value->setSpecialValueText(named(value->specialValueText()));
        }
        Q_FOREACH (QDoubleSpinBox *value, widget->findChildren<QDoubleSpinBox *>()) value->setPrefix(named(value->prefix()));

        // the help button: a paragraph of text the tool should not need
        tuck(widget->findChild<QWidget *>(QStringLiteral("quickHelpButton")));

        // a rectangle's or ellipse's numbers: its handles on the canvas size it
        Q_FOREACH (QWidget *child, widget->findChildren<QWidget *>()) {
            if (!child->inherits("KisRectangleConstraintWidget")) continue;
            QWidget *section = child;
            while (section->parentWidget() && section->parentWidget() != widget && !section->inherits("KisOptionCollectionWidgetWithHeader")) {
                section = section->parentWidget();
            }
            tuck(section->inherits("KisOptionCollectionWidgetWithHeader") ? section : child);
        }

        // transform modes
        if (widget->findChild<QAbstractButton *>(QStringLiteral("freeTransformButton"))) {
            addTransformModes(widget);
        }

        // selection modes: replace, add, subtract, intersect (Shift and Alt do the same while dragging)
        KisSelectionOptions *selection = qobject_cast<KisSelectionOptions *>(widget.data());
        if (!selection) {
            selection = widget->findChild<KisSelectionOptions *>();
        }
        if (selection) {
            if (KisOptionButtonStrip *actions = stripInSection(selection, QStringLiteral("sectionAction"))) {
                addGap();
                for (int index : {0, 2, 3, 1}) {
                    mirror(actions->button(index));
                }
                tuckSection(actions);
            }
            addSelectionCommands();
            // the freehand line keeps to the picture's edges (in place of the magnetic tool)
            if (KisStudioTools::activeToolId() == QLatin1String("KisToolSelectOutline")) {
                QToolButton *edges = addButton(KisIconUtils::loadIcon(QStringLiteral("tool_magnetic_selection")),
                                               i18nc("@info:tooltip the freehand selection keeps to edges in the picture", "Follow edges"));
                edges->setCheckable(true);
                edges->setChecked(KisSelectionGestures::followsEdges());
                connect(edges, &QToolButton::toggled, edges, [](bool on) { KisSelectionGestures::setFollowsEdges(on); });
                // a tap takes the area under the pen, or that color wherever it is
                const bool everywhere = KisSelectionGestures::takesEverywhere();
                auto everywhereIcon = [](bool on) { return KisIconUtils::loadIcon(on ? QStringLiteral("studio_everywhere_on") : QStringLiteral("studio_everywhere")); };
                QToolButton *reach = addButton(everywhereIcon(everywhere), i18nc("@info:tooltip the area selection takes that color anywhere in the picture", "Everywhere"));
                reach->setCheckable(true);
                reach->setChecked(everywhere);
                connect(reach, &QToolButton::toggled, reach, [reach, everywhereIcon](bool on) {
                    KisSelectionGestures::setTakesEverywhere(on);
                    reach->setIcon(everywhereIcon(on));
                });
            }
            // drawn selections follow the line art, as strokes keep inside it: one switch for both
            const QString tool = KisStudioTools::activeToolId();
            // the area clicked, or that color everywhere: Krita's two tools are one with a switch
            if (tool == areaToolId || tool == sameColorToolId) {
                const bool everywhere = tool == sameColorToolId;
                QToolButton *reach = addButton(KisIconUtils::loadIcon(everywhere ? QStringLiteral("studio_everywhere_on") : QStringLiteral("studio_everywhere")),
                                               i18nc("@info:tooltip the area selection takes that color anywhere in the picture", "Everywhere"));
                reach->setChecked(everywhere);
                connect(reach, &QToolButton::clicked, this, [everywhere, window = QPointer<KisMainWindow>(windowOf(this))]() {
                    if (window) KisStudioTools::switchTo(everywhere ? areaToolId : sameColorToolId, window);
                });
            }
            if (tool == QLatin1String("KisToolSelectOutline") || tool == QLatin1String("KisToolSelectRectangular")
                || tool == QLatin1String("KisToolSelectElliptical")) {
                addInsideLines();
            }
            // the bar's Grow and Soft do what Krita's grow and feather did (kept while set, so nothing set is hidden);
            // the selection actions bar is a setting, not a tool's option
            if (QCheckBox *bar = withId<QCheckBox>(selection, QStringLiteral("sapCheckBox"))) tuck(bar->parentWidget());
            // pixels or vectors, chosen rarely: behind ⋯
            if (KisOptionButtonStrip *modes = stripInSection(selection, QStringLiteral("sectionMode"))) {
                if (modes->isVisibleTo(selection) && modes->buttons().size() == 2) {
                    addMoreSwitch(modes->buttons()[0], i18nc("a selection made of pixels", "Pixel selection"));
                    addMoreSwitch(modes->buttons()[1], i18nc("a selection made of vector shapes", "Vector selection"));
                    tuckSection(modes);
                }
            }
            QWidget *grow = withId<QWidget>(selection, QStringLiteral("containerGrowSelection"));
            QSpinBox *growBy = grow ? grow->findChild<QSpinBox *>() : nullptr;
            if (grow && (!growBy || growBy->value() == 0)) tuck(grow->parentWidget());
            QSpinBox *feather = withId<QSpinBox>(selection, QStringLiteral("sliderFeather"));
            if (feather && feather->value() == 0) tuck(feather->parentWidget());
            // selecting by color: how alike counts as one, changed all the time
            if (QSpinBox *threshold = withId<QSpinBox>(widget, QStringLiteral("sliderThreshold"))) {
                addGap();
                const bool contiguous = withId<QSpinBox>(widget, QStringLiteral("sliderCloseGap"));
                mirrorSpin(threshold, int(KisStudioScrubber::Kind::Threshold),
                           i18nc("@info:tooltip how alike colors are selected as one", "Threshold"), contiguous ? 8 : 20);
            }
            // the values together, the tool's own first
            addSelectionAdjust(!withId<QSpinBox>(widget, QStringLiteral("sliderThreshold")));
        }

        // a curve's own: smoothing and snapping angles are switches behind ⋯, the angle's step shows while snapping
        if (QAbstractButton *smooth = widget->findChild<QAbstractButton *>(QStringLiteral("smooth-curves-widget"))) {
            addMoreSwitch(smooth, i18nc("curve tool: the curve rounds itself through its points", "Smooth curve"));
        }
        if (QAbstractButton *snap = widget->findChild<QAbstractButton *>(QStringLiteral("angle-snap-widget"))) {
            addMoreSwitch(snap, i18nc("curve tool: lines keep to steps of an angle", "Snap angles"));
            if (QWidget *step = widget->findChild<QWidget *>(QStringLiteral("angle-edit-widget"))) {
                QPointer<QWidget> watched = step;
                new TuckedWhile(step, [watched]() { return watched && !watched->isEnabled(); });
            }
        }

        // the magnetic selection: its values without the section's title; Enter and Escape complete and discard
        if (QWidget *path = withId<QWidget>(widget, QStringLiteral("sectionPathOptions"))) {
            tuck(path->findChild<QLabel *>(QString(), Qt::FindDirectChildrenOnly));
            tuckOption(withId<QWidget>(path, QStringLiteral("buttonCompleteSelection")));
            tuckOption(withId<QWidget>(path, QStringLiteral("buttonDiscardSelection")));
            leaveOut(withId<QDoubleSpinBox>(path, QStringLiteral("sliderRadius")), 3);
            leaveOut(withId<QSpinBox>(path, QStringLiteral("sliderAnchorGap")), 20);
            nameRow(withId<QSpinBox>(path, QStringLiteral("sliderSearchRadius")), i18nc("magnetic selection: how far from the pen it looks for an edge", "Reach"), 30);
        }

        // the color sampler: from the whole image or the layer, and how wide a patch it averages
        if (QComboBox *sources = widget->findChild<QComboBox *>(QStringLiteral("cmbSources"))) {
            addGap();
            mirrorCombo(sources, {0, 1}, {imageIcon(ink), layersIcon(ink)});
            tuckRow(sources);
            const QStringList names = {i18nc("@info:tooltip the color sampler takes the color as seen", "Image"),
                                       i18nc("@info:tooltip the color sampler takes the current layer's color", "Layer")};
            for (int i = 0; i < 2; i++) {
                if (QLayoutItem *item = m_layout->itemAt(m_layout->count() - 2 + i)) {
                    if (item->widget()) item->widget()->setToolTip(names[i]);
                }
            }
            if (QSpinBox *radius = widget->findChild<QSpinBox *>(QStringLiteral("radius"))) {
                addGap();
                mirrorSpin(radius, int(KisStudioScrubber::Kind::Size), i18nc("@info:tooltip the color sampler averages a patch this wide", "Sample size"), 1);
                tuckRow(radius);
            }
            // whether a sample sets the paint color, behind ⋯; the channels' numbers are shown by the color panel
            addMoreSwitch(widget->findChild<QAbstractButton *>(QStringLiteral("cbUpdateCurrentColor")));
            tuck(widget->findChild<QWidget *>(QStringLiteral("cbNormaliseValues")));
            tuck(widget->findChild<QWidget *>(QStringLiteral("listViewChannels")));
            nameRow(widget->findChild<QWidget *>(QStringLiteral("blend")), i18nc("color sampler: how much of the color it takes", "Blend"), 100);
            QComboBox *preview = widget->findChild<QComboBox *>(QStringLiteral("cmbPreviewStyle"));
            if (preview && preview->currentIndex() == int(KisConfig(true).colorSamplerPreviewStyle(true))) tuckRow(preview);
            // which palette, once colors go to one
            QPointer<QCheckBox> keeps = widget->findChild<QCheckBox *>(QStringLiteral("cbPalette"));
            QWidget *palettes = widget->findChild<QWidget *>(QStringLiteral("cmbPalette"));
            if (keeps && palettes && !palettes->property("studioTuckedWhileOff").toBool()) {
                palettes->setProperty("studioTuckedWhileOff", true);
                nameRow(palettes, i18nc("color sampler: the palette colors are added to", "Palette"));
                auto *part = new TuckedWhile(palettes, [keeps]() { return keeps && !keeps->isChecked(); });
                connect(keeps, &QCheckBox::toggled, part, [part]() { part->apply(); });
            }
            // they set apart what is on the bar now
            for (const char *line : {"line1", "line2"}) tuck(widget->findChild<QWidget *>(QLatin1String(line)));
        }

        // Move takes what is grabbed (KisStudioAimedLayer): no choice of layers to make
        if (QAbstractButton *current = widget->findChild<QAbstractButton *>(QStringLiteral("radioSelectedLayer"))) {
            if (!current->isChecked()) current->click();
            tuck(widget->findChild<QWidget *>(QStringLiteral("grpSelectionMethod")));
        }

        // the crop: its shape, what it crops, and doing it
        if (widget->findChild<QDoubleSpinBox *>(QStringLiteral("doubleRatio")) && widget->findChild<QAbstractButton *>(QStringLiteral("bnCrop"))) {
            addCropAspects(widget);
            if (QComboBox *type = widget->findChild<QComboBox *>(QStringLiteral("cmbType"))) {
                addGap();
                mirrorCombo(type, {0, 2}, {imageIcon(ink), layersIcon(ink)});
            }
            addGap();
            mirror(widget->findChild<QAbstractButton *>(QStringLiteral("bnCrop")), checkIcon(ink));
            // its handles place it and its shapes hold a ratio; an exact size is typed on the card
            for (const char *name : {"intX", "intY", "doubleRatio", "cmbType"}) tuckRow(widget->findChild<QWidget *>(QLatin1String(name)));
            for (const char *name : {"boolCenter", "boolGrow", "lockWidthButton", "lockHeightButton", "lockRatioButton", "bnCrop"}) {
                tuck(widget->findChild<QWidget *>(QLatin1String(name)));
            }
            // the form lists the height first
            if (QWidget *first = widget->findChild<QWidget *>(QStringLiteral("intWidth"))) first->lower();
            nameRow(widget->findChild<QWidget *>(QStringLiteral("cmbDecor")), i18nc("crop: lines over it to compose by", "Lines"));
        }

        // a shape's fill and outline, each a picture with the rest in its menu
        if (QComboBox *fill = widget->findChild<QComboBox *>(QStringLiteral("cmbFill"))) {
            addGap();
            QVector<QIcon> fills;
            for (int i = 0; i < 4; i++) fills << fillIcon(ink, paper, i);
            mirrorComboAsMenu(fill, fills, i18nc("@info:tooltip a shape's fill", "Fill"));
            // a filled shape is filled with what is painted with
            if (KisViewManager *view = windowOf(this) ? windowOf(this)->viewManager() : nullptr) {
                QPointer<KoCanvasResourceProvider> manager = view->canvasResourceProvider()->resourceManager();
                enum { None, Foreground, Background, FillPattern };
                connect(manager, &KoCanvasResourceProvider::canvasResourceChanged, fill, [fill, manager](int key, const QVariant &) {
                    if (key != KisStudioPaint::resourceKey || !manager || fill->currentIndex() == None) return;
                    const bool pattern = KisStudioPaint::kind(manager) == KisStudioPaint::Pattern;
                    if (pattern) fill->setCurrentIndex(FillPattern);
                    else if (fill->currentIndex() == FillPattern) fill->setCurrentIndex(Foreground);
                });
            }
            tuckRow(fill);
            m_fill = fill;
            const auto tell = [this]() { if (shapeChanged) shapeChanged(); };
            // as long as this bar's own button for it
            QWidget *button = m_layout->itemAt(m_layout->count() - 1)->widget();
            connect(fill, QOverload<int>::of(&QComboBox::currentIndexChanged), button, tell);
            // what is left of them is the pattern's turn and scale: shown, title and all, while it fills with one
            if (widget->findChild<QWidget *>(QStringLiteral("gbPatternTransform"))) {
                QPointer<QComboBox> by = fill;
                auto noPattern = [by]() { return by && by->currentIndex() != 3; };
                // the shape tool keeps Krita's form inside its own panel: only the form goes, never the panel
                QWidget *form = widget.data();
                for (QWidget *w = fill; w && w != widget.data(); w = w->parentWidget()) {
                    if (w->parentWidget() == widget.data() && widget->objectName() == QLatin1String("superellipseOptions")) form = w;
                }
                QVector<TuckedWhile *> tucked;
                for (QWidget *part : {form, form == widget.data() ? static_cast<QWidget *>(headerOf(widget)) : nullptr}) {
                    if (part) tucked << new TuckedWhile(part, noPattern);
                }
                connect(fill, QOverload<int>::of(&QComboBox::currentIndexChanged), widget, [tucked]() {
                    for (TuckedWhile *part : tucked) part->apply();
                });
            }
            if (QComboBox *outline = widget->findChild<QComboBox *>(QStringLiteral("cmbOutline"))) {
                QVector<QIcon> outlines;
                for (int i = 0; i < 3; i++) outlines << outlineIcon(ink, paper, i);
                mirrorComboAsMenu(outline, outlines, i18nc("@info:tooltip a shape's outline", "Outline"));
                tuckRow(outline);
                m_outline = outline;
                connect(outline, QOverload<int>::of(&QComboBox::currentIndexChanged), button, tell);
            }
        }

        if (widget->findChild<QAbstractButton *>(QStringLiteral("bnAddReferenceImage"))) {
            addReferenceImages(widget);
        }

        if (widget->findChild<QWidget *>(QStringLiteral("optionButtonStripToolMode"))) {
            addGutter(widget);
        }

        // the colorize mask: coloring it again on the bar, its switches behind ⋯; its colors and amounts stay in its form
        if (QAbstractButton *update = widget->findChild<QAbstractButton *>(QStringLiteral("btnUpdate"))) {
            if (widget->findChild<QWidget *>(QStringLiteral("colorView"))) {
                addGap();
                QToolButton *again = addButton(KisIconUtils::loadIcon(QStringLiteral("studio_refresh")),
                                               i18nc("@info:tooltip colorize mask: color it again from its strokes", "Update"));
                again->setCheckable(false);
                QPointer<QAbstractButton> target = update;
                connect(again, &QToolButton::clicked, this, [target]() {
                    if (target) target->click();
                });
                tuckOption(update);
                for (const char *name : {"chkAutoUpdates", "chkShowKeyStrokes", "chkShowOutput", "chkLimitToDevice"}) {
                    addMoreSwitch(widget->findChild<QAbstractButton *>(QLatin1String(name)));
                }
                nameRow(widget->findChild<QWidget *>(QStringLiteral("chkUseEdgeDetection")), i18nc("colorize mask: colors keep to edges in the picture", "Follow edges"));
                nameRow(widget->findChild<QWidget *>(QStringLiteral("intEdgeDetectionSize")), i18nc("colorize mask: how wide the edges it follows are", "Edge width"), 4);
                nameRow(widget->findChild<QWidget *>(QStringLiteral("intRadius")), i18nc("colorize mask: openings in the lines this wide are closed", "Gap"), 30);
                QPointer<QWidget> edges = widget->findChild<QWidget *>(QStringLiteral("chkUseEdgeDetection"));
                auto *colors = widget->findChild<QGroupBox *>(QStringLiteral("groupBox"));
                if (edges && colors && !colors->property("studioTuckedWhileOff").toBool()) {
                    // no colors without a mask to have them
                    colors->setProperty("studioTuckedWhileOff", true);
                    colors->setTitle(QString());
                    edges->installEventFilter(new TuckedWhile(colors, [edges]() { return edges && !edges->isEnabled(); }));
                }
            }
        }

        if (QObject *manager = widget->property("studioTextOptions").value<QObject *>()) text = manager;

        // gradient shape and direction
        if (QComboBox *shape = widget->findChild<QComboBox *>(QStringLiteral("shape_combo"))) {
            // a gradient is one of the things Fill fills with
            addGap();
            addFillWith(nullptr);
            addInsideLines();
            addGap();
            QVector<QIcon> icons;
            for (int s = 0; s < 5; s++) icons << gradientShapeIcon(s, ink, paper);
            mirrorCombo(shape, {0, 1, 2, 3, 4}, icons);
            tuckRow(shape);
            if (QCheckBox *reverse = widget->findChild<QCheckBox *>(QStringLiteral("reverse_check"))) {
                addGap();
                mirror(reverse, reverseIcon(ink));
                tuckRow(reverse);
            }
            QComboBox *dither = widget->findChild<QComboBox *>(QStringLiteral("dither"));
            if (dither && dither->currentIndex() == 0) tuckRow(dither);
            leaveOut(widget->findChild<QDoubleSpinBox *>(QStringLiteral("threshold_slider")), 0);
            addGap();
            addGradientStrip();
        }

        if (withId<QWidget>(widget, QStringLiteral("sectionEnclosingMethod"))) addEncloseAndFill(widget);
        if (stripInSection(widget, QStringLiteral("sectionReference")) && withId<QSpinBox>(widget, QStringLiteral("sliderFeather"))
            && withId<QSpinBox>(widget, QStringLiteral("sliderSpread"))) {
            tidyFill(widget);
        }
        if (widget->inherits("KisToolMeasureOptionsWidget")) addMeasure(widget);

        // fill: with what, in the same place as on the gradient's bar, and what gets filled
        for (const QString &section : {QStringLiteral("sectionFillWith"), QStringLiteral("sectionWhatToFill")}) {
            if (KisOptionButtonStrip *strip = stripInSection(widget, section)) {
                addGap();
                if (section == QLatin1String("sectionFillWith") && KisStudioTools::activeToolId() == fillToolId) {
                    addFillWith(strip);
                } else {
                    Q_FOREACH (KoGroupButton *button, strip->buttons()) mirror(button);
                }
                tuckSection(strip);
            }
        }
        // a fill's loop takes the line art's areas, or what was drawn
        if (KisStudioTools::activeToolId() == fillToolId
            && stripInSection(widget, QStringLiteral("sectionWhatToFill"))) {
            addGap();
            addInsideLines();
        }
        // the fill's threshold, the one setting changed all the time
        if (stripInSection(widget, QStringLiteral("sectionWhatToFill"))) {
            if (QSpinBox *threshold = withId<QSpinBox>(widget, QStringLiteral("sliderThreshold"))) {
                addGap();
                mirrorSpin(threshold, int(KisStudioScrubber::Kind::Threshold), i18nc("@info:tooltip how alike colors are filled as one", "Threshold"), 8);
            }
            // switches set now and then, behind ⋯ (enclose and fill puts its own there)
            if (!withId<QWidget>(widget, QStringLiteral("sectionEnclosingMethod"))) {
                for (const char *id : {"checkBoxAntiAlias", "checkBoxSelectionAsBoundary", "checkBoxCustomBlendingOptions"}) {
                    addMoreSwitch(withId<QAbstractButton>(widget, QLatin1String(id)));
                }
                addMoreCommand(withId<QAbstractButton>(widget, QStringLiteral("buttonReset")), i18nc("fill: its options as they first were", "Reset"));
            }
        }
    }

    // the text tool's options are Krita's own panel: its font, the setting changed most, written in itself
    if (KisStudioTools::activeToolId() == QLatin1String("SvgTextTool")) addFontChip();
    // the shape tool also places Krita's symbols (balloons, effects…)
    if (KisStudioTools::activeToolId() == QLatin1String("KritaShape/KisToolSuperellipse")) {
        addGap();
        QToolButton *symbols = addButton(KisIconUtils::loadIcon(QStringLiteral("studio_symbols")), i18nc("@info:tooltip", "Symbols"));
        symbols->setCheckable(false);
        connect(symbols, &QToolButton::clicked, this, [symbols]() { KisStudioSymbols::openPicker(symbols); });
    }
    if (text) addTextCommands(text);
    finishMore();

    m_hasOptions = m_layout->count() > 0;
    updateGeometry();
    if (shapeChanged) shapeChanged();
    // the card may be laid out after the bar
    QTimer::singleShot(0, this, [this, widgets]() {
        if (widgets != m_options) return;
        tidyCard();
        showRows();
    });
}

void KisStudioToolStrip::tidyCard()
{
    tidySections(m_options);
    // KoToolDocker makes its titles and lines anew each time its dock is placed, as opening the card does
    for (const QPointer<QWidget> &section : qAsConst(m_options)) {
        QWidget *parent = section ? section->parentWidget() : nullptr;
        while (parent && !qobject_cast<QDockWidget *>(parent)) parent = parent->parentWidget();
        if (!parent) continue;
        if (m_cardDock != parent) {
            m_cardDock = parent;
            connect(static_cast<QDockWidget *>(parent), &QDockWidget::dockLocationChanged, this, [this]() {
                QTimer::singleShot(0, this, &KisStudioToolStrip::tidyCard);
            });
        }
        break;
    }
}

void KisStudioToolStrip::showRows()
{
    for (const QPointer<QWidget> &section : qAsConst(m_options)) {
        if (!section) continue;
        // the shape tool's own card holds the pattern's form
        QWidget *form = section;
        const bool shape = section->objectName() == QLatin1String("superellipseOptions");
        if (shape) {
            for (form = section->findChild<QComboBox *>(QStringLiteral("cmbFill")); form && form->parentWidget() != section;) form = form->parentWidget();
        }
        if (!form || !KisStudioOptionRows::canShow(form)) continue;
        const bool holdsColors = form->findChild<QWidget *>(QStringLiteral("colorView"));
        if (holdsColors ? form->findChild<QWidget *>(QStringLiteral("studioOptionRows")) != nullptr : !rowsCover(form)) continue;

        auto *rows = new KisStudioOptionRows(form, holdsColors, [](QWidget *field) {
            const QLabel *caption = captionOf(field);
            return caption ? caption->text() : QString();
        }, tuckOption);
        if (holdsColors) {
            // the colors stay, under the rows
            if (auto *box = qobject_cast<QBoxLayout *>(form->layout())) box->insertWidget(0, rows);
            else rows->deleteLater();
            continue;
        }
        m_rows << rows;
        tuck(form);
        if (shape) {
            section->layout()->addWidget(rows);
            continue;
        }
        // in the form's place on the card
        const QList<QGridLayout *> grids = section->parentWidget() ? section->parentWidget()->findChildren<QGridLayout *>() : QList<QGridLayout *>();
        for (QGridLayout *grid : grids) {
            const int at = grid->indexOf(section);
            if (at < 0) continue;
            int row = 0, column = 0, height = 0, width = 0;
            grid->getItemPosition(at, &row, &column, &height, &width);
            grid->addWidget(rows, row, column, height, width);
            break;
        }
    }
}

void KisStudioToolStrip::addMeasure(QWidget *options)
{
    // the length in its unit, a press on it opening the others, and the angle
    const QList<QLabel *> values = options->findChildren<QLabel *>(QString(), Qt::FindDirectChildrenOnly);
    QPointer<QComboBox> units = options->findChild<QComboBox *>();
    if (values.size() < 2 || !units) return;
    addGap();
    QToolButton *length = addButton(QIcon(), values[0]->toolTip());
    length->setToolButtonStyle(Qt::ToolButtonTextOnly);
    length->setCheckable(false);
    length->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(length);
    auto *set = new QActionGroup(menu);
    for (int i = 0; i < units->count(); i++) {
        QAction *action = menu->addAction(KisSentenceCase::of(units->itemText(i)));
        action->setCheckable(true);
        action->setChecked(i == units->currentIndex());
        set->addAction(action);
        connect(action, &QAction::triggered, units, [units, i]() { if (units) units->setCurrentIndex(i); });
    }
    length->setMenu(menu);
    auto *angle = new QLabel(this);
    angle->setToolTip(values[1]->toolTip());
    angle->setContentsMargins(KisModernStyle::space1, 0, KisModernStyle::space1, 0);
    m_layout->addWidget(angle);
    auto show = [length, angle, options = QPointer<QWidget>(options), distance = QPointer<QLabel>(values[0]), turn = QPointer<QLabel>(values[1])]() {
        if (!options || !distance || !turn) return;
        length->setText(distance->text() + QLatin1Char(' ') + options->property("unitSymbol").toString());
        angle->setText(turn->text());
    };
    show();
    // the length and the angle change together: shown once
    auto *later = new QTimer(length);
    later->setSingleShot(true);
    later->setInterval(0);
    connect(options, SIGNAL(sigValuesChanged()), later, SLOT(start()));
    connect(later, &QTimer::timeout, length, show);
    for (QLabel *value : values) tuck(value);
    tuck(units);
}

void KisStudioToolStrip::addFillWith(KisOptionButtonStrip *fills)
{
    // Krita's own kinds, in the order of its buttons
    enum Source { Foreground, Background, FillPattern, Selected };
    // wanted from the gradient's bar: Fill takes it as its bar is built
    static bool wantsSelection = false;
    const QPointer<KisMainWindow> window = windowOf(this);
    KisViewManager *view = window ? window->viewManager() : nullptr;
    const QPointer<KisCanvasResourceProvider> resources = view ? view->canvasResourceProvider() : nullptr;
    if (!resources) return;
    const QPointer<KisOptionButtonStrip> strip = fills;
    const bool canSelect = !fills || fills->buttons().size() > Selected;

    // what is painted with is what it fills with
    auto follow = [strip, window]() {
        if (!strip || !window || (strip->buttons().size() > Selected && strip->buttons()[Selected]->isChecked())) return;
        KisViewManager *view = window->viewManager();
        const KisStudioPaint::Kind kind = view ? KisStudioPaint::kind(view->canvasResourceProvider()->resourceManager()) : KisStudioPaint::Color;
        if (kind == KisStudioPaint::Gradient) {
            KisStudioTools::switchTo(gradientToolId, window);
            return;
        }
        QAbstractButton *source = strip->buttons()[kind == KisStudioPaint::Pattern ? FillPattern : Foreground];
        if (!source->isChecked()) source->click();
    };

    auto *chip = new QToolButton(this);
    chip->setAutoRaise(true);
    chip->setFocusPolicy(Qt::NoFocus);
    chip->setIconSize(QSize(20, 20));
    chip->setToolTip(i18nc("@info:tooltip what a fill fills with: a color, a pattern or a gradient", "Fill with"));
    auto show = [chip, resources, strip]() {
        if (!resources) return;
        KoCanvasResourceProvider *manager = resources->resourceManager();
        // the gradient's own bar fills with the gradient, whatever is painted with
        const KoResourceSP paint = strip ? KisStudioPaint::current(manager) : KoResourceSP(resources->currentGradient());
        const qreal ratio = chip->devicePixelRatioF();
        QPixmap tile(QSize(20, 20) * ratio);
        tile.setDevicePixelRatio(ratio);
        tile.fill(Qt::transparent);
        QPainter painter(&tile);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QPainterPath shape = KisModernStyle::squircle(QRectF(0.5, 0.5, 19, 19), KisModernStyle::cornerRadius);
        if (paint) KisStudioPaint::paint(painter, shape, paint);
        else painter.fillPath(shape, resources->fgColor().toQColor());
        QColor edge = chip->palette().color(QPalette::WindowText);
        edge.setAlphaF(0.25);
        painter.setPen(QPen(edge, 1));
        painter.drawPath(shape);
        painter.end();
        chip->setIcon(QIcon(tile));
    };
    show();
    connect(resources->resourceManager(), &KoCanvasResourceProvider::canvasResourceChanged, chip, [show, follow](int key, const QVariant &) {
        if (key == KisStudioPaint::resourceKey) follow();
        if (key == KisStudioPaint::resourceKey || key == KoCanvasResource::ForegroundColor || key == KoCanvasResource::CurrentPattern
            || key == KoCanvasResource::CurrentGradient) {
            show();
        }
    });
    connect(chip, &QToolButton::clicked, this, [chip, resources, strip, window]() {
        KisStudioPaint::openPicker(chip, resources, [strip, window](KisStudioPaint::Kind kind) {
            if (!window) return;
            // on Fill's bar the change itself is followed
            if (!strip && kind != KisStudioPaint::Gradient) KisStudioTools::switchTo(fillToolId, window);
        });
    });
    m_layout->addWidget(chip);

    if (canSelect) {
        QToolButton *select = addButton(KisIconUtils::loadIcon(QStringLiteral("studio_select")),
                                        i18nc("@info:tooltip fill tool: the area becomes the selection", "As a selection"));
        if (fills) {
            QAbstractButton *source = fills->buttons()[Selected];
            if (wantsSelection) source->click();
            select->setChecked(source->isChecked());
            connect(source, &QAbstractButton::toggled, select, &QToolButton::setChecked);
            connect(select, &QToolButton::clicked, source, [source, strip, follow](bool on) {
                if (on) {
                    source->click();
                } else if (strip) {
                    strip->buttons()[Foreground]->click();
                    follow();
                }
            });
        } else {
            select->setCheckable(false);
            connect(select, &QToolButton::clicked, this, [window]() {
                wantsSelection = true;
                if (window) KisStudioTools::switchTo(fillToolId, window);
            });
        }
    }
    wantsSelection = false;
    // once the bar is whole: it may switch to the gradient's
    if (fills) QTimer::singleShot(0, chip, follow);
}

void KisStudioToolStrip::addInsideLines()
{
    KisMainWindow *window = windowOf(this);
    QAction *inside = window ? window->actionCollection()->action(QStringLiteral("stroke_inside_lines")) : nullptr;
    if (!inside) return;
    QToolButton *lines = addButton(inside->icon(), i18nc("@info:tooltip a selection or a fill follows the line art", "Stay inside the lines"));
    lines->setCheckable(true);
    lines->setChecked(inside->isChecked());
    connect(lines, &QToolButton::toggled, inside, &QAction::setChecked);
    connect(inside, &QAction::toggled, lines, &QToolButton::setChecked);
}

void KisStudioToolStrip::addFontChip()
{
    KisMainWindow *window = windowOf(this);
    KisViewManager *view = window ? window->viewManager() : nullptr;
    KisCanvasResourceProvider *provider = view ? view->canvasResourceProvider() : nullptr;
    if (!provider || !provider->resourceManager()) return;
    QPointer<KisCanvasResourceProvider> source = provider;
    auto family = [source]() -> QString {
        if (!source) return QString();
        const KoSvgTextPropertyData data = source->textPropertyData();
        const QVariant own = data.commonProperties.property(KoSvgTextProperties::FontFamiliesId);
        const QVariant names = own.isValid() ? own : data.inheritedProperties.propertyOrDefault(KoSvgTextProperties::FontFamiliesId);
        return names.toStringList().value(0);
    };

    addGap();
    auto *chip = new QToolButton(this);
    chip->setAutoRaise(true);
    chip->setToolButtonStyle(Qt::ToolButtonTextOnly);
    chip->setFocusPolicy(Qt::NoFocus);
    chip->setToolTip(i18nc("@info:tooltip the text's font", "Font"));
    auto show = [this, chip, family]() {
        const QString name = family();
        QFont face = font();
        if (!name.isEmpty()) face.setFamily(name);
        chip->setFont(face);
        const QString text = name.isEmpty() ? i18nc("the text's font, when none is set", "Font") : name;
        chip->setText(QFontMetrics(face).elidedText(text, Qt::ElideRight, 14 * fontMetrics().averageCharWidth()));
    };
    show();
    connect(provider->resourceManager(), &KoCanvasResourceProvider::canvasResourceChanged, chip, [show](int key, const QVariant &) {
        if (key == KoCanvasResource::SvgTextPropertyData) show();
    });
    connect(chip, &QToolButton::clicked, this, [chip, source, family]() {
        auto *picker = new KisStudioFontPicker(KisStudioFontPicker::textFamilies(), family(), [source](const QString &picked) {
            if (!source) return;
            KoSvgTextPropertyData data = source->textPropertyData();
            data.commonProperties.setProperty(KoSvgTextProperties::FontFamiliesId, QStringList {picked});
            source->setTextPropertyData(data);
        }, chip->window());
        picker->popupBeside(chip, Qt::BottomEdge);
    });
    m_layout->addWidget(chip);

    // the text's size beside its font, dragged like a brush's
    auto sizeOf = [source]() -> qreal {
        if (!source) return 0;
        const KoSvgTextPropertyData data = source->textPropertyData();
        const QVariant own = data.commonProperties.property(KoSvgTextProperties::FontSizeId);
        const QVariant size = own.isValid() ? own : data.inheritedProperties.propertyOrDefault(KoSvgTextProperties::FontSizeId);
        return size.value<KoSvgText::CssLengthPercentage>().value;
    };
    auto *size = new KisStudioScrubber(KisStudioScrubber::Kind::Size, i18nc("@info:tooltip the text's size", "Size"), this);
    size->setRange(1, 1000);
    size->setDefaultValue(12);
    size->setValue(sizeOf());
    connect(provider->resourceManager(), &KoCanvasResourceProvider::canvasResourceChanged, size, [size, sizeOf](int key, const QVariant &) {
        if (key == KoCanvasResource::SvgTextPropertyData) size->setValue(sizeOf());
    });
    auto setSize = [source](qreal value) {
        if (!source || value <= 0) return;
        KoSvgTextPropertyData data = source->textPropertyData();
        KoSvgText::CssLengthPercentage length = data.commonProperties.propertyOrDefault(KoSvgTextProperties::FontSizeId).value<KoSvgText::CssLengthPercentage>();
        length.value = value;
        data.commonProperties.setProperty(KoSvgTextProperties::FontSizeId, QVariant::fromValue(length));
        source->setTextPropertyData(data);
    };
    connect(size, &KisStudioScrubber::valueCommitted, this, setSize);
    connect(size, &KisStudioScrubber::valueChanging, this, setSize);
    m_layout->addWidget(size);

    // where its lines line up: a click goes on to the next of start, middle and end
    auto alignmentOf = [source]() -> int {
        if (!source) return 0;
        const KoSvgTextPropertyData data = source->textPropertyData();
        const QVariant own = data.commonProperties.property(KoSvgTextProperties::TextAnchorId);
        return (own.isValid() ? own : data.inheritedProperties.propertyOrDefault(KoSvgTextProperties::TextAnchorId)).toInt();
    };
    auto *align = new QToolButton(this);
    align->setAutoRaise(true);
    align->setFocusPolicy(Qt::NoFocus);
    align->setIconSize(QSize(18, 18));
    auto showAlignment = [align, alignmentOf]() {
        static const QStringList icons = {QStringLiteral("studio_align_start"), QStringLiteral("studio_align_center"),
                                          QStringLiteral("studio_align_end")};
        const QStringList names = {i18nc("@info:tooltip text lined up at the start of its lines", "Align start"),
                                   i18nc("@info:tooltip text lined up in the middle of its lines", "Align center"),
                                   i18nc("@info:tooltip text lined up at the end of its lines", "Align end")};
        const int at = qBound(0, alignmentOf(), 2);
        align->setIcon(KisIconUtils::loadIcon(icons[at]));
        align->setToolTip(names[at]);
    };
    showAlignment();
    connect(provider->resourceManager(), &KoCanvasResourceProvider::canvasResourceChanged, align, [showAlignment](int key, const QVariant &) {
        if (key == KoCanvasResource::SvgTextPropertyData) showAlignment();
    });
    connect(align, &QToolButton::clicked, this, [source, alignmentOf]() {
        if (!source) return;
        static const KoSvgText::TextAnchor anchors[] = {KoSvgText::AnchorStart, KoSvgText::AnchorMiddle, KoSvgText::AnchorEnd};
        static const KoSvgText::TextAlign aligns[] = {KoSvgText::AlignStart, KoSvgText::AlignCenter, KoSvgText::AlignEnd};
        const int next = (qBound(0, alignmentOf(), 2) + 1) % 3;
        KoSvgTextPropertyData data = source->textPropertyData();
        // lines as typed follow the anchor, wrapped ones the alignment
        data.commonProperties.setProperty(KoSvgTextProperties::TextAnchorId, int(anchors[next]));
        data.commonProperties.setProperty(KoSvgTextProperties::TextAlignAllId, int(aligns[next]));
        source->setTextPropertyData(data);
    });
    m_layout->addWidget(align);
}

void KisStudioToolStrip::addGradientStrip()
{
    KisMainWindow *window = windowOf(this);
    KisViewManager *view = window ? window->viewManager() : nullptr;
    KisCanvasResourceProvider *provider = view ? view->canvasResourceProvider() : nullptr;
    if (!provider) return;
    QPointer<KisCanvasResourceProvider> resources = provider;

    // the gradient it paints, edited in place, as on the color panel
    auto *strip = new KisStudioGradientStrip(this);
    strip->setFixedWidth(160);
    strip->setToolTip(i18nc("@info:tooltip the gradient strip", "Gradient\nClick: add a color\nDrag a stop off: remove it\nDouble-click a stop: current color"));
    auto applying = std::make_shared<bool>(false);
    strip->currentColor = [resources]() { return resources ? resources->fgColor() : KoColor(); };
    strip->changed = [resources, applying](KoStopGradientSP gradient) {
        if (!resources) return;
        *applying = true;
        resources->slotGradientActivated(gradient);
        *applying = false;
    };
    auto show = [strip, resources, applying](KoAbstractGradientSP gradient) {
        if (*applying || !gradient || !resources || !resources->resourceManager()) return;
        strip->setGradient(gradient->cloneAndBakeVariableColors(resources->resourceManager()->canvasResourcesInterface()));
    };
    show(provider->currentGradient());
    connect(provider, &KisCanvasResourceProvider::sigGradientChanged, strip, show);
    m_layout->addWidget(strip);
}

QMenu *KisStudioToolStrip::addMore()
{
    QToolButton *more = addButton(KisIconUtils::loadIcon(QStringLiteral("studio_more")), i18nc("@info:tooltip more of the tool's commands", "More"));
    more->setCheckable(false);
    more->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(more);
    more->setMenu(menu);
    m_more = more;
    return menu;
}

void KisStudioToolStrip::addMoreSwitch(QAbstractButton *source, const QString &text)
{
    if (!source) return;
    m_moreLater << MoreEntry{source, text.isEmpty() ? KisSentenceCase::of(source->text().remove(QLatin1Char('&'))) : text, true};
    tuckOption(source);
}

void KisStudioToolStrip::addMoreCommand(QAbstractButton *source, const QString &text)
{
    if (!source) return;
    m_moreLater << MoreEntry{source, text, false};
    tuckOption(source);
}

void KisStudioToolStrip::finishMore()
{
    if (m_moreLater.isEmpty()) return;
    QMenu *menu = m_more && m_more->menu() ? m_more->menu() : addMore();
    if (!menu->isEmpty()) menu->addSeparator();
    // one of a set of buttons (a mode) is one of a set in the menu too, drawn as such
    QHash<QButtonGroup *, QActionGroup *> sets;
    for (const MoreEntry &entry : qAsConst(m_moreLater)) {
        if (!entry.source) continue;
        QPointer<QAbstractButton> target = entry.source;
        QAction *action = menu->addAction(entry.text);
        if (entry.checkable) {
            action->setCheckable(true);
            if (QButtonGroup *group = target->group()) {
                if (group->exclusive()) {
                    if (!sets.contains(group)) sets.insert(group, new QActionGroup(menu));
                    sets.value(group)->addAction(action);
                }
            }
            action->setChecked(target->isChecked());
            connect(target, &QAbstractButton::toggled, action, &QAction::setChecked);
        }
        connect(action, &QAction::triggered, target, [target, action](bool on) {
            if (!target) return;
            if (!action->isCheckable() || target->isChecked() != on) target->click();
            // one of a set (a mode) stays chosen when clicked again
            if (action->isCheckable()) action->setChecked(target->isChecked());
        });
        // what the tool can't do now isn't there
        connect(menu, &QMenu::aboutToShow, action, [target, action]() {
            if (target) action->setVisible(target->isEnabled());
        });
    }
    m_moreLater.clear();
}

void KisStudioToolStrip::addEncloseAndFill(QWidget *options)
{
    // how it encloses, the tool's first choice: on the bar
    if (KisOptionButtonStrip *methods = stripInSection(options, QStringLiteral("sectionEnclosingMethod"))) {
        addGap();
        Q_FOREACH (KoGroupButton *button, methods->buttons()) mirror(button);
        tuckSection(methods);
    }
    // its threshold, unless the fill's own mirroring has it already
    if (!stripInSection(options, QStringLiteral("sectionWhatToFill"))) {
        if (QSpinBox *threshold = withId<QSpinBox>(options, QStringLiteral("sliderThreshold"))) {
            addGap();
            mirrorSpin(threshold, int(KisStudioScrubber::Kind::Threshold), i18nc("@info:tooltip how alike colors are filled as one", "Threshold"), 8);
        }
    }
    // switches set now and then
    for (const char *id : {"checkBoxRegionSelectionInvert", "checkBoxRegionSelectionIncludeContourRegions", "checkBoxSelectionAsBoundary",
                           "checkBoxAntiAlias", "checkBoxCustomBlendingOptions"}) {
        addMoreSwitch(withId<QAbstractButton>(options, QLatin1String(id)));
    }
    addMoreCommand(withId<QAbstractButton>(options, QStringLiteral("buttonReset")), i18nc("enclose and fill: its options as they first were", "Reset"));
}

bool KisStudioToolStrip::optionsLeft() const
{
    Q_FOREACH (const QPointer<QWidget> &root, m_options) {
        if (root && holdsInputs(root)) return true;
    }
    return false;
}

void KisStudioToolStrip::showMore()
{
    if (m_more) m_more->showMenu();
}

void KisStudioToolStrip::addReferenceImages(QWidget *options)
{
    // adding one is the tool's first use, so it's on the bar; the options keep what changes the chosen ones
    addGap();
    const QList<QPair<const char *, QString>> adds = {
        {"bnAddReferenceImage", i18nc("@info:tooltip add a reference image", "From a file")},
        {"bnPasteReferenceImage", i18nc("@info:tooltip add a reference image", "Paste")},
        {"bnAddReferenceImageFromCurrentLayer", i18nc("@info:tooltip add a reference image", "From the layer")},
        {"bnAddReferenceImageFromVisible", i18nc("@info:tooltip add a reference image", "From the image")},
    };
    for (const auto &add : adds) {
        QAbstractButton *source = options->findChild<QAbstractButton *>(QLatin1String(add.first));
        if (QToolButton *button = mirror(source)) {
            button->setCheckable(false);
            button->setToolTip(add.second);
            new ShownWhileEnabled(source, button);
        }
        tuck(source);
    }
    QMenu *menu = addMore();
    QPointer<QWidget> root = options;
    auto clickOn = [this, menu, root](const QString &text, const char *name) {
        QPointer<QAbstractButton> source = root->findChild<QAbstractButton *>(QLatin1String(name));
        if (!source) return;
        connect(menu->addAction(text), &QAction::triggered, source, [source]() {
            if (source) source->click();
        });
        tuck(source);
    };
    clickOn(i18nc("reference images: open a saved set", "Open…"), "bnLoad");
    clickOn(i18nc("reference images: save them as a set", "Save…"), "bnSave");
    menu->addSeparator();
    clickOn(i18nc("reference images: remove every one", "Delete all"), "bnDelete");
    for (const char *name : {"label", "label1", "referenceImageOptionsLabel"}) {
        tuck(options->findChild<QWidget *>(QLatin1String(name)));
    }
    Q_FOREACH (QFrame *line, options->findChildren<QFrame *>(QStringLiteral("line"))) tuck(line);
}

void KisStudioToolStrip::addGutter(QWidget *options)
{
    // cutting is the tool and Alt joins, so its modes go, and so does its form of gap kinds and units
    if (auto *modes = options->findChild<KisOptionButtonStrip *>(QStringLiteral("optionButtonStripToolMode"))) {
        if (modes->button(0) && !modes->button(0)->isChecked()) modes->button(0)->click();
        tuck(modes);
    }
    tuck(options->findChild<QWidget *>(QStringLiteral("warningLabel")));
    tuck(options->findChild<QWidget *>(QStringLiteral("gapOptionsWidget")));

    // the width of the kind of gap in use
    const QList<QPair<const char *, const char *>> kinds = {
        {"thickGapWidthRadioButton", "thickGapWidth"}, {"thinGapWidthRadioButton", "thinGapWidth"}, {"specialGapWidthRadioButton", "customGapWidth"}};
    QDoubleSpinBox *width = nullptr;
    for (const auto &kind : kinds) {
        QAbstractButton *chosen = options->findChild<QAbstractButton *>(QLatin1String(kind.first));
        if (chosen && chosen->isChecked()) width = options->findChild<QDoubleSpinBox *>(QLatin1String(kind.second));
    }
    if (!width) return;
    addGap();
    QPointer<QDoubleSpinBox> target = width;
    auto *scrubber = new KisStudioScrubber(KisStudioScrubber::Kind::Size, i18nc("@info:tooltip the width of the gaps between comic panels", "Gutter"), this);
    scrubber->setRange(qMax(1.0, width->minimum()), qMin(200.0, width->maximum()));
    scrubber->setValue(width->value());
    auto set = [target](qreal value) {
        if (target) target->setValue(value);
    };
    connect(scrubber, &KisStudioScrubber::valueCommitted, this, set);
    connect(scrubber, &KisStudioScrubber::valueChanging, this, set);
    connect(width, QOverload<double>::of(&QDoubleSpinBox::valueChanged), scrubber, [scrubber](double value) { scrubber->setValue(value); });
    m_layout->addWidget(scrubber);
}

void KisStudioToolStrip::addTextCommands(QObject *manager)
{
    // Krita's text options are a page of their own: the font is on the bar, the rest behind ⋯
    QPointer<QObject> options = manager;
    addGap();
    // the text's properties, opened under their button; lit while open
    if (options->property("showTextPropertyButton").toBool()) {
        QToolButton *button = addButton(KisIconUtils::loadIcon(QStringLiteral("studio_text_properties")),
                                        i18nc("@info:tooltip the text tool's panel of size, spacing and the like", "Text properties"));
        QPointer<QDockWidget> panel = window()->findChild<QDockWidget *>(QStringLiteral("TextProperties"));
        if (panel) {
            panel->setProperty("studioAnchor", QVariant::fromValue<QObject *>(button));
            button->setChecked(panel->isVisible());
            connect(panel, &QDockWidget::visibilityChanged, button, [button](bool visible) { button->setChecked(visible); });
        }
        connect(button, &QToolButton::clicked, this, [options, panel, button]() {
            if (!options) return;
            if (panel) panel->setProperty("studioAnchor", QVariant::fromValue<QObject *>(button));
            // the tool shows or hides the panel on every change of this, whatever it was
            options->setProperty("textPropertiesOpen", !options->property("textPropertiesOpen").toBool());
        });
    }
    QMenu *menu = addMore();
    connect(menu, &QMenu::aboutToShow, this, [menu, options]() {
        menu->clear();
        if (!options) return;
        auto command = [menu](const QString &text, std::function<void()> run) {
            QObject::connect(menu->addAction(text), &QAction::triggered, menu, run);
        };
        auto toggle = [menu, options](const QString &text, const char *property) {
            QAction *action = menu->addAction(text);
            action->setCheckable(true);
            action->setChecked(options->property(property).toBool());
            QObject::connect(action, &QAction::triggered, menu, [options, property](bool on) {
                if (options) options->setProperty(property, on);
            });
        };
        command(i18nc("text tool: pick a character from the font", "Glyphs…"), [options]() {
            if (options) QMetaObject::invokeMethod(options, "emitGlyphPalette");
        });
        command(i18nc("text tool: edit the text's SVG", "Edit SVG…"), [options]() {
            if (options) QMetaObject::invokeMethod(options, "emitOpenTextEditor");
        });
        toggle(i18nc("text tool: drag single letters to place them", "Move letters"), "typeSettingMode");

        // what the chosen text is: lines as typed, wrapped in a width, or placed letter by letter as SVG 1.1 does
        const int type = options->property("textType").toInt();
        if (type < 0) return;
        menu->addSeparator();
        const QList<QPair<int, QString>> types = {{1, i18nc("text tool: a text's kind", "Lines as typed")},
                                                  {2, i18nc("text tool: a text's kind", "Wrapped")},
                                                  {0, i18nc("text tool: a text's kind, as SVG 1.1 writes it", "Placed by letter")}};
        for (const auto &kind : types) {
            QAction *action = menu->addAction(kind.second);
            action->setCheckable(true);
            action->setChecked(type == kind.first);
            const int value = kind.first;
            QObject::connect(action, &QAction::triggered, menu, [options, value]() {
                if (options) options->setProperty("textType", value);
            });
        }
    });
}
