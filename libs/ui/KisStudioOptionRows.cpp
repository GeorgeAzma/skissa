/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "KisStudioOptionRows.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <KisAngleSelector.h>
#include <kis_color_button.h>
#include <KisModernStyle.h>
#include <KisOptionButtonStrip.h>
#include <KisSentenceCase.h>
#include <KoGroupButton.h>
#include <kis_slider_spin_box.h>

#include "widgets/KisStudioChips.h"
#include "widgets/KisStudioValueRow.h"

namespace
{
/// The part of a slider's range it is dragged over
template <typename Spin>
QPair<qreal, qreal> dragRange(const Spin *spin)
{
    if (auto *slider = qobject_cast<const KisSliderSpinBox *>(spin)) return qMakePair(qreal(slider->softMinimum()), qreal(slider->softMaximum()));
    if (auto *slider = qobject_cast<const KisDoubleSliderSpinBox *>(spin)) return qMakePair(qreal(slider->softMinimum()), qreal(slider->softMaximum()));
    return qMakePair(qreal(spin->minimum()), qreal(spin->maximum()));
}

/// A form's widget a row can stand for
bool isRow(const QWidget *widget)
{
    return qobject_cast<const QSpinBox *>(widget) || qobject_cast<const QDoubleSpinBox *>(widget) || qobject_cast<const QCheckBox *>(widget)
           || qobject_cast<const QComboBox *>(widget) || qobject_cast<const KisAngleSelector *>(widget)
           || qobject_cast<const KisOptionButtonStrip *>(widget) || qobject_cast<const KisColorButton *>(widget);
}

bool isOffered(const QWidget *widget, const QWidget *form)
{
    return widget->isVisibleTo(form) && widget->isEnabledTo(form);
}
} // namespace

KisStudioOptionRows::KisStudioOptionRows(QWidget *form, bool keepForm, const std::function<QString(QWidget *)> &label, const std::function<void(QWidget *)> &hide)
    : m_form(form)
    , m_label(label)
    , m_keepsForm(keepForm)
{
    setObjectName(QStringLiteral("studioOptionRows"));
    m_layout = new QVBoxLayout(this);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(KisModernStyle::space1);

    collect(form);
    // the form stays without what the rows do
    if (m_keepsForm) for (const Row &row : qAsConst(m_rows)) hide(row.source);

    m_later.setSingleShot(true);
    m_later.setInterval(0);
    connect(&m_later, &QTimer::timeout, this, [this]() { refresh(); });
    // tools set their forms with signals blocked (a crop's size as it is dragged, another mask's values)
    m_following.setInterval(100);
    connect(&m_following, &QTimer::timeout, this, [this]() { refresh(); });
    // a part of the form may go with all it holds
    for (const Row &row : qAsConst(m_rows)) {
        for (QWidget *w = row.source; w && w != form; w = w->parentWidget()) w->installEventFilter(this);
    }
    refresh();
}

void KisStudioOptionRows::retire()
{
    // without a form nothing shows them again until they are deleted
    m_form = nullptr;
    m_later.stop();
    m_following.stop();
    hide();
    deleteLater();
}

bool KisStudioOptionRows::canShow(const QWidget *form)
{
    Q_FOREACH (const QWidget *widget, form->findChildren<QWidget *>()) {
        if (isRow(widget)) return true;
    }
    return false;
}

bool KisStudioOptionRows::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent || event->type() == QEvent::EnabledChange) {
        m_later.start();
    }
    return QWidget::eventFilter(watched, event);
}

void KisStudioOptionRows::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    m_following.start();
}

void KisStudioOptionRows::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    m_following.stop();
}

void KisStudioOptionRows::refresh()
{
    if (!m_form) return;
    bool any = false;
    for (const Row &row : qAsConst(m_rows)) {
        const bool on = row.source && (m_keepsForm ? row.source->isEnabledTo(m_form) : isOffered(row.source, m_form));
        if (on) row.show();
        row.row->setVisible(on);
        any = any || on;
    }
    setVisible(any);
}

