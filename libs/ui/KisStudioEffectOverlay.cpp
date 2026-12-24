/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioEffectOverlay.h"
#include "KisStudioReopen.h"
#include "KisStudioLayout.h"
#include "KisStudioTools.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>

#include <KisFrameRate.h>
#include <KisValueSteps.h>
#include <QAction>
#include <QKeySequence>
#include <QSpinBox>
#include <QTabletEvent>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <climits>
#include <cmath>
#include <functional>

#include <filter/kis_filter.h>
#include <filter/kis_filter_configuration.h>
#include <filter/kis_filter_registry.h>
#include <commands/kis_change_filter_command.h>
#include <commands/kis_image_layer_add_command.h>
#include <kactioncollection.h>
#include <klocalizedstring.h>
#include <kis_filter_mask.h>
#include <kis_node_filter_interface.h>
#include <kis_image.h>
#include <kis_undo_adapter.h>
#include "KisStudioEffectBrush.h"
#include <kis_layer.h>
#include <kis_paint_layer.h>
#include <kis_slider_spin_box.h>
#include <KisGlobalResourcesInterface.h>
#include <KisSentenceCase.h>
#include <kis_config_widget.h>

#include "KisDocument.h"
#include "KisEffectCanvasEditor.h"
#include "KisEffectPanels.h"
#include "KisRetiredEffects.h"
#include "KisMainWindow.h"
#include "KisView.h"
#include "KisStudioGlass.h"
#include "KisStudioMotion.h"
#include "KisStudioEffectsPicker.h"
#include "KisViewManager.h"
#include "canvas/kis_canvas2.h"
#include "opengl/kis_opengl_canvas2.h"
#include "opengl/kis_opengl_image_textures.h"
#include <kis_paint_device.h>
#include "canvas/kis_coordinates_converter.h"
#include "input/KisInputActionGroup.h"
#include "kis_config.h"
#include "KisSettingsRegistry.h"
#include "kis_filter_manager.h"
#include "kis_icon_utils.h"
#include "kis_node_manager.h"
#include "kis_selection.h"
#include "kis_signal_compressor.h"
#include "widgets/kis_filter_selector_widget.h"
#include <KisModernStyle.h>

namespace {

/// An effect's name as the app writes it: "Burn..." is "Burn"
QString effectName(const KisFilter *filter)
{
    QString name = KisSentenceCase::of(filter->name()).trimmed();
    while (name.endsWith(QLatin1Char('.')) || name.endsWith(QChar(0x2026))) name.chop(1);
    return name;
}

const QString editableKey = QStringLiteral("StudioEffectsEditable");

QToolButton *headerButton(QWidget *parent, const QString &toolTip)
{
    auto *button = new QToolButton(parent);
    button->setToolTip(toolTip);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setFixedSize(28, 26);
    return button;
}

QToolButton *iconButton(const QString &icon, const QString &toolTip, QWidget *parent)
{
    QToolButton *button = headerButton(parent, toolTip);
    button->setIcon(KisIconUtils::loadIcon(icon));
    return button;
}

bool isTextInput(QWidget *widget)
{
    if (auto *combo = qobject_cast<QComboBox *>(widget)) return combo->isEditable();
    // a slider box is typed in only while its text is edited (read only until a double click)
    if (qobject_cast<QAbstractSpinBox *>(widget)) {
        const QLineEdit *edit = widget->findChild<QLineEdit *>();
        return edit && !edit->isReadOnly();
    }
    return qobject_cast<QLineEdit *>(widget) || qobject_cast<QTextEdit *>(widget) || qobject_cast<QPlainTextEdit *>(widget);
}

/// A numeric setting of the effect, controlled by dragging on the canvas
struct Knob {
    QPointer<QWidget> widget; ///< a spin box or a slider
    QString label;
    qreal start {0};
    qreal span {1};

    qreal value() const
    {
        if (auto *box = qobject_cast<QDoubleSpinBox *>(widget)) return box->value();
        if (auto *box = qobject_cast<QSpinBox *>(widget)) return box->value();
        if (auto *slider = qobject_cast<QSlider *>(widget)) return slider->value();
        return 0;
    }
    void setValue(qreal value) const
    {
        // Krita's slider spin boxes keep their own state, so call their own (non-virtual) setValue
        if (auto *box = qobject_cast<KisDoubleSliderSpinBox *>(widget)) box->setValue(value);
        else if (auto *box = qobject_cast<KisSliderSpinBox *>(widget)) box->setValue(qRound(value));
        else if (auto *box = qobject_cast<QDoubleSpinBox *>(widget)) box->setValue(value);
        else if (auto *box = qobject_cast<QSpinBox *>(widget)) box->setValue(qRound(value));
        else if (auto *slider = qobject_cast<QSlider *>(widget)) slider->setValue(qRound(value));
    }
    /// Whether it is a size in pixels, which a drag changes by ratios
    bool isSize() const
    {
        if (auto *box = qobject_cast<QDoubleSpinBox *>(widget)) return box->suffix().contains(QLatin1String("px"));
        if (auto *box = qobject_cast<QSpinBox *>(widget)) return box->suffix().contains(QLatin1String("px"));
        return false;
    }
    QString text() const
    {
        if (auto *box = qobject_cast<QDoubleSpinBox *>(widget)) {
            return KisValueSteps::withoutTrailingZeros(QString::number(box->value(), 'f', qMin(box->decimals(), 2))) + box->suffix();
        }
        if (auto *box = qobject_cast<QSpinBox *>(widget)) return QString::number(box->value()) + box->suffix();
        return QString::number(qRound(value()));
    }
};

template<class T>
qreal softSpan(QWidget *widget)
{
    auto *slider = qobject_cast<T *>(widget);
    return slider ? slider->softMaximum() - slider->softMinimum() : 0;
}

/// The usual range of a setting: the soft range of Krita's sliders, else the full range capped at 200
qreal usualSpan(QWidget *widget)
{
    const qreal soft = qMax(softSpan<KisDoubleSliderSpinBox>(widget), softSpan<KisSliderSpinBox>(widget));
    if (soft > 0) return soft;
    qreal span = 100;
    if (auto *box = qobject_cast<QDoubleSpinBox *>(widget)) span = box->maximum() - box->minimum();
    else if (auto *box = qobject_cast<QSpinBox *>(widget)) span = box->maximum() - box->minimum();
    else if (auto *slider = qobject_cast<QSlider *>(widget)) span = slider->maximum() - slider->minimum();
    return qBound<qreal>(1.0, span, 200.0);
}

/// The label beside \p widget in its layout: its form label, the grid cell to its left, or the item before it
QLabel *layoutLabel(QWidget *widget)
{
    QWidget *parent = widget->parentWidget();
    if (!parent || !parent->layout()) return nullptr;
    std::function<QLabel *(QLayout *)> search = [&](QLayout *layout) -> QLabel * {
        if (auto *form = qobject_cast<QFormLayout *>(layout)) {
            if (QWidget *label = form->labelForField(widget)) return qobject_cast<QLabel *>(label);
        }
        const int index = layout->indexOf(widget);
        if (index >= 0) {
            if (auto *grid = qobject_cast<QGridLayout *>(layout)) {
                int row, column, rowSpan, columnSpan;
                grid->getItemPosition(index, &row, &column, &rowSpan, &columnSpan);
                for (int c = column - 1; c >= 0; c--) {
                    QLayoutItem *item = grid->itemAtPosition(row, c);
                    if (item && qobject_cast<QLabel *>(item->widget())) return qobject_cast<QLabel *>(item->widget());
                }
                return nullptr;
            }
            for (int i = index - 1; i >= 0; i--) {
                QLayoutItem *item = layout->itemAt(i);
                if (item && qobject_cast<QLabel *>(item->widget())) return qobject_cast<QLabel *>(item->widget());
            }
            return nullptr;
        }
        for (int i = 0; i < layout->count(); i++) {
            if (QLayout *inner = layout->itemAt(i)->layout()) {
                if (QLabel *label = search(inner)) return label;
                if (inner->indexOf(widget) >= 0) return nullptr;
            }
        }
        return nullptr;
    };
    return search(parent->layout());
}

/// A setting's name: its label's text, without "&" and the trailing ":"
QString labelFor(QWidget *widget, QWidget *root)
{
    QLabel *best = layoutLabel(widget);
    int bestDistance = INT_MAX;
    const QRect at(widget->mapTo(root, QPoint(0, 0)), widget->size());
    Q_FOREACH (QLabel *label, best ? QList<QLabel *>() : root->findChildren<QLabel *>()) {
        if (!label->isVisibleTo(root) || label->text().isEmpty()) continue;
        if (label->buddy() == widget) {
            best = label;
            break;
        }
        // otherwise the nearest label to its left in the same row, or just above it
        const QRect place(label->mapTo(root, QPoint(0, 0)), label->size());
        const bool sameRow = qAbs(place.center().y() - at.center().y()) < 12 && place.right() <= at.left() + 4;
        const bool above = place.bottom() <= at.top() + 2 && at.top() - place.bottom() < 16 && place.left() < at.right();
        if (!sameRow && !above) continue;
        const int distance = sameRow ? at.left() - place.right() : 1000 + at.top() - place.bottom();
        if (distance < bestDistance) {
            bestDistance = distance;
            best = label;
        }
    }
    QString text = best ? best->text() : QString();
    text.remove(QLatin1Char('&'));
    text = text.trimmed();
    if (text.endsWith(QLatin1Char(':'))) text.chop(1);
    return text;
}

/**
 * Decides whether the effect is simple (a few numbers and switches, so the panel opens compact)
 * and, if so, returns the settings a canvas drag controls: its first two numbers, top to bottom.
 */
QVector<Knob> findKnobs(QWidget *root, bool *simple)
{
    QVector<QWidget *> numbers;
    int others = 0;
    int switches = 0;
    Q_FOREACH (QWidget *widget, root->findChildren<QWidget *>()) {
        if (!widget->isVisibleTo(root) || !widget->isEnabled()) continue;
        if (qobject_cast<QAbstractSpinBox *>(widget->parentWidget())) continue;
        if (qobject_cast<QSpinBox *>(widget) || qobject_cast<QDoubleSpinBox *>(widget) || qobject_cast<QSlider *>(widget)) {
            numbers << widget;
        } else if (qobject_cast<QAbstractButton *>(widget)) {
            switches++;
        } else if (qobject_cast<QComboBox *>(widget)) {
            others++;
        } else if (!qobject_cast<QLabel *>(widget) && !qobject_cast<QScrollBar *>(widget) && !qobject_cast<QLineEdit *>(widget)
                   && (widget->focusPolicy() & Qt::ClickFocus) && widget->findChildren<QWidget *>().isEmpty()) {
            // custom editors (curves, gradients, levels) belong in the panel; a drag would set something arbitrary
            others++;
        }
    }
    *simple = !numbers.isEmpty() && numbers.size() <= 3 && others == 0 && switches <= 3;
    if (!*simple) return {};

    std::stable_sort(numbers.begin(), numbers.end(), [root](QWidget *a, QWidget *b) {
        const QPoint pa = a->mapTo(root, QPoint(0, 0));
        const QPoint pb = b->mapTo(root, QPoint(0, 0));
        return pa.y() != pb.y() ? pa.y() < pb.y() : pa.x() < pb.x();
    });
    QVector<Knob> knobs;
    for (int i = 0; i < numbers.size() && knobs.size() < 2; i++) {
        Knob knob;
        knob.widget = numbers[i];
        knob.label = labelFor(numbers[i], root);
        knobs << knob;
    }
    return knobs;
}

/// The most of the canvas's height the panel takes
constexpr qreal mostOfCanvas = 0.8;

/// Makes scroll areas as tall as their contents, up to \p tallest, instead of the size they ask for themselves
void fitScrolls(QWidget *root, int tallest)
{
    Q_FOREACH (QScrollArea *scroll, root->findChildren<QScrollArea *>()) {
        if (!scroll->widget()) continue;
        const int held = scroll->widget()->sizeHint().height();
        const int height = qMin(tallest, held);
        if (scroll->minimumHeight() != height) scroll->setMinimumHeight(height);
        const int most = held > tallest ? QWIDGETSIZE_MAX : height;
        if (scroll->maximumHeight() != most) scroll->setMaximumHeight(most);
    }
}

/// Restyles an effect's settings to match the panel: no margins or spin buttons, quiet sliders, and a tight layout if \p simple
void styleSettings(QWidget *root, bool simple)
{
    // recurse into nested layouts: a widget only knows its top-level one
    std::function<void(QLayout *, bool)> tidy = [&](QLayout *layout, bool margins) {
        if (margins) layout->setContentsMargins(0, 0, 0, 0);
        if (simple) {
            if (auto *grid = qobject_cast<QGridLayout *>(layout)) {
                grid->setHorizontalSpacing(12);
                grid->setVerticalSpacing(2);
            } else if (auto *form = qobject_cast<QFormLayout *>(layout)) {
                form->setHorizontalSpacing(12);
                form->setVerticalSpacing(2);
                form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
            } else if (auto *box = qobject_cast<QBoxLayout *>(layout)) {
                const bool across = box->direction() == QBoxLayout::LeftToRight || box->direction() == QBoxLayout::RightToLeft;
                box->setSpacing(across ? 12 : 2);
            }
        }
        for (int i = 0; i < layout->count(); i++) {
            QLayoutItem *item = layout->itemAt(i);
            if (QLayout *inner = item->layout()) {
                tidy(inner, true);
            } else if (QSpacerItem *spacer = item->spacerItem(); spacer && simple) {
                spacer->changeSize(0, 0, spacer->sizePolicy().horizontalPolicy(), spacer->sizePolicy().verticalPolicy());
            }
        }
        layout->invalidate();
    };
    if (root->layout()) tidy(root->layout(), true);
    Q_FOREACH (QWidget *widget, root->findChildren<QWidget *>()) {
        if (QLayout *layout = widget->layout()) {
            tidy(layout, simple || !qobject_cast<QGroupBox *>(widget));
        }
        if (auto *box = qobject_cast<QAbstractSpinBox *>(widget)) {
            box->setButtonSymbols(QAbstractSpinBox::NoButtons);
        }
        if (qobject_cast<KisSliderSpinBox *>(widget) || qobject_cast<KisDoubleSliderSpinBox *>(widget)) {
            auto *box = static_cast<QAbstractSpinBox *>(widget);
            box->setFrame(false);
            box->setProperty(KisModernStyle::quietFieldProperty, true);
            box->setMinimumHeight(28);
            if (QLabel *label = layoutLabel(widget)) {
                QString text = label->text().trimmed();
                if (text.endsWith(QLatin1Char(':'))) text.chop(1);
                label->setText(KisSentenceCase::of(text));
                label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
            }
        }
        // a name written into the number ("Horizontal Radius:1.00")
        if (auto *spin = qobject_cast<QSpinBox *>(widget); spin && !spin->prefix().isEmpty()) {
            QString prefix = KisSentenceCase::of(spin->prefix());
            if (prefix.endsWith(QLatin1Char(':'))) prefix += QLatin1Char(' ');
            spin->setPrefix(prefix);
        }
        if (auto *spin = qobject_cast<QDoubleSpinBox *>(widget); spin && !spin->prefix().isEmpty()) {
            QString prefix = KisSentenceCase::of(spin->prefix());
            if (prefix.endsWith(QLatin1Char(':'))) prefix += QLatin1Char(' ');
            spin->setPrefix(prefix);
        }
        // fonts of their own from Krita's forms (Color balance's bold italic section names): the panel's, bold kept
        if (widget->font().italic() || widget->font().pointSizeF() != root->font().pointSizeF()) {
            QFont font = root->font();
            font.setBold(widget->font().bold());
            widget->setFont(font);
        }
    }
    root->setAutoFillBackground(false);
    // size hints cached before the effect's widget was inserted are stale
    Q_FOREACH (QWidget *widget, root->findChildren<QWidget *>()) widget->updateGeometry();
    Q_FOREACH (QScrollArea *scroll, root->findChildren<QScrollArea *>()) {
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->viewport()->setAutoFillBackground(false);
        if (scroll->widget()) scroll->widget()->setAutoFillBackground(false);
    }
    root->setMinimumSize(0, 0);
}

/// Shows the values next to the pointer while dragging on the canvas
class ValuePill : public QWidget
{
public:
    explicit ValuePill(QWidget *parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
    }

    void showAt(const QPoint &pos, const QString &text)
    {
        m_text = text;
        const QFontMetrics metrics(boldFont());
        const QSize size(metrics.horizontalAdvance(text) + 22, metrics.height() + 12);
        QPoint place = pos + QPoint(18, -size.height() - 10);
        if (place.x() + size.width() > parentWidget()->width() - 4) place.setX(pos.x() - size.width() - 18);
        if (place.y() < 4) place.setY(pos.y() + 18);
        setGeometry(QRect(place, size));
        show();
        raise();
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor background = palette().color(QPalette::Window);
        background.setAlphaF(0.94);
        painter.setPen(Qt::NoPen);
        painter.setBrush(background);
        painter.drawPath(KisModernStyle::squircle(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), height() / 2.0));
        painter.setFont(boldFont());
        painter.setPen(palette().color(QPalette::WindowText));
        painter.drawText(rect(), Qt::AlignCenter, m_text);
    }

private:
    QFont boldFont() const
    {
        QFont bold = font();
        bold.setBold(true);
        return bold;
    }

    QString m_text;
};

/// An effect's middle on the image, a ring with ticks, and the sample of what it does with its knob: white edged
/// dark, so they show on any picture
class MiddleMark : public QWidget
{
public:
    explicit MiddleMark(QWidget *parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        hide();
    }

    /// The middle and the sample at \p middle and \p path (in its parent); only as large as they need
    void place(const QPointF &middle, const QPolygonF &path)
    {
        qreal left = middle.x(), right = middle.x(), top = middle.y(), bottom = middle.y();
        for (const QPointF &point : path) {
            left = std::min(left, point.x());
            right = std::max(right, point.x());
            top = std::min(top, point.y());
            bottom = std::max(bottom, point.y());
        }
        const QRect area = QRectF(QPointF(left - margin, top - margin), QPointF(right + margin, bottom + margin)).toAlignedRect();
        m_middle = middle - area.topLeft();
        m_path = path.translated(-area.topLeft());
        setGeometry(area);
        setVisible(area.intersects(parentWidget()->rect()));
        update();
    }