void KisStudioOptionRows::collect(QWidget *widget)
{
    // the forms make their widgets in the order they show them
    Q_FOREACH (QObject *child, widget->children()) {
        auto *source = qobject_cast<QWidget *>(child);
        if (!source || source->isWindow()) continue;
        if (!isRow(source)) {
            collect(source);
            continue;
        }
        // what the bar does is away for good
        bool tucked = false;
        for (QWidget *w = source; w && w != m_form; w = w->parentWidget()) tucked = tucked || w->property("studioTucked").toBool();
        // and what is away only while the tool can't use it has a row, away with it
        const bool away = !source->isVisibleTo(m_form) && !source->property("studioTuckedWhileOff").toBool();
        if (tucked || (m_keepsForm && away)) continue;

        if (auto *spin = qobject_cast<QSpinBox *>(source)) {
            addNumber(spin, 0);
        } else if (auto *spin = qobject_cast<QDoubleSpinBox *>(source)) {
            addNumber(spin, spin->decimals());
        } else if (auto *angle = qobject_cast<KisAngleSelector *>(source)) {
            auto *row = new KisStudioValueRow(nameOf(angle), this);
            KisStudioValueRow::Range range;
            range.minimum = angle->minimum();
            range.maximum = angle->maximum();
            range.suffix = QStringLiteral("°");
            range.angle = true;
            row->setRange(range);
            row->setDefaultValue(angle->resetAngle());
            auto show = [row, angle]() { row->setValue(angle->angle()); };
            show();
            connect(row, &KisStudioValueRow::valueChanged, angle, [angle](qreal value) { angle->setAngle(value); });
            connect(angle, &KisAngleSelector::angleChanged, row, show);
            add(angle, row, show);
        } else if (auto *box = qobject_cast<QCheckBox *>(source)) {
            auto *row = new KisStudioChips(this);
            row->setSwitches(true);
            const QString name = nameOf(box);
            auto show = [row, box, name]() {
                KisStudioChips::Chip chip;
                chip.text = name;
                chip.on = box->isChecked();
                row->setChips({chip});
            };
            show();
            connect(row, &KisStudioChips::clicked, box, [box]() { box->click(); });
            connect(box, &QCheckBox::toggled, row, show);
            add(box, row, show);
        } else if (auto *combo = qobject_cast<QComboBox *>(source)) {
            auto *row = new KisStudioValueRow(nameOf(combo), this);
            row->setDraggable(false);
            auto show = [row, combo]() { row->setValueText(KisSentenceCase::of(combo->currentText())); };
            show();
            connect(combo, QOverload<int>::of(&QComboBox::currentIndexChanged), row, show);
            connect(row, &KisStudioValueRow::clicked, combo, [row, combo]() {
                auto *menu = new QMenu(row);
                menu->setAttribute(Qt::WA_DeleteOnClose);
                for (int i = 0; i < combo->count(); i++) {
                    QAction *action = menu->addAction(combo->itemIcon(i), KisSentenceCase::of(combo->itemText(i)));
                    action->setCheckable(true);
                    action->setChecked(i == combo->currentIndex());
                    QObject::connect(action, &QAction::triggered, combo, [combo, i]() {
                        combo->setCurrentIndex(i);
                        // some tools hear only what is picked by hand
                        Q_EMIT combo->activated(i);
                    });
                }
                menu->popup(row->mapToGlobal(QPoint(0, row->height() + KisModernStyle::hairline)));
            });
            add(combo, row, show);
        } else if (auto *color = qobject_cast<KisColorButton *>(source)) {
            // the color itself, as wide as a row
            auto *row = new KisStudioChips(this);
            row->setTileColumns(1, 28);
            auto show = [row, color]() {
                KisStudioChips::Chip chip;
                chip.toolTip = color->toolTip();
                const QColor shown = color->color().toQColor();
                chip.picture = [shown](QPainter &painter, const QRectF &rect) {
                    painter.fillPath(KisModernStyle::squircle(rect, KisModernStyle::cornerRadius), shown);
                };
                chip.pictureKey = qint64(shown.rgba()) + 1;
                row->setChips({chip});
            };
            show();
            connect(row, &KisStudioChips::clicked, color, [color]() { color->click(); });
            connect(color, &KisColorButton::changed, row, show);
            add(color, row, show);
        } else if (auto *strip = qobject_cast<KisOptionButtonStrip *>(source)) {
            const QString name = strip->property(switchProperty).toString();
            const bool one = !name.isEmpty() && strip->buttons().size() > 1;
            auto *row = new KisStudioChips(this);
            if (one) row->setSwitches(true);
            else row->setTileSize(32);
            auto show = [row, strip, name, one]() {
                QVector<KisStudioChips::Chip> chips;
                if (one) {
                    KisStudioChips::Chip chip;
                    chip.text = name;
                    chip.on = !strip->button(0)->isChecked();
                    chips << chip;
                } else {
                    Q_FOREACH (KoGroupButton *button, strip->buttons()) {
                        KisStudioChips::Chip chip;
                        chip.toolTip = button->toolTip();
                        chip.on = button->isChecked();
                        const QIcon icon = button->icon();
                        chip.picture = [icon](QPainter &painter, const QRectF &rect) { icon.paint(&painter, rect.toAlignedRect()); };
                        chips << chip;
                    }
                }
                row->setChips(chips);
            };
            show();
            connect(row, &KisStudioChips::clicked, strip, [strip, one](int index) {
                KoGroupButton *button = strip->button(one ? (strip->button(0)->isChecked() ? 1 : 0) : index);
                if (button) button->click();
            });
            Q_FOREACH (KoGroupButton *button, strip->buttons()) connect(button, &QAbstractButton::toggled, row, show);
            add(strip, row, show);
        }
    }
}