    /// Whether \p at (in its parent) is on the knob, and how far from its centre
    bool onKnob(const QPointF &at, QPointF *offset) const
    {
        if (m_path.isEmpty() || !isVisible()) return false;
        const QPointF knob = m_path.last() + pos();
        if (QLineF(at, knob).length() > grip) return false;
        *offset = knob - at;
        return true;
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        auto stroke = [&](qreal width, const QColor &color) {
            painter.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(m_middle, ring, ring);
            for (const QPointF &way : {QPointF(1, 0), QPointF(-1, 0), QPointF(0, 1), QPointF(0, -1)}) {
                painter.drawLine(m_middle + way * (ring + 3), m_middle + way * (ring + 7));
            }
            painter.drawPoint(m_middle);
            if (m_path.size() > 1) painter.drawPolyline(m_path);
        };
        const QColor edge(0, 0, 0, 140);
        stroke(4.5, edge);
        stroke(2, Qt::white);
        if (!m_path.isEmpty()) {
            painter.setPen(QPen(edge, 2.5));
            painter.setBrush(Qt::white);
            painter.drawEllipse(m_path.last(), knob, knob);
        }
    }

private:
    static constexpr qreal ring = 7;
    static constexpr qreal knob = 6;
    static constexpr qreal margin = 16;
    /// How near the knob a press takes it
    static constexpr qreal grip = 14;
    QPointF m_middle;
    QPolygonF m_path;
};

/// The whole canvas fetched again; refetchDataFromImage() would wait for the effect, holding the image's lock
void redrawCanvas(KisCanvas2 *canvas)
{
    KisImageSP image = canvas->image();
    if (!image) return;
    QMetaObject::invokeMethod(canvas, "startUpdateCanvasProjection", Qt::DirectConnection, Q_ARG(QRect, image->bounds()));
}

/**
 * Keeps the picture shown instead of the image (KisOpenGLImageTextures::setShownInstead) until the image has nothing
 * left to do, or the canvas is pressed: a mask made from a preview shows its effect at once, not the layer without
 * it while the mask renders.
 */
class PictureHold : public QObject
{
public:
    static void liftWhenDone(KisCanvas2 *canvas, KisOpenGLCanvas2 *gl, KisImageSP image)
    {
        new PictureHold(canvas, gl, image);
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        const QEvent::Type type = event->type();
        if (type == QEvent::MouseButtonPress || type == QEvent::TabletPress || type == QEvent::TouchBegin) lift();
        return false;
    }

private:
    PictureHold(KisCanvas2 *canvas, KisOpenGLCanvas2 *gl, KisImageSP image)
        : QObject(canvas)
        , m_canvas(canvas)
        , m_gl(gl)
        , m_image(image)
    {
        gl->installEventFilter(this);
        m_timer.setInterval(KisFrameRate::frameMs());
        connect(&m_timer, &QTimer::timeout, this, [this]() {
            KisImageSP held = m_image;
            if (!held || held->isIdle()) lift();
        });
        m_timer.start();
    }

    void lift()
    {
        if (m_lifted) return;
        m_lifted = true;
        m_timer.stop();
        if (m_gl) m_gl->openGLImageTextures()->setShownInstead(nullptr);
        if (m_canvas) redrawCanvas(m_canvas);
        deleteLater();
    }

    QPointer<KisCanvas2> m_canvas;
    QPointer<KisOpenGLCanvas2> m_gl;
    KisImageWSP m_image;
    QTimer m_timer;
    bool m_lifted {false};
};

/// Whether \p key is the undo (-1) or the redo (1) shortcut, as the window has them; 0: neither
int undoStepOf(KisMainWindow *window, const QKeyEvent *key)
{
    const int modifiers = int(key->modifiers()) & ~int(Qt::KeypadModifier);
    const QKeySequence pressed(modifiers | key->key());
    auto bound = [&](const QString &name, QKeySequence::StandardKey standard) {
        QAction *action = window->actionCollection() ? window->actionCollection()->action(name) : nullptr;
        const QList<QKeySequence> keys = action && !action->shortcuts().isEmpty() ? action->shortcuts() : QKeySequence::keyBindings(standard);
        return keys.contains(pressed);
    };
    if (bound(QStringLiteral("edit_undo"), QKeySequence::Undo)) return -1;
    if (bound(QStringLiteral("edit_redo"), QKeySequence::Redo)) return 1;
    return 0;
}

} // namespace

struct KisStudioEffectOverlay::Private
{
    /// The image whose autosave waits for the panel
    QPointer<KisDocument> held;

    Private() : compressor(8, KisSignalCompressor::FIRST_ACTIVE)
    {
        // as in the filter dialog: apply each change once the previous preview is done, waiting at most 200 ms
        compressor.setDelay([this]() {
            KisFilterManager *manager = filterManager();
            return !manager || manager->isIdle();
        }, 4, 200);
    }

    KisMainWindow *mainWindow {nullptr};
    KisFilterSP filter;
    KisNodeSP node;
    QPointer<KisFilterSelectorWidget> selector;
    QScrollArea *scroll {nullptr};
    QLabel *icon {nullptr};
    QLabel *title {nullptr};
    QToolButton *preview {nullptr};
    QToolButton *paint {nullptr};
    QToolButton *editable {nullptr};
    QToolButton *reset {nullptr};
    /// The settings at their defaults, as the panel writes them (it may add to them: curves per channel, a version);
    /// empty while that isn't known, as when the effect opened with its last used settings
    QString defaults;
    KisSignalCompressor compressor;
    /// Allows only zooming and panning, no painting, while the effect is adjusted
    QScopedPointer<KisInputActionGroupsMaskGuard> guard;

    QVector<Knob> knobs;
    /// The effect's settings, when they are edited on the image themselves
    QPointer<QWidget> editorWidget;
    KisEffectCanvasEditor *editor {nullptr};
    /// The editor's drag so far, slowed while Shift was held, and where the pointer was last
    QPointF editMoved;
    QPointF editLast;
    QPointF editStart;
    /// How far the pointer moves before a press is a drag (none where it moves a middle), and whether it has
    qreal editSlop {0};
    bool editPassed {false};
    /// Whether a drag of the first numbers has passed the drag distance
    bool knobsPassed {false};
    bool simple {false};
    QPointer<QWidget> canvasWidget;
    QPointer<ValuePill> pill;
    QPointer<MiddleMark> mark;
    /// Dragging the sample's knob, held this far from where the pointer took it
    bool knobDragging {false};
    QPointF knobOffset;
    QMetaObject::Connection viewChanged;
    bool dragging {false};
    QPointF dragStart;
    bool fine {false};
    /// The second setting follows the first on its own (e.g. a blur's two radii)
    bool secondLinked {false};
    bool cursorSet {false};
    /// How far the panel was moved from its default place, and the move in progress
    QPoint moved;
    bool moving {false};
    QPoint moveGrab;
    int headerBottom {0};
    /// Space is held: the canvas pans, so drags don't change the effect
    bool spaceHeld {false};
    /// A fit waiting for the event loop
    bool fitPending {false};
    /// What lies over the canvas that the panel keeps clear of, found every half second: looking through the whole
    /// window at every change of a value would take most of a drag's time
    QVector<QPointer<QWidget>> over;
    /// When the list was made: panels and groups made later are found at the next look
    QElapsedTimer overAge;
    /// The image as it was when the effect opened, shown while the preview is switched off, and the canvas showing it
    KisPaintDeviceSP before;
    QPointer<KisCanvas2> showingBefore;

    KisViewManager *viewManager() const { return mainWindow->viewManager(); }
    KisFilterManager *filterManager() const { return viewManager() ? viewManager()->filterManager() : nullptr; }
    bool maskPossible() const { return node && filter && !editedWas && !reopened.config && !node->inherits("KisMask") && filter->supportsAdjustmentLayers(); }

    /// The settings the edited filter mask or filter layer had when the panel opened; null when not editing one
    KisFilterConfigurationSP editedWas;
    /// The applied effect opened again; its config null when opening a new one
    KisStudioReopen::Applied reopened;
    /// The layer without the effect
    KisPaintDeviceSP source;
    KisSelectionSP selection;
    void setEdited(KisFilterConfigurationSP config)
    {
        auto *filtered = dynamic_cast<KisNodeFilterInterface *>(node.data());
        if (!filtered || !config) return;
        filtered->setFilter(config->cloneWithResourcesSnapshot());
        node->setDirty();
    }
    /// Whether the document it was opened on is still the one shown
    bool current() const
    {
        KisViewManager *view = viewManager();
        return node && view && view->image() && node->image().data() == view->image().data();
    }

    /// The settings after each change made while the panel is open (a drag is one) and the one shown: Ctrl+Z steps
    /// back through them, Ctrl+Shift+Z forward
    QVector<KisFilterConfigurationSP> steps;
    int step {0};
    /// Changed since the last step; a step being shown, which is no change of the artist's
    bool stepPending {false};
    bool showingStep {false};
    /// Ends a change as a step once the pointer has let go and nothing more came for a moment
    QTimer stepTimer;

    /// A drag on the image, of the panel or of anything in it is going on
    bool holding() const { return QApplication::mouseButtons() != Qt::NoButton || dragging || moving; }
    /// Whether Enter makes a mask rather than changing the layer's pixels
    bool endsAsMask(KisFilterConfigurationSP config) const
    {
        return editable && editable->isChecked() && maskPossible() && config && filter->configurationAllowedForMask(config);
    }

    static void redraw(KisCanvas2 *canvas)
    {
        redrawCanvas(canvas);
    }

    /// Shows the image as it was, or the preview again, without changing either: switching is instant both ways.
    /// False where the canvas can't (a canvas without OpenGL)
    bool showBefore(bool show)
    {
        if (!show) {
            if (showingBefore) {
                if (auto *gl = dynamic_cast<KisOpenGLCanvas2 *>(showingBefore->canvasWidget())) gl->openGLImageTextures()->setShownInstead(nullptr);
                redraw(showingBefore);
            }
            showingBefore = nullptr;
            return true;
        }
        KisCanvas2 *canvas = viewManager() ? viewManager()->canvasBase() : nullptr;
        auto *gl = canvas ? dynamic_cast<KisOpenGLCanvas2 *>(canvas->canvasWidget()) : nullptr;
        if (!gl || !before || !current()) return false;
        // zoomed out with instant preview, the preview is made and shown at a level of detail while the image itself
        // has no effect yet: the canvas made again from the image would show none
        if (filterManager() && filterManager()->previewsSmaller()) return false;
        gl->openGLImageTextures()->setShownInstead(before);
        redraw(canvas);
        showingBefore = canvas;
        return true;
    }

    /// The pointer over the image: the ways a drag changes something, or a crosshair for a middle
    Qt::CursorShape cursorShape() const
    {
        QPointF middle;
        Qt::Orientations axes = knobs.size() > 1 ? Qt::Horizontal | Qt::Vertical : Qt::Horizontal;
        if (editor) axes = editor->canvasAxes();
        return editor && editor->canvasMiddle(&middle) ? Qt::CrossCursor
            : axes == (Qt::Horizontal | Qt::Vertical)  ? Qt::SizeAllCursor
            : axes == Qt::Vertical                     ? Qt::SizeVerCursor
                                                       : Qt::SizeHorCursor;
    }

    void setCursor(bool on)
    {
        if (on == cursorSet) return;
        cursorSet = on;
        if (on) {
            QApplication::setOverrideCursor(cursorShape());
        } else {
            QApplication::restoreOverrideCursor();
        }
    }

    /// The pointer again after a change of the settings, which may change the ways a drag goes (Tilt-shift's middle)
    void refreshCursor()
    {
        if (cursorSet) QApplication::changeOverrideCursor(cursorShape());
    }

    /// The effect's middle drawn where it is on the image now
    void showMiddle()
    {
        if (!mark) return;
        QPointF at;
        KisCanvas2 *canvas = viewManager() ? viewManager()->canvasBase() : nullptr;
        if (!editor || !canvas || !editor->canvasMiddle(&at)) {
            mark->hide();
            return;
        }
        const KisCoordinatesConverter *converter = canvas->coordinatesConverter();
        const qreal perScreen = QLineF(converter->widgetToImage(QPointF(0, 0)), converter->widgetToImage(QPointF(1, 0))).length();
        QPolygonF path;
        if (editor->canvasStreak(perScreen, &path)) {
            for (QPointF &point : path) point = converter->imageToWidget(point);
        }
        mark->place(converter->imageToWidget(at), path);
    }
};

KisStudioEffectOverlay::KisStudioEffectOverlay(KisMainWindow *mainWindow)
    : QWidget(mainWindow->centralWidget())
    , d(new Private)
{
    d->mainWindow = mainWindow;
    setObjectName(QStringLiteral("studioEffectOverlay"));
    setFocusPolicy(Qt::StrongFocus);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(KisModernStyle::space4, KisModernStyle::space2, KisModernStyle::space3, KisModernStyle::space3);
    layout->setSpacing(KisModernStyle::space1);

    auto *header = new QHBoxLayout();
    header->setSpacing(KisModernStyle::hairline);
    d->icon = new QLabel(this);
    // let presses through to the panel, which is moved by its title bar
    d->icon->setAttribute(Qt::WA_TransparentForMouseEvents);
    header->addWidget(d->icon);
    header->addSpacing(4);
    d->title = new QLabel(this);
    QFont titleFont = d->title->font();
    titleFont.setWeight(QFont::DemiBold);
    d->title->setFont(titleFont);
    d->title->setAttribute(Qt::WA_TransparentForMouseEvents);
    header->addWidget(d->title, 1);

    // toggles the preview, like the dialog's Preview checkbox
    d->preview = iconButton(QStringLiteral("visible"), i18nc("@info:tooltip", "Preview"), this);
    d->preview->setCheckable(true);
    d->preview->setChecked(true);
    connect(d->preview, &QToolButton::toggled, this, [this](bool on) {
        d->preview->setIcon(KisIconUtils::loadIcon(on ? QStringLiteral("visible") : QStringLiteral("novisible")));
        KisFilterManager *filterManager = d->filterManager();
        if (!filterManager) return;
        // the preview stays and goes on following changes: only what the canvas shows switches
        if (!on && d->showBefore(true)) return;
        if (on && d->showingBefore) {
            d->showBefore(false);
            return;
        }
        if (on) {
            startApplying();
        } else if (d->editedWas) {
            d->compressor.stop();
            d->setEdited(d->editedWas);
        } else if (filterManager->isStrokeRunning()) {
            d->compressor.stop();
            filterManager->cancelRunningStroke();
        }
    });
    header->addWidget(d->preview);

    // back to the effect's own defaults; shown while the settings differ from them
    d->reset = iconButton(QStringLiteral("studio_reload"), i18nc("@info:tooltip back to the effect's defaults", "Reset"), this);
    connect(d->reset, &QToolButton::clicked, this, [this]() {
        KisConfigWidget *settings = d->selector ? d->selector->findChild<KisConfigWidget *>() : nullptr;
        if (!settings || !d->filter) return;
        settings->setConfiguration(d->filter->defaultConfiguration(KisGlobalResourcesInterface::instance()));
        d->defaults = d->selector->configuration()->toXML();
        d->compressor.start();
        showReset();
        noteChange();
    });
    header->addWidget(d->reset);

    // painted where it goes, with the brush
    d->paint = iconButton(QStringLiteral("studio_paint"), i18nc("@info:tooltip paint the effect where it shows", "Paint it"), this);
    connect(d->paint, &QToolButton::clicked, this, &KisStudioEffectOverlay::paintIn);
    header->addWidget(d->paint);

    d->editable = iconButton(QStringLiteral("filterMask"), i18nc("@info:tooltip", "Keep the effect editable on its own layer"), this);
    d->editable->setCheckable(true);
    connect(d->editable, &QToolButton::clicked, this, [](bool on) { KisSettingsRegistry::instance()->setValue(editableKey, on); });
    // a mask keeps none of the layer's channel locks: on an alpha locked layer the preview is made again to match
    connect(d->editable, &QToolButton::toggled, this, [this]() {
        auto *layer = qobject_cast<KisPaintLayer *>(d->node.data());
        if (isVisible() && layer && !layer->channelLockFlags().isEmpty()) d->compressor.start();
    });
    header->addWidget(d->editable);

    header->addSpacing(6);
    QToolButton *cancel = iconButton(QStringLiteral("studio_cancel"), i18nc("@info:tooltip", "Cancel (Esc)"), this);
    connect(cancel, &QToolButton::clicked, this, &KisStudioEffectOverlay::reject);
    header->addWidget(cancel);
    QToolButton *apply = iconButton(QStringLiteral("studio_done"), i18nc("@info:tooltip", "Apply (Enter)"), this);
    connect(apply, &QToolButton::clicked, this, &KisStudioEffectOverlay::accept);
    header->addWidget(apply);
    layout->addLayout(header);

    d->scroll = new QScrollArea(this);
    d->scroll->setFrameShape(QFrame::NoFrame);
    d->scroll->setWidgetResizable(true);
    d->scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    d->scroll->viewport()->setAutoFillBackground(false);
    layout->addWidget(d->scroll, 1);
    for (QWidget *widget : std::initializer_list<QWidget *>{d->preview, d->reset, d->paint, d->editable, cancel, apply, d->scroll}) {
        KisStudioGlass::setSeeThrough(widget, true);
    }

    connect(&d->compressor, &KisSignalCompressor::timeout, this, &KisStudioEffectOverlay::startApplying);
    parentWidget()->installEventFilter(this);

    d->stepTimer.setSingleShot(true);
    d->stepTimer.setInterval(KisModernStyle::holdInterval());
    connect(&d->stepTimer, &QTimer::timeout, this, [this]() {
        if (d->holding()) d->stepTimer.start();
        else commitStep();
    });

    // the preview belongs to one layer of one document: moving on to another keeps it, as moving on to other work
    // does; only Esc, the cross or Ctrl+Z past its first change drops it
    connect(mainWindow, &KisMainWindow::activeViewChanged, this, [this]() {
        if (isVisible()) accept();
    });
    if (KisViewManager *viewManager = mainWindow->viewManager()) {
        connect(viewManager->nodeManager(), &KisNodeManager::sigNodeActivated, this, [this](KisNodeSP node) {
            if (isVisible() && node != d->node) accept();
        });
        // also when the last document closes, as no other view becomes active then
        connect(viewManager, &KisViewManager::viewChanged, this, [this]() {
            if (isVisible() && !d->current()) accept();
        });
    }
    hide();
}