void KisStudioOptionRows::add(QWidget *source, QWidget *row, const std::function<void()> &show)
{
    if (!source->toolTip().isEmpty() && qobject_cast<KisStudioValueRow *>(row)) row->setToolTip(source->toolTip());
    m_layout->addWidget(row);
    m_rows << Row{source, row, show};
}

QString KisStudioOptionRows::nameOf(QWidget *source) const
{
    QString name = source->property(nameProperty).toString();
    if (!name.isEmpty()) return name;
    if (auto *spin = qobject_cast<QSpinBox *>(source)) name = spin->prefix();
    else if (auto *spin = qobject_cast<QDoubleSpinBox *>(source)) name = spin->prefix();
    else if (auto *angle = qobject_cast<KisAngleSelector *>(source)) name = angle->prefix();
    else if (auto *box = qobject_cast<QCheckBox *>(source)) name = box->text();
    if (name.trimmed().isEmpty()) name = m_label(source);
    if (name.trimmed().isEmpty()) name = source->toolTip();
    name = name.remove(QLatin1Char('&')).trimmed();
    if (name.endsWith(QLatin1Char(':'))) name.chop(1);
    return KisSentenceCase::of(name.trimmed());
}

template <typename Spin>
void KisStudioOptionRows::addNumber(Spin *spin, int decimals)
{
    auto *row = new KisStudioValueRow(nameOf(spin), this);
    KisStudioValueRow::Range range;
    const QPair<qreal, qreal> dragged = dragRange(spin);
    range.minimum = dragged.first;
    range.maximum = dragged.second;
    range.decimals = decimals;
    range.suffix = spin->suffix();
    // a size: as much changes from 10 to 20 px as from 100 to 200
    range.size = range.minimum >= 0 && range.maximum >= 500;
    row->setRange(range);
    row->setClickSetsValue(true);
    const QVariant normal = spin->property(defaultProperty);
    if (normal.isValid()) row->setDefaultValue(normal.toReal());
    auto show = [row, spin]() {
        row->setValue(spin->value());
        const bool special = !spin->specialValueText().isEmpty() && spin->value() == spin->minimum();
        // "Close gap: Auto"
        row->setValueText(special ? spin->specialValueText().section(QLatin1Char(':'), -1).trimmed() : QString());
    };
    show();
    connect(row, &KisStudioValueRow::valueChanged, spin, [spin](qreal value) {
        using Value = decltype(spin->value());
        spin->setValue(std::is_integral<Value>::value ? Value(qRound(value)) : Value(value));
    });
    connect(spin, QOverload<decltype(spin->value())>::of(&Spin::valueChanged), row, show);
    add(spin, row, show);
}