KisStudioEffectOverlay::~KisStudioEffectOverlay()
{
    // gone while shown, no hide event comes: autosave would stay held
    if (d->held) d->held->setProperty("autosaveHeld", false);
    d->setCursor(false);
}

void KisStudioEffectOverlay::showReset()
{
    KisFilterConfigurationSP current = d->selector ? d->selector->configuration() : KisFilterConfigurationSP();
    d->reset->setVisible(current && (d->defaults.isEmpty() || current->toXML() != d->defaults));
}

bool KisStudioEffectOverlay::open(KisFilterSP filter, KisFilterConfigurationSP overrideDefaultConfig)
{
    KisViewManager *viewManager = d->viewManager();
    KisFilterManager *filterManager = d->filterManager();
    if (!filter || !viewManager || !viewManager->image() || !filterManager || !viewManager->activeNode() || !viewManager->activeNode()->paintDevice()
        || !viewManager->canvasBase()) {
        return false;
    }

    if (isVisible()) {
        reject();
    }

    const QString instead = KisRetiredEffects::replacement(filter->id());
    if (KisFilterSP replacement = instead.isEmpty() ? KisFilterSP() : KisFilterRegistry::instance()->value(instead)) {
        const QVariantMap asked = KisRetiredEffects::replacementSettings(filter->id());
        filter = replacement;
        overrideDefaultConfig = KisFilterManager::lastUsedConfiguration(filter, viewManager->activeNode()->paintDevice());
        if (!asked.isEmpty()) {
            overrideDefaultConfig = overrideDefaultConfig ? overrideDefaultConfig->clone()
                                                          : filter->defaultConfiguration(KisGlobalResourcesInterface::instance());
            for (auto it = asked.constBegin(); it != asked.constEnd(); ++it) overrideDefaultConfig->setProperty(it.key(), it.value());
        }
    }

    return begin(filter, overrideDefaultConfig, viewManager->activeNode(), viewManager->activeNode()->paintDevice(), false);
}

bool KisStudioEffectOverlay::edit(KisNodeSP node)
{
    auto *filtered = dynamic_cast<KisNodeFilterInterface *>(node.data());
    KisFilterConfigurationSP config = filtered ? filtered->filter() : KisFilterConfigurationSP();
    KisFilterSP filter = config ? KisFilterRegistry::instance()->value(config->name()) : KisFilterSP();
    KisViewManager *viewManager = d->viewManager();
    if (!filter || !node->image() || !viewManager || !viewManager->canvasBase() || viewManager->image() != node->image()) {
        return false;
    }
    // a mask works on its layer's pixels, a filter layer on everything under it
    KisPaintDeviceSP source = node->inherits("KisMask") && node->parent() ? node->parent()->paintDevice()
                                                                          : node->image()->projection();
    if (!source) return false;
    return begin(filter, config->cloneWithResourcesSnapshot(), node, source, true);
}

bool KisStudioEffectOverlay::reopen(KisNodeSP node)
{
    // what is open is kept, as on moving to another layer
    if (isVisible()) accept();
    const KisStudioReopen::Applied applied = KisStudioReopen::on(node);
    KisFilterSP filter = applied.config ? KisFilterRegistry::instance()->value(applied.config->name()) : KisFilterSP();
    KisViewManager *viewManager = d->viewManager();
    if (!filter || !viewManager || !viewManager->canvasBase() || viewManager->activeNode() != node || !d->filterManager()) return false;
    d->reopened = applied;
    d->filterManager()->setSource(applied.before);
    return begin(filter, applied.config->clone(), node, applied.before, false);
}

bool KisStudioEffectOverlay::begin(KisFilterSP filter, KisFilterConfigurationSP overrideDefaultConfig, KisNodeSP node,
                                   KisPaintDeviceSP source, bool editing)
{
    KisViewManager *viewManager = d->viewManager();
    if (isVisible()) {
        reject();
    }

    d->filter = filter;
    d->node = node;
    d->editedWas = editing ? overrideDefaultConfig->cloneWithResourcesSnapshot() : KisFilterConfigurationSP();

    auto *selector = new KisFilterSelectorWidget(d->scroll);
    selector->setView(viewManager);
    selector->showFilterGallery(false);
    selector->setPaintDevice(true, source);
    selector->setFilter(filter, overrideDefaultConfig);
    // show only the settings; presets and XML stay in the dialog
    for (const char *name : {"comboBoxPresets", "chkRememberPreset", "pushButtonEditPresets", "btnXML", "filtersSelector"}) {
        if (QWidget *widget = selector->findChild<QWidget *>(QLatin1String(name))) {
            widget->hide();
        }
    }
    connect(selector, &KisFilterSelectorWidget::configurationChanged, &d->compressor, &KisSignalCompressor::start);
    connect(selector, &KisFilterSelectorWidget::configurationChanged, this, &KisStudioEffectOverlay::showReset);
    connect(selector, &KisFilterSelectorWidget::configurationChanged, this, [this]() {
        d->showMiddle();
        d->refreshCursor();
    });
    connect(selector, &KisFilterSelectorWidget::configurationChanged, this, &KisStudioEffectOverlay::noteChange);
    connect(selector, &KisFilterSelectorWidget::sigSizeChanged, this, &KisStudioEffectOverlay::reposition);
    d->scroll->setWidget(selector);
    d->selector = selector;
    selector->adjustSize();

    d->title->setText(effectName(filter.data()));
    d->icon->setPixmap(KisIconUtils::loadIcon(QStringLiteral("studio_effects")).pixmap(18, 18));
    {
        // read each time, as Settings may have changed it
        QSignalBlocker blocker(d->editable);
        d->editable->setChecked(KisConfig(true).readEntry<bool>(editableKey, false));
    }
    d->editable->setVisible(d->maskPossible());
    d->paint->setVisible(d->maskPossible());
    // opened at its defaults: what the panel makes of them is what the reset compares with
    KisFilterConfigurationSP defaults = filter->defaultConfiguration(KisGlobalResourcesInterface::instance());
    const bool atDefaults = !overrideDefaultConfig || overrideDefaultConfig->toXML() == defaults->toXML();
    d->defaults = atDefaults && selector->configuration() ? selector->configuration()->toXML() : QString();
    showReset();
    {
        QSignalBlocker blocker(d->preview);
        d->preview->setChecked(true);
        d->preview->setIcon(KisIconUtils::loadIcon(QStringLiteral("visible")));
    }

    d->knobs = findKnobs(selector, &d->simple);
    KisConfigWidget *settings = selector->findChild<KisConfigWidget *>();
    d->editor = qobject_cast<KisEffectCanvasEditor *>(settings);
    d->editorWidget = d->editor ? settings : nullptr;
    styleSettings(selector, d->simple);
    fitScrolls(selector, settingsRoom());
    selector->adjustSize();
    // a scroll area absorbs its contents' size changes, so watch the contents too
    selector->installEventFilter(this);
    Q_FOREACH (QScrollArea *scroll, selector->findChildren<QScrollArea *>()) {
        if (scroll->widget()) scroll->widget()->installEventFilter(this);
    }
    reposition();

    if (!d->knobs.isEmpty() || d->editor) {
        d->canvasWidget = viewManager->canvasBase()->canvasWidget();
        if (d->canvasWidget) {
            d->canvasWidget->installEventFilter(this);
            // for every editor: one without a middle may get one as its settings change (Lens blur's Tilt-shift)
            if (d->editor) {
                d->mark = new MiddleMark(d->canvasWidget);
                d->viewChanged = connect(viewManager->canvasBase(), &KisCanvas2::sigCanvasStateChanged, this, [this]() { d->showMiddle(); });
                d->showMiddle();
            }
            d->pill = new ValuePill(d->canvasWidget);
            if (d->canvasWidget->rect().contains(d->canvasWidget->mapFromGlobal(QCursor::pos()))) {
                d->setCursor(true);
            }
        }
    }

    // catch Enter and Esc wherever the focus is (a canvas drag moves it there), and Space for panning
    qApp->installEventFilter(this);
    d->guard.reset(new KisInputActionGroupsMaskGuard(viewManager->canvasBase()->inputActionGroupsMaskInterface(),
                                                     ViewTransformActionGroup));
    KisStudioMotion::showFaded(this);
    reposition();
    setFocus();
    if (!editing) {
        // the layer whole, not in the middle of a stroke
        viewManager->image()->waitForDone();
        d->source = d->reopened.config ? d->reopened.before : KisPaintDeviceSP(new KisPaintDevice(*node->paintDevice()));
        d->selection = viewManager->image()->globalSelection();
    }
    // its tiles are shared with the image's until the preview changes them
    d->before = KisEffectPanels::fullSizeCopy(viewManager->image()->projection());
    // the settings it opened with are the first step back
    d->stepTimer.stop();
    d->stepPending = false;
    d->steps.clear();
    d->step = 0;
    if (KisFilterConfigurationSP opened = selector->configuration()) d->steps << opened->clone();
    startApplying();
    return true;
}

void KisStudioEffectOverlay::startApplying()
{
    KisFilterManager *filterManager = d->filterManager();
    if (!d->selector || !filterManager || (!d->preview->isChecked() && !d->showingBefore) || !d->current()) {
        return;
    }
    KisFilterConfigurationSP config = d->selector->configuration();
    if (!config) {
        return;
    }
    if (d->editedWas) {
        d->setEdited(config);
        return;
    }
    // the layer's channel locks, as applying keeps them; a mask keeps none, so neither does its preview
    auto *layer = qobject_cast<KisPaintLayer *>(d->node.data());
    if (layer && !d->endsAsMask(config)) {
        config->setChannelFlags(layer->channelLockFlags());
    }
    filterManager->apply(config);
}

void KisStudioEffectOverlay::accept()
{
    KisFilterManager *filterManager = d->filterManager();
    if (!isVisible() || !filterManager) {
        return;
    }
    if (d->editedWas) {
        d->compressor.stop();
        KisFilterConfigurationSP config = d->selector ? d->selector->configuration() : KisFilterConfigurationSP();
        KisImageSP image = d->node->image();
        if (config && image && config->toXML() != d->editedWas->toXML()) {
            // one step from the settings it had; redoing it sets the ones shown
            image->undoAdapter()->addCommand(new KisChangeFilterCmd(d->node, d->editedWas, config->cloneWithResourcesSnapshot()));
            KisFilterManager::rememberLastUsed(config, KisPaintDeviceSP());
        } else {
            d->setEdited(d->editedWas);
        }
        finishEditing();
        return;
    }
    // its image is gone, or its preview went with the view: nothing is left to keep
    KisImageSP image = d->node ? KisImageSP(d->node->image()) : KisImageSP();
    if (!image || (!d->current() && !filterManager->isStrokeRunning())) {
        reject();
        return;
    }
    KisFilterConfigurationSP config = d->selector ? d->selector->configuration() : KisFilterConfigurationSP();
    if (d->endsAsMask(config)) {
        createMask(config);
        return;
    }
    // nothing changed: nothing to undo either
    if (d->reopened.config && config && config->toXML() == d->reopened.config->toXML()) {
        reject();
        return;
    }
    // apply a pending change now; otherwise keep the last preview
    const bool pending = d->compressor.isActive();
    d->compressor.stop();
    if (!d->preview->isChecked()) {
        QSignalBlocker blocker(d->preview);
        d->preview->setChecked(true);
    }
    if (pending || !filterManager->isStrokeRunning()) {
        startApplying();
    }
    if (filterManager->isStrokeRunning()) {
        // only the current frame: the overlay has no option for the other selected frames
        filterManager->setFilterAllSelectedFrames(false);
        KisStudioReopen::Applied applied;
        applied.node = d->node;
        applied.config = config ? config->clone() : KisFilterConfigurationSP();
        applied.before = d->source;
        applied.selection = d->selection;
        applied.outcome = filterManager->outcome();
        filterManager->finish();
        KisStudioReopen::remember(applied);
    }
    // finish() saved the settings as the filter's last used ones; also list the effect as recent
    if (d->filter) {
        KisStudioEffectsPicker::recordUse(d->filter->id());
    }
    finishEditing();
}

void KisStudioEffectOverlay::reject()
{
    KisFilterManager *filterManager = d->filterManager();
    d->compressor.stop();
    if (d->editedWas) {
        d->setEdited(d->editedWas);
    } else if (filterManager && filterManager->isStrokeRunning()) {
        filterManager->cancelRunningStroke();
    }
    // as it was: it can be opened again
    if (d->reopened.config && filterManager && filterManager->outcome()) {
        d->reopened.outcome = filterManager->outcome();
        KisStudioReopen::remember(d->reopened);
    }
    finishEditing();
}

void KisStudioEffectOverlay::paintIn()
{
    KisViewManager *viewManager = d->viewManager();
    KisFilterManager *filterManager = d->filterManager();
    KisLayerSP layer = qobject_cast<KisLayer *>(d->node.data());
    KisFilterConfigurationSP config = d->selector ? d->selector->configuration() : nullptr;
    if (!viewManager || !filterManager || !layer || !config || !d->maskPossible() || !d->filter->configurationAllowedForMask(config)) return;
    // the preview goes: from now on the effect shows only where it is painted
    d->compressor.stop();
    if (filterManager->isStrokeRunning()) {
        filterManager->cancelRunningStroke();
        if (!viewManager->blockUntilOperationsFinished(viewManager->image())) return;
    }
    KisFilterManager::rememberLastUsed(config, d->node->paintDevice());
    KisStudioEffectsPicker::recordUse(d->filter->id());
    const QString name = effectName(d->filter.data());
    finishEditing();
    KisStudioEffectBrush::start(d->mainWindow, layer, config, name);
}

void KisStudioEffectOverlay::createMask(KisFilterConfigurationSP config)
{
    KisViewManager *viewManager = d->viewManager();
    KisFilterManager *filterManager = d->filterManager();
    KisLayerSP layer = qobject_cast<KisLayer *>(d->node.data());
    // the layer's own image, which may no longer be the one shown
    KisImageSP image = d->node ? KisImageSP(d->node->image()) : KisImageSP();
    if (!viewManager || !filterManager || !layer || !image) {
        return;
    }
    // the preview stays on the canvas until the mask has made it again, not the layer without it meanwhile
    KisCanvas2 *canvas = d->current() ? viewManager->canvasBase() : nullptr;
    auto *gl = canvas ? dynamic_cast<KisOpenGLCanvas2 *>(canvas->canvasWidget()) : nullptr;
    if (filterManager->previewsSmaller()) gl = nullptr;
    const QPointer<KisCanvas2> wasShowingBefore = d->showingBefore;
    if (gl) {
        gl->openGLImageTextures()->setShownInstead(KisEffectPanels::fullSizeCopy(image->projection()));
        d->showingBefore = nullptr;
    }
    d->compressor.stop();
    if (filterManager->isStrokeRunning()) {
        filterManager->cancelRunningStroke();
        if (!viewManager->blockUntilOperationsFinished(image)) {
            if (gl) {
                gl->openGLImageTextures()->setShownInstead(wasShowingBefore ? d->before : KisPaintDeviceSP());
                d->showingBefore = wasShowingBefore;
                Private::redraw(canvas);
            }
            startApplying();
            return;
        }
    }

    KisFilterMaskSP mask = new KisFilterMask(image, effectName(d->filter.data()));
    mask->initSelection(d->current() ? viewManager->selection() : image->globalSelection(), layer);
    mask->setFilter(config->cloneWithResourcesSnapshot());
    if (layer->allowAsChild(mask)) {
        image->undoAdapter()->addCommand(new KisImageLayerAddCommand(image, mask, layer, layer->lastChild()));
        // its settings are the ones it opens with next time, as when painted in
        KisFilterManager::rememberLastUsed(config, d->node->paintDevice());
        KisStudioEffectsPicker::recordUse(d->filter->id());
    }
    finishEditing();
    if (gl) PictureHold::liftWhenDone(canvas, gl, image);
}

void KisStudioEffectOverlay::finishEditing()
{
    d->showBefore(false);
    d->before = nullptr;
    d->stepTimer.stop();
    d->stepPending = false;
    d->steps.clear();
    d->step = 0;
    d->over.clear();
    d->overAge.invalidate();
    d->guard.reset();
    d->setCursor(false);
    d->dragging = false;
    d->knobDragging = false;
    // its release may not have been seen
    d->spaceHeld = false;
    if (d->canvasWidget) {
        d->canvasWidget->removeEventFilter(this);
    }
    qApp->removeEventFilter(this);
    delete d->pill;
    delete d->mark;
    disconnect(d->viewChanged);
    // the keys go back to the canvas, not to whatever widget Qt would pick when the panel holding them hides
    if (hasFocus() || isAncestorOf(QApplication::focusWidget())) KisStudioTools::focusCanvas(this);
    d->canvasWidget = nullptr;
    d->knobs.clear();
    d->editor = nullptr;
    d->editorWidget = nullptr;
    hide();
    if (d->selector) {
        d->scroll->takeWidget();
        d->selector->deleteLater();
        d->selector = nullptr;
    }
    d->filter = nullptr;
    d->node = nullptr;
    d->editedWas = nullptr;
    d->reopened = KisStudioReopen::Applied();
    d->source = nullptr;
    d->selection = nullptr;
    if (KisFilterManager *filterManager = d->filterManager()) filterManager->setSource(KisPaintDeviceSP());
}

void KisStudioEffectOverlay::noteChange()
{
    if (d->showingStep || !isVisible()) return;
    d->stepPending = true;
    d->stepTimer.start();
}

void KisStudioEffectOverlay::commitStep()
{
    if (!d->stepPending) return;
    d->stepPending = false;
    d->stepTimer.stop();
    KisFilterConfigurationSP now = d->selector ? d->selector->configuration() : KisFilterConfigurationSP();
    if (!now) return;
    if (d->step >= 0 && d->step < d->steps.size() && d->steps[d->step]->toXML() == now->toXML()) return;
    // a change after stepping back takes the place of the steps undone
    d->steps.resize(qMin(d->steps.size(), d->step + 1));
    d->steps << now->clone();
    d->step = d->steps.size() - 1;
}

void KisStudioEffectOverlay::stepBy(int by)
{
    commitStep();
    const int to = d->step + by;
    // back past the settings it opened with: the effect goes, as with Esc
    if (to < 0) {
        reject();
        return;
    }
    KisConfigWidget *settings = d->selector ? d->selector->findChild<KisConfigWidget *>() : nullptr;
    if (to >= d->steps.size() || !settings) return;
    d->step = to;
    d->showingStep = true;
    settings->setConfiguration(d->steps[to]->clone());
    d->showingStep = false;
    // what the panel itself sends for the settings shown is no change of the artist's
    d->stepPending = false;
    d->stepTimer.stop();
    d->compressor.start();
    showReset();
    d->showMiddle();
    d->refreshCursor();
}

void KisStudioEffectOverlay::keepBeforeClosing()
{
    KisImageSP image = d->node ? KisImageSP(d->node->image()) : KisImageSP();
    accept();
    KisViewManager *view = d->viewManager();
    if (!image || !view) return;
    // kept as a step of the image before it is asked whether to save it
    view->blockUntilOperationsFinished(image);
    // the step reaches the undo stack a turn of the event loop after the image is done
    QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
}

int KisStudioEffectOverlay::settingsRoom() const
{
    // the title bar, the margins and what the settings hold around their scrolling part
    const int around = 80;
    return parentWidget() ? qMax(240, int(parentWidget()->height() * mostOfCanvas) - around) : 560;
}

void KisStudioEffectOverlay::reposition()
{
    if (!parentWidget()) {
        return;
    }
    const QSize area = parentWidget()->size();
    // as wide as the effect's settings want, but at least wide enough for a few sliders
    const int wanted = d->selector ? d->selector->sizeHint().width() + 32 : 0;
    int width = qMin(qMax(520, wanted), area.width() - 40);
    const int contents = d->selector ? d->selector->sizeHint().height() : 0;
    const int height = qMin(46 + contents + (contents ? 14 : 0), int(area.height() * mostOfCanvas));
    const int left = parentWidget()->property("studioCanvasLeftInset").toInt();
    const int right = parentWidget()->property("studioCanvasRightInset").toInt();
    const int bottom = parentWidget()->property("studioCanvasBottomInset").toInt();
    const int top = area.height() - bottom - height - 54;
    // centered in the widest stretch of the canvas at its height that nothing covers: docked panels make room, but
    // floating groups, the rail and Settings lie over the canvas
    int from = left + 10;
    int to = area.width() - right - 10;
    QVector<QPair<int, int>> free{{from, to}};
    if (!d->overAge.isValid() || d->overAge.elapsed() > 500) {
        d->overAge.start();
        d->over.clear();
        static const QStringList names = {QStringLiteral("studioToolRail"), QStringLiteral("studioPanels"), QStringLiteral("studioFarPanels"),
                                          QStringLiteral("studioSettings")};
        Q_FOREACH (QWidget *other, window()->findChildren<QWidget *>()) {
            const QString name = other->objectName();
            if (other != this && (names.contains(name) || name.startsWith(QLatin1String("studioPanelGroup")))) d->over << other;
        }
    }
    Q_FOREACH (const QPointer<QWidget> &other, d->over) {
        if (!other || !other->isVisible()) continue;
        // not all inside this panel's parent: through the screen
        const QRect them(parentWidget()->mapFromGlobal(other->mapToGlobal(QPoint(0, 0))), other->size());
        if (them.bottom() < top || them.top() > top + height) continue;
        QVector<QPair<int, int>> rest;
        for (const auto &span : qAsConst(free)) {
            if (them.right() + 8 < span.first || them.left() - 8 > span.second) {
                rest << span;
                continue;
            }
            if (them.left() - 8 > span.first) rest << qMakePair(span.first, them.left() - 8);
            if (them.right() + 8 < span.second) rest << qMakePair(them.right() + 8, span.second);
        }
        free = rest;
    }
    // the widest stretch, if a panel fits it; otherwise across them
    int widest = -1;
    for (int i = 0; i < free.size(); i++) {
        if (widest < 0 || free[i].second - free[i].first > free[widest].second - free[widest].first) widest = i;
    }
    if (widest >= 0 && free[widest].second - free[widest].first >= 360) {
        from = free[widest].first;
        to = free[widest].second;
        width = qMin(width, to - from);
    }
    QRect place(from + (to - from - width) / 2, top, width, height);
    place.translate(d->moved);
    // keep the title bar inside the window so that the panel can't be dragged out of reach
    place.moveLeft(qBound(-width + 80, place.left(), area.width() - 80));
    place.moveTop(qBound(0, place.top(), area.height() - 40));
    setGeometry(place);
    // the scroll area fits its contents only as its own size changes: opened again at the same one, they stayed small
    if (d->selector) d->selector->resize(d->scroll->viewport()->size().expandedTo(d->selector->minimumSizeHint()));
    d->headerBottom = d->scroll ? d->scroll->geometry().top() : 40;
    KisStudioLayout::keepAbove(this, KisStudioLayout::Level::Front);
}

bool KisStudioEffectOverlay::handleCanvasDrag(QEvent *event)
{
    QPointF pos;
    Qt::MouseButton button = Qt::NoButton;
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseMove:
    case QEvent::MouseButtonRelease:
        pos = static_cast<QMouseEvent *>(event)->localPos();
        button = static_cast<QMouseEvent *>(event)->button();
        break;
    case QEvent::TabletPress:
    case QEvent::TabletMove:
    case QEvent::TabletRelease:
        pos = static_cast<QTabletEvent *>(event)->posF();
        button = static_cast<QTabletEvent *>(event)->button();
        break;
    default:
        return false;
    }
    const QEvent::Type type = event->type();
    const bool press = type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick || type == QEvent::TabletPress;
    const bool release = type == QEvent::MouseButtonRelease || type == QEvent::TabletRelease;
    // Shift adjusts finely, at a quarter of the speed
    const Qt::KeyboardModifiers modifiers = static_cast<QInputEvent *>(event)->modifiers();
    const bool fine = modifiers & Qt::ShiftModifier;

    if (d->editor && d->editorWidget) {
        return handleEditorEvent(event, pos, button);
    }

    if (press) {
        const bool plain = modifiers == Qt::NoModifier || modifiers == Qt::ShiftModifier;
        if (button != Qt::LeftButton || !plain || d->spaceHeld || d->knobs.isEmpty()) return false;
        d->dragging = true;
        d->fine = fine;
        d->dragStart = pos;
        d->secondLinked = false;
        d->knobsPassed = false;
        for (Knob &knob : d->knobs) {
            knob.start = knob.value();
            knob.span = usualSpan(knob.widget);
        }
        event->accept();
        return true;
    }
    if (!d->dragging || (release && button != Qt::LeftButton)) {
        return false;
    }
    // a release that went elsewhere (another window took the pointer) ends the drag at the next move
    const bool held = type == QEvent::MouseMove ? bool(static_cast<QMouseEvent *>(event)->buttons() & Qt::LeftButton)
        : type == QEvent::TabletMove           ? bool(static_cast<QTabletEvent *>(event)->buttons() & Qt::LeftButton)
                                               : true;
    if (release || !held) {
        d->dragging = false;
        if (d->pill) d->pill->hide();
    } else {
        if (fine != d->fine) {
            // continue from the current values at the new speed
            d->fine = fine;
            d->dragStart = pos;
            for (Knob &knob : d->knobs) knob.start = knob.value();
        }
        // horizontal movement sets the first setting, vertical the second (up increases it)
        const QPointF moved = pos - d->dragStart;
        const QPointF delta = moved * (fine ? KisValueSteps::fine : 1.0);
        const int slop = KisModernStyle::dragDistance(static_cast<QInputEvent *>(event));
        // a press with a little jitter isn't a drag
        if (!d->knobsPassed) {
            if (QLineF(QPointF(), moved).length() <= slop) {
                event->accept();
                return true;
            }
            // from here, without a jump by the distance it took to start
            d->knobsPassed = true;
            d->dragStart = pos;
            event->accept();
            return true;
        }
        QStringList shown;
        const Knob &first = d->knobs[0];
        if (first.widget) {
            first.setValue(KisValueSteps::dragged(KisValueSteps::draggedBy(first.start, delta.x(), first.span, first.isSize(), 1), first.span));
            shown << QStringLiteral("%1 %2").arg(first.label, first.text());
        }
        if (d->knobs.size() > 1 && d->knobs[1].widget) {
            const Knob &second = d->knobs[1];
            // if it changed on its own before any vertical movement, it is linked to the first
            if (!d->secondLinked && second.value() != second.start && qAbs(moved.y()) <= slop) {
                d->secondLinked = true;
            }
            if (!d->secondLinked && qAbs(moved.y()) > slop) {
                second.setValue(KisValueSteps::dragged(KisValueSteps::draggedBy(second.start, -delta.y(), second.span, second.isSize(), 1), second.span));
                shown << QStringLiteral("%1 %2").arg(second.label, second.text());
            }
        }
        if (d->pill) d->pill->showAt(pos.toPoint(), shown.join(QStringLiteral("   ")));
    }
    event->accept();
    return true;
}

bool KisStudioEffectOverlay::handleEditorEvent(QEvent *event, const QPointF &pos, Qt::MouseButton button)
{
    const QEvent::Type type = event->type();
    const bool press = type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick || type == QEvent::TabletPress;
    const bool release = type == QEvent::MouseButtonRelease || type == QEvent::TabletRelease;
    const Qt::KeyboardModifiers modifiers = static_cast<QInputEvent *>(event)->modifiers();
    KisCanvas2 *canvas = d->viewManager() ? d->viewManager()->canvasBase() : nullptr;
    if (!canvas) return false;
    const KisCoordinatesConverter *converter = canvas->coordinatesConverter();
    const QPointF at = converter->viewportToImage(converter->widgetToViewport(pos));
    const QPoint pixel(int(std::floor(at.x())), int(std::floor(at.y())));

    if (press) {
        const bool plain = modifiers == Qt::NoModifier || modifiers == Qt::ShiftModifier;
        if (button != Qt::LeftButton || !plain || d->spaceHeld) return false;
        if (d->mark && d->mark->onKnob(pos, &d->knobOffset)) {
            d->knobDragging = true;
            d->dragging = true;
            event->accept();
            return true;
        }
        const bool drags = d->editor->canvasPressed(pixel);
        d->showMiddle();
        if (drags) {
            d->dragging = true;
            d->editMoved = QPointF();
            d->editLast = pos;
            d->editStart = pos;
            QPointF middle;
            const bool hasMiddle = d->editor->canvasMiddle(&middle);
            d->editSlop = hasMiddle ? 0 : KisModernStyle::dragDistance(static_cast<QInputEvent *>(event));
            d->editPassed = false;
            // what the drag changes shows at once, before it moves
            if (!hasMiddle) {
                const QString text = d->editor->canvasDragged(QPointF(), at);
                if (d->pill && !text.isEmpty()) d->pill->showAt(pos.toPoint(), text);
            }
        }
        event->accept();
        return true;
    }
    if (!d->dragging) {
        if (type == QEvent::MouseMove || type == QEvent::TabletMove) d->editor->canvasHovered(pixel);
        return false;
    }
    if (release && button != Qt::LeftButton) return false;
    const bool held = type == QEvent::MouseMove ? bool(static_cast<QMouseEvent *>(event)->buttons() & Qt::LeftButton)
        : type == QEvent::TabletMove           ? bool(static_cast<QTabletEvent *>(event)->buttons() & Qt::LeftButton)
                                               : true;
    if (release || !held) {
        d->dragging = false;
        d->knobDragging = false;
        d->editor->canvasReleased();
        d->showMiddle();
        if (d->pill) d->pill->hide();
    } else if (d->knobDragging) {
        const QString text = d->editor->canvasStreakDragged(converter->widgetToImage(pos + d->knobOffset));
        d->showMiddle();
        if (d->pill && !text.isEmpty()) d->pill->showAt(pos.toPoint(), text);
    } else {
        // a press with a little jitter isn't a drag
        if (!d->editPassed) {
            if (QLineF(pos, d->editStart).length() <= d->editSlop) {
                event->accept();
                return true;
            }
            // from here, without a jump by the distance it took to start
            d->editPassed = true;
            d->editLast = pos;
        }
        // Shift slows the drag from where it is, without a jump
        d->editMoved += (pos - d->editLast) * (modifiers & Qt::ShiftModifier ? KisValueSteps::fine : 1.0);
        d->editLast = pos;
        const QPointF over = converter->viewportToImage(converter->widgetToViewport(d->editStart + d->editMoved));
        const QString text = d->editor->canvasDragged(d->editMoved, over);
        d->showMiddle();
        if (d->pill && !text.isEmpty()) d->pill->showAt(pos.toPoint(), text);
    }
    event->accept();
    return true;
}

bool KisStudioEffectOverlay::eventFilter(QObject *watched, QEvent *event)
{
    // the settings changed size (a row shown or hidden): resize the panel to fit
    if (event->type() == QEvent::LayoutRequest && d->selector && isVisible() && !d->fitPending
        && (watched == d->selector || d->selector->isAncestorOf(qobject_cast<QWidget *>(watched)))) {
        d->fitPending = true;
        QTimer::singleShot(0, this, [this]() {
            d->fitPending = false;
            if (!d->selector) return;
            fitScrolls(d->selector, settingsRoom());
            reposition();
        });
    }
    if (watched == parentWidget() && event->type() == QEvent::Resize && isVisible()) {
        if (d->selector) fitScrolls(d->selector, settingsRoom());
        reposition();
    }
    // a press starts another gesture: the change before it is a step of its own
    if ((event->type() == QEvent::MouseButtonPress || event->type() == QEvent::TabletPress) && isVisible() && d->stepPending) {
        commitStep();
    }
    // kept, and in the image's history, before its window or its view closes and asks whether to save
    if (event->type() == QEvent::Close && isVisible()) {
        auto *view = qobject_cast<KisView *>(watched);
        if (watched == d->mainWindow || (view && view->document() == d->held.data())) keepBeforeClosing();
    }
    // Ctrl+Z steps back through the effect's own changes and Ctrl+Shift+Z forward, wherever the focus is but in a text
    // field: taken from the shortcut before the window's undo sees it
    if ((event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) && isVisible()) {
        auto *key = static_cast<QKeyEvent *>(event);
        QWidget *focus = QApplication::focusWidget();
        const bool here = focus ? focus->window() == window() : watched == window();
        const bool ours = here && (watched == focus || !focus) && !(focus && isTextInput(focus));
        if (const int by = ours ? undoStepOf(d->mainWindow, key) : 0) {
            if (event->type() == QEvent::KeyPress) stepBy(by);
            event->accept();
            return true;
        }
    }
    if (d->canvasWidget && watched == d->canvasWidget && isVisible()) {
        if (event->type() == QEvent::Enter) d->setCursor(true);
        if (event->type() == QEvent::Leave && !d->dragging) {
            d->setCursor(false);
            if (d->editor && d->editorWidget) d->editor->canvasHovered(QPoint(INT_MIN, INT_MIN));
        }
        if (handleCanvasDrag(event)) return true;
    }
    // Enter applies and Esc cancels wherever the focus is, except in the panel itself or in a text field
    if (event->type() == QEvent::KeyPress && isVisible()) {
        auto *key = static_cast<QKeyEvent *>(event);
        QWidget *focus = QApplication::focusWidget();
        const bool inPanel = focus && (focus == this || isAncestorOf(focus));
        // ignore keys meant for dialogs and other windows
        const bool here = focus ? focus->window() == window() : watched == window();
        // a slider of the effect's settings, dragged, holds the keys: Enter and Esc are still the effect's, not the
        // slider's (which would start typing)
        if (inPanel && here && watched == focus && qobject_cast<QAbstractSpinBox *>(focus) && !isTextInput(focus)) {
            if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
                accept();
                return true;
            }
            if (key->key() == Qt::Key_Escape) {
                reject();
                return true;
            }
        }
        if (!inPanel && here && (watched == focus || !focus) && !(focus && isTextInput(focus))) {
            if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
                accept();
                return true;
            }
            if (key->key() == Qt::Key_Escape) {
                reject();
                return true;
            }
        }
    }
    // track Space, which pans the canvas: drags meanwhile don't change the effect
    if ((event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease)
        && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Space && !static_cast<QKeyEvent *>(event)->isAutoRepeat()) {
        d->spaceHeld = event->type() == QEvent::KeyPress;
    } else if (event->type() == QEvent::ApplicationDeactivate) {
        // let go in another program, whose key release never comes here
        d->spaceHeld = false;
    }
    return QWidget::eventFilter(watched, event);
}

void KisStudioEffectOverlay::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    KisViewManager *view = d->viewManager();
    if (d->held) d->held->setProperty("autosaveHeld", false);
    d->held = view ? view->document() : nullptr;
    if (d->held) d->held->setProperty("autosaveHeld", true);
}

void KisStudioEffectOverlay::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    if (d->held) d->held->setProperty("autosaveHeld", false);
    d->held = nullptr;
}

void KisStudioEffectOverlay::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        reject();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        // a number typed in the panel passes its Enter on: it ends the typing, it doesn't apply the effect
        QWidget *focus = QApplication::focusWidget();
        if (focus && focus != this && isAncestorOf(focus) && isTextInput(focus)) {
            event->accept();
            return;
        }
        accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void KisStudioEffectOverlay::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && event->pos().y() < qMax(d->headerBottom, 30)) {
        d->moving = true;
        d->moveGrab = event->globalPos() - d->moved;
        setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void KisStudioEffectOverlay::mouseMoveEvent(QMouseEvent *event)
{
    if (d->moving) {
        d->moved = event->globalPos() - d->moveGrab;
        reposition();
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void KisStudioEffectOverlay::mouseReleaseEvent(QMouseEvent *event)
{
    if (d->moving && event->button() == Qt::LeftButton) {
        d->moving = false;
        unsetCursor();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void KisStudioEffectOverlay::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QPainterPath shape = KisStudioGlass::paint(painter, this, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14);
    QColor border = palette().color(QPalette::WindowText);
    border.setAlphaF(0.14);
    KisStudioGlass::paintBorder(painter, this, shape, border);
}
