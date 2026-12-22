/*
 *    This file is part of the KDE project
 *    SPDX-FileCopyrightText: 2002 Patrick Julien <freak@codepimps.org>
 *    SPDX-FileCopyrightText: 2007 Jan Hambrecht <jaham@gmx.net>
 *    SPDX-FileCopyrightText: 2007 Sven Langkamp <sven.langkamp@gmail.com>
 *    SPDX-FileCopyrightText: 2011 Srikanth Tiyyagura <srikanth.tulasiram@gmail.com>
 *    SPDX-FileCopyrightText: 2011 José Luis Vergara <pentalis@gmail.com>
 *    SPDX-FileCopyrightText: 2013 Sascha Suelzer <s.suelzer@gmail.com>
 *    SPDX-FileCopyrightText: 2020 Agata Cacko <cacko.azh@gmail.com>
 *
 *    SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "KisTagChooserWidget.h"
#include "KisTagChooserRows.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDrag>
#include <QMimeData>
#include <QHBoxLayout>
#include <QStyleOption>
#include <KisModernStyle.h>
#include <QSignalBlocker>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListView>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QScreen>
#include <QScrollBar>
#include <QTimer>
#include <QToolButton>

#include <functional>

#include <kconfig.h>
#include <kconfiggroup.h>
#include <ksharedconfig.h>
#include <klocalizedstring.h>
#include <kis_assert.h>

#include <KoIcon.h>
#include <kis_icon_utils.h>
#include <KisTouchMode.h>

#include <KisTagResourceModel.h>
#include <KisResourceOrder.h>

class Q_DECL_HIDDEN KisTagChooserWidget::Private
{
public:
    QComboBox *comboBox;
    KisNewTagRow *rows;
    /// The tag chosen before "New tag…" was picked
    /// The tag chosen before "New tag": followed as tags are added, removed or sorted
    QPersistentModelIndex lastTag;
    QToolButton *undoButton;
    QTimer undoTimeout;
    KisTagSP deletedTag;
    QPointer<QLineEdit> editor;
    /// The list was closed in this turn of the event loop: a change of the tag now was picked in it
    bool listJustClosed {false};
    KisTagModel *model;
    KisTagSP cachedTag;
    QString resourceType;
    /// A tag pressed in the list, and whether it is being dragged to another place
    int dragRow {-1};
    QPoint dragStart;
    bool dragging {false};
    QPointer<QWidget> dropLine;
    /// Puts things in the tag shown
    QToolButton *addButton {nullptr};
    /// Several chosen together (tag urls and extras' keys); empty while one tag is
    QStringList included;
    QStringList excluded;
    /// The key shown before the rows were laid out again
    QString keptKey;
    bool keptCombined {false};
    /// The rows are being laid out again: the box's passing changes of row are not choices
    bool relaying {false};
};

KisTagChooserWidget::KisTagChooserWidget(KisTagModel* model, QString resourceType, QWidget* parent)
    : QWidget(parent)
    , d(new Private)
{
    d->resourceType = resourceType;
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);

    d->comboBox = new QComboBox(this);
    d->comboBox->setToolTip(i18nc("@info:tooltip the tag list and its gestures; the chevron is the fold at its end",
                                  "Tag\nCtrl+click: add another\nAlt+click: leave out\nDrag to the chevron: fold away\nDrag onto a brush: tag it"));
    d->comboBox->setFrame(false);
    d->comboBox->setSizePolicy(QSizePolicy::Policy::Expanding , QSizePolicy::Policy::Fixed);

    // Allow the combo box to not depend on content size.
    // Removing below code will cause the QComboBox when inside a QSplitter to have a width
    // equal to the longest QComboBox item regardless of size policy.
    d->comboBox->setMinimumContentsLength(1);
    d->comboBox->setSizeAdjustPolicy(QComboBox::SizeAdjustPolicy::AdjustToMinimumContentsLengthWithIcon);

    d->comboBox->setInsertPolicy(QComboBox::InsertAlphabetically);
    model->sort(KisAllTagsModel::Name);
    d->rows = new KisNewTagRow(this);
    d->rows->setSourceModel(model);
    d->rows->setFolded(KisResourceOrder::foldedTags(resourceType));
    d->comboBox->setModel(d->rows);
    // laid out again (a tag added, folded, the fold opened): the same one stays shown, quietly
    connect(d->rows, &QAbstractItemModel::modelAboutToBeReset, this, [this]() {
        d->relaying = true;
        const int row = d->comboBox->currentIndex();
        d->keptCombined = row >= 0 && row == d->rows->combinedRow();
        d->keptKey = row >= 0 ? d->rows->keyAt(d->rows->index(row, 0)) : QString();
    });
    connect(d->rows, &QAbstractItemModel::modelReset, this, [this]() {
        if (auto *list = qobject_cast<QListView *>(d->comboBox->view())) list->setRowHidden(d->rows->combinedRow(), true);
        const int row = d->keptCombined ? d->rows->combinedRow() : d->rows->rowOfKey(d->keptKey);
        if (row >= 0 && row != d->comboBox->currentIndex()) {
            QSignalBlocker blocker(d->comboBox);
            d->comboBox->setCurrentIndex(row);
        }
        d->relaying = false;
    });

    d->model = model;

    // in the list, a delete button on the hovered tag; a right click renames
    auto *delegate = new KisTagItemDelegate(d->comboBox->view());
    delegate->deletable = [this](const QModelIndex &index) { return isUserTag(tagAt(index)); };
    delegate->current = [this](const QModelIndex &index) {
        if (!d->included.isEmpty()) return d->included.contains(d->rows->keyAt(index));
        return index.row() == d->comboBox->currentIndex();
    };
    delegate->fold = [this](const QModelIndex &index) { return d->rows->isFoldRow(index) ? int(d->rows->isOpen()) : -1; };
    delegate->excluded = [this](const QModelIndex &index) { return d->excluded.contains(d->rows->keyAt(index)); };
    delegate->adding = [this](const QModelIndex &index) { return d->rows->isNewTag(index); };
    delegate->renaming = [this](const QModelIndex &index) {
        const KisTagSP tag = d->editor ? tagAt(index) : KisTagSP();
        return tag && d->editor->property("tagUrl").toString() == tag->url();
    };
    d->comboBox->view()->setItemDelegate(delegate);
    d->comboBox->view()->setMouseTracking(true);
    d->comboBox->view()->viewport()->installEventFilter(this);
    if (auto *list = qobject_cast<QListView *>(d->comboBox->view())) list->setRowHidden(d->rows->combinedRow(), true);

    QHBoxLayout *layout = new QHBoxLayout(this);
    layout->setSpacing(0);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(d->comboBox, 1);

    // never narrower than the tag shown; the search beside takes the rest
    auto fit = [this]() {
        QStyleOptionComboBox option;
        option.initFrom(d->comboBox);
        option.frame = false;
        int text = d->comboBox->fontMetrics().horizontalAdvance(d->comboBox->currentText());
        if (!d->comboBox->itemIcon(d->comboBox->currentIndex()).isNull()) text += d->comboBox->iconSize().width() + 4;
        d->comboBox->setMinimumWidth(qMin(220, d->comboBox->style()->sizeFromContents(QStyle::CT_ComboBox, &option, QSize(text, d->comboBox->height()), d->comboBox).width()));
    };
    connect(d->comboBox, QOverload<int>::of(&QComboBox::currentIndexChanged), this, fit);
    connect(this, &KisTagChooserWidget::sigCombinationChosen, this, fit);
    // the name of the tag of all, given here or taken back by undo
    connect(KisResourceOrder::instance(), &KisResourceOrder::changed, this, [this, fit]() {
        d->rows->setFolded(KisResourceOrder::foldedTags(d->resourceType));
        d->comboBox->update();
        fit();
    });
    QTimer::singleShot(0, this, fit);

    d->undoButton = new QToolButton(this);
    d->undoButton->setAutoRaise(true);
    d->undoButton->hide();
    connect(d->undoButton, &QToolButton::clicked, this, &KisTagChooserWidget::restoreDeletedTag);
    layout->addWidget(d->undoButton);

    d->undoTimeout.setSingleShot(true);
    d->undoTimeout.setInterval(8000);
    connect(&d->undoTimeout, &QTimer::timeout, this, [this]() {
        d->deletedTag.clear();
        d->undoButton->hide();
    });
    updateIcons();

    this->setEnabled(true);

    connect(d->comboBox, SIGNAL(currentIndexChanged(int)),
            this, SLOT(tagChanged(int)));
    // the list closes just before what was picked in it is made current (see tagChanged)
    d->comboBox->view()->window()->installEventFilter(this);

    // Workaround for handling tag selection deselection when model resets.
    // Occurs when model changes under the user e.g. +/- a resource storage.
    connect(d->model, SIGNAL(modelAboutToBeReset()), this, SLOT(cacheSelectedTag()));
    connect(d->model, SIGNAL(modelReset()), this, SLOT(restoreTagFromCache()));
}

KisTagChooserWidget::~KisTagChooserWidget()
{
    delete d;
}

void KisTagChooserWidget::setHidesAllRows(bool hides)
{
    auto refresh = [this, hides]() {
        // hidden only while there is a tag of the user's listed to show instead: one folded away isn't
        bool userTags = false;
        for (int row = 0; row < d->model->rowCount() && !userTags; row++) {
            const QModelIndex index = d->model->index(row, 0);
            userTags = d->model->data(index, Qt::UserRole + KisAllTagsModel::Id).toInt() >= 0
                && !d->rows->isFolded(d->model->data(index, Qt::UserRole + KisAllTagsModel::Url).toString());
        }
        d->model->setHidesFakeRows(hides && userTags, hides);
        // on no list: a tag gone, or only "New tag…" left while the lists came back
        const int current = d->comboBox->currentIndex();
        if (d->comboBox->count() > 1 && (current < 0 || (current == d->rows->newTagRow() && current > 0))) setCurrentIndex(0);
    };
    refresh();
    connect(KisResourceOrder::instance(), &KisResourceOrder::changed, this, refresh, Qt::QueuedConnection);
    for (QAbstractItemModel *model : {static_cast<QAbstractItemModel *>(d->model), d->model->sourceModel()}) {
        if (!model) continue;
        connect(model, &QAbstractItemModel::rowsInserted, this, refresh, Qt::QueuedConnection);
        connect(model, &QAbstractItemModel::rowsRemoved, this, refresh, Qt::QueuedConnection);
        connect(model, &QAbstractItemModel::modelReset, this, refresh, Qt::QueuedConnection);
        connect(model, &QAbstractItemModel::layoutChanged, this, refresh, Qt::QueuedConnection);
        connect(model, &QAbstractItemModel::dataChanged, this, refresh, Qt::QueuedConnection);
    }
}

bool KisTagChooserWidget::isUserTag(const KisTagSP tag)
{
    return tag && tag->id() >= 0;
}

void KisTagChooserWidget::deleteTag(KisTagSP tag)
{
    if (!isUserTag(tag)) {
        return;
    }
    const bool wasCurrent = currentlySelectedTag() && currentlySelectedTag()->url() == tag->url();
    if (!d->model->setTagInactive(tag)) {
        return;
    }
    if (wasCurrent) {
        setCurrentIndex(0);
    }
    d->model->sort(KisAllTagsModel::Name);

    d->deletedTag = tag;
    d->undoButton->setToolTip(i18nc("@info:tooltip, %1 is a tag name", "Bring back “%1”", tag->name()));
    d->undoButton->show();
    d->undoTimeout.start();
}

void KisTagChooserWidget::restoreDeletedTag()
{
    KisTagSP tag = d->deletedTag;
    d->undoTimeout.stop();
    d->deletedTag.clear();
    d->undoButton->hide();
    if (tag && d->model->setTagActive(tag)) {
        d->model->sort(KisAllTagsModel::Name);
        setCurrentItem(tag->url());
    }
}

void KisTagChooserWidget::startNewTag()
{
    if (d->editor) {
        return;
    }
    // a quiet field over the tag and the search beside it, in the tag's font
    QWidget *line = parentWidget() ? parentWidget() : this;
    auto *editor = new QLineEdit(line);
    editor->setPlaceholderText(i18nc("@info:placeholder", "New tag"));
    editor->setFrame(false);
    editor->setProperty(KisModernStyle::quietFieldProperty, true);
    editor->setFont(d->comboBox->font());
    const QRect here(mapTo(line, QPoint()), size());
    // as far in from the right as the tag is from the left
    editor->setGeometry(QRect(here.left(), here.top(), line->width() - 2 * here.left(), here.height()));
    // the field's fill is see-through: what it covers is put away while it is open, or its text shows through
    QList<QPointer<QWidget>> covered;
    Q_FOREACH (QWidget *sibling, line->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
        // only the tag's own row: the list under it stays
        const QRect at = sibling->geometry();
        if (sibling != editor && sibling->isVisible() && at.intersects(editor->geometry()) && at.top() >= here.top() - KisModernStyle::space1
            && at.bottom() <= here.bottom() + KisModernStyle::space1) {
            covered << sibling;
            // keeping its room: the list under it stays where it is
            QSizePolicy policy = sibling->sizePolicy();
            sibling->setProperty("keptRoom", policy.retainSizeWhenHidden());
            policy.setRetainSizeWhenHidden(true);
            sibling->setSizePolicy(policy);
            sibling->hide();
        }
    }
    connect(editor, &QObject::destroyed, line, [covered]() {
        Q_FOREACH (const QPointer<QWidget> &sibling, covered) {
            if (!sibling) continue;
            sibling->show();
            QSizePolicy policy = sibling->sizePolicy();
            policy.setRetainSizeWhenHidden(sibling->property("keptRoom").toBool());
            sibling->setSizePolicy(policy);
        }
    });
    editor->setProperty("newTag", true);
    editor->installEventFilter(this);
    editor->show();
    editor->setFocus();
    d->editor = editor;
}

KisTagSP KisTagChooserWidget::tagAt(const QModelIndex &rowIndex) const
{
    const QModelIndex index = d->rows->mapToSource(rowIndex);
    return index.isValid() ? d->model->tagForIndex(index) : KisTagSP();
}

void KisTagChooserWidget::startRename(const QModelIndex &index)
{
    KisTagSP tag = tagAt(index);
    const bool all = d->rows->isAll(index);
    if ((!isUserTag(tag) && !all) || d->editor) {
        return;
    }
    QAbstractItemView *view = d->comboBox->view();
    auto *editor = new QLineEdit(view->viewport());
    // the right click that opened it must not open the field's own menu
    editor->setContextMenuPolicy(Qt::NoContextMenu);
    editor->setFrame(false);
    editor->setProperty(KisModernStyle::quietFieldProperty, true);
    editor->setFont(view->font());
    editor->setText(all ? KisResourceOrder::allName() : tag->name());
    editor->selectAll();
    editor->setGeometry(view->visualRect(index).adjusted(2, 1, -2, -1));
    editor->setProperty("tagUrl", tag->url());
    editor->installEventFilter(this);
    editor->show();
    editor->setFocus();
    d->editor = editor;
}

bool KisTagChooserWidget::eventFilter(QObject *watched, QEvent *event)
{
    // a tag name being typed: Enter keeps it, Escape or clicking elsewhere drops it
    if (d->editor && watched == d->editor) {
        if (event->type() == QEvent::ShortcutOverride) {
            // the list's popup would take Return and Escape before the field sees them
            const int key = static_cast<QKeyEvent *>(event)->key();
            if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Escape) {
                event->accept();
                return true;
            }
        } else if (event->type() == QEvent::KeyPress) {
            const int key = static_cast<QKeyEvent *>(event)->key();
            if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Escape) {
                QLineEdit *editor = d->editor;
                d->editor = nullptr;
                const QString name = editor->text().trimmed();
                const bool isNew = editor->property("newTag").toBool();
                const QString url = editor->property("tagUrl").toString();
                editor->deleteLater();
                if (key != Qt::Key_Escape && url == KisAllTagsModel::urlAll()) {
                    KisResourceOrder::setAllName(name);
                    d->comboBox->update();
                } else if (key != Qt::Key_Escape && !name.isEmpty()) {
                    if (isNew) {
                        addTag(name);
                        setCurrentItem(name);
                    } else if (KisTagSP tag = d->model->tagForUrl(url)) {
                        renameTag(tag, name);
                    }
                }
                return true;
            }
        } else if (event->type() == QEvent::FocusOut) {
            d->editor->deleteLater();
            d->editor = nullptr;
        }
        return false;
    }

    if (watched == d->comboBox->view()->window() && event->type() == QEvent::Show) {
        // as wide as the longest tag and its delete button: the list opens as narrow as the tag shown
        QAbstractItemView *view = d->comboBox->view();
        QWidget *list = view->window();
        int widest = 0;
        for (int row = 0; row < d->comboBox->count(); row++) {
            widest = qMax(widest, view->fontMetrics().horizontalAdvance(d->comboBox->itemText(row)));
        }
        const int wanted = widest + 72 + view->verticalScrollBar()->sizeHint().width();
        if (list->width() < wanted) {
            QRect geometry = list->geometry();
            geometry.setWidth(wanted);
            const QRect room = list->screen() ? list->screen()->availableGeometry() : geometry;
            if (geometry.right() > room.right()) geometry.moveRight(room.right());
            list->setGeometry(geometry);
        }
        return false;
    }

    if (watched == d->comboBox->view()->window() && event->type() == QEvent::Hide) {
        d->listJustClosed = true;
        QTimer::singleShot(0, this, [this]() { d->listJustClosed = false; });
        return false;
    }

    if (watched == d->comboBox->view()->viewport()) {
        QAbstractItemView *view = d->comboBox->view();
        switch (event->type()) {
        case QEvent::ContextMenu: {
            // a right click, or a long press in touch mode: rename in place
            const QModelIndex index = view->indexAt(static_cast<QContextMenuEvent *>(event)->pos());
            if (index.isValid()) startRename(index);
            return true;
        }
        case QEvent::MouseMove: {
            // the delete button lights under the pointer
            view->viewport()->update();
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (d->dragRow >= 0 && (mouse->buttons() & Qt::LeftButton)) {
                // out of the list: carried to a resource, which it tags
                if (!view->window()->geometry().contains(mouse->globalPos())) {
                    const int row = d->dragRow;
                    d->dragRow = -1;
                    d->dragging = false;
                    if (d->dropLine) d->dropLine->deleteLater();
                    dragTagOut(row);
                    return true;
                }
                if (!d->dragging && qAbs(mouse->pos().y() - d->dragStart.y()) > KisModernStyle::dragDistance(mouse)) {
                    d->dragging = true;
                }
                if (d->dragging) {
                    showDropLine(mouse->pos());
                    return true;
                }
            }
            break;
        }
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::MouseButtonDblClick: {
            auto *mouse = static_cast<QMouseEvent *>(event);
            if (event->type() == QEvent::MouseButtonRelease && d->dragging) {
                // dropped: the tag goes where the line shows
                dropTag(mouse->pos());
                return true;
            }
            if (event->type() != QEvent::MouseButtonPress) d->dragRow = -1;
            const QModelIndex index = view->indexAt(mouse->pos());
            if (event->type() == QEvent::MouseButtonPress && mouse->button() == Qt::LeftButton) {
                // a user tag pressed can be dragged up or down the list
                d->dragRow = index.isValid() && isUserTag(tagAt(index)) ? index.row() : -1;
                d->dragStart = mouse->pos();
                d->dragging = false;
            }
            if (!index.isValid()) {
                break;
            }
            if (mouse->button() == Qt::RightButton) {
                // the context menu event that follows renames
                return true;
            }
            KisTagSP tag = tagAt(index);
            if (mouse->button() == Qt::LeftButton && isUserTag(tag)
                && KisTagItemDelegate::deleteButtonRect(view->visualRect(index)).contains(mouse->pos())) {
                // the list stays open
                if (event->type() == QEvent::MouseButtonRelease) deleteTag(tag);
                return true;
            }
            if (mouse->button() != Qt::LeftButton) break;
            if (d->rows->isFoldRow(index)) {
                // opens or closes in place
                if (event->type() == QEvent::MouseButtonRelease) {
                    d->rows->setOpen(!d->rows->isOpen());
                    // shown again whole: as wide as its longest row, as tall as its rows
                    QTimer::singleShot(0, this, [this]() {
                        d->comboBox->hidePopup();
                        d->comboBox->showPopup();
                    });
                }
                return true;
            }
            const QString key = d->rows->keyAt(index);
            if (key.isEmpty()) break;
            const Qt::KeyboardModifiers mods = mouse->modifiers();
            if (mods & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier)) {
                // the list stays open to combine more
                if (event->type() == QEvent::MouseButtonRelease) {
                    combine(key, mods & Qt::AltModifier);
                    view->viewport()->update();
                }
                return true;
            }
            if (d->rows->typeOf(index) == KisNewTagRow::Extra) {
                if (event->type() == QEvent::MouseButtonRelease) {
                    d->comboBox->hidePopup();
                    choose({key});
                }
                return true;
            }
            break;
        }
        default:
            break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

int KisTagChooserWidget::dropRowAt(const QPoint &pos) const
{
    // before the row whose middle is below the pointer: among the tags, or under the fold
    QAbstractItemView *view = d->comboBox->view();
    const int combined = d->rows->combinedRow();
    const int count = combined >= 0 ? combined : d->rows->rowCount();
    for (int row = 0; row < count; row++) {
        if (pos.y() < view->visualRect(d->rows->index(row, 0)).center().y()) return row;
    }
    return count;
}

void KisTagChooserWidget::showDropLine(const QPoint &pos)
{
    QAbstractItemView *view = d->comboBox->view();
    const int row = dropRowAt(pos);
    if (row < 0) return;
    if (!d->dropLine) {
        d->dropLine = new QWidget(view->viewport());
        d->dropLine->setAttribute(Qt::WA_TransparentForMouseEvents);
        d->dropLine->setAutoFillBackground(true);
        QPalette palette = d->dropLine->palette();
        palette.setColor(QPalette::Window, view->palette().color(QPalette::Text));
        d->dropLine->setPalette(palette);
    }
    const int combined = d->rows->combinedRow();
    const int count = combined >= 0 ? combined : d->rows->rowCount();
    const int y = row < count ? view->visualRect(d->rows->index(row, 0)).top() : view->visualRect(d->rows->index(count - 1, 0)).bottom() + 1;
    d->dropLine->setGeometry(8, y - 1, view->viewport()->width() - 16, 2);
    d->dropLine->show();
    d->dropLine->raise();
}

void KisTagChooserWidget::dropTag(const QPoint &pos)
{
    const int from = d->dragRow;
    const int to = dropRowAt(pos);
    d->dragRow = -1;
    d->dragging = false;
    if (d->dropLine) d->dropLine->deleteLater();
    if (from < 0 || to < 0) return;
    const int fold = d->rows->foldRow();
    // past "New tag…": among the folded ones, or on the chevron
    const bool intoFold = fold >= 0 && to > d->rows->newTagRow();
    // the tags in the list's order, the moved one after as many of them as were above the line; folded ones the
    // closed fold hides keep their places after the others
    QStringList shown;
    QString moved;
    int above = 0;
    for (int row = 0; row < d->rows->rowCount(); row++) {
        const KisTagSP tag = tagAt(d->rows->index(row, 0));
        if (!isUserTag(tag)) continue;
        if (row == from) {
            moved = tag->url();
            continue;
        }
        if (row < to) above++;
        shown << tag->url();
    }
    if (moved.isEmpty()) return;
    shown.insert(qBound(0, above, shown.size()), moved);
    QStringList folded = KisResourceOrder::foldedTags(d->resourceType);
    QStringList urls = shown;
    Q_FOREACH (const QString &url, folded) {
        if (!urls.contains(url)) urls << url;
    }
    folded.removeAll(moved);
    if (intoFold) folded << moved;
    const KisTagSP current = currentlySelectedTag();
    KisResourceOrder::setTags(d->resourceType, urls);
    KisResourceOrder::setFoldedTags(d->resourceType, folded);
    if (current) setCurrentItem(current->url());
}

void KisTagChooserWidget::dragTagOut(int row)
{
    const KisTagSP tag = tagAt(d->rows->index(row, 0));
    if (!isUserTag(tag)) return;
    d->comboBox->hidePopup();
    // the tag's name on a chip, under the pointer
    const QFont font = d->comboBox->font();
    const QFontMetrics metrics(font);
    const qreal ratio = devicePixelRatioF();
    const QSize size(metrics.horizontalAdvance(tag->name()) + 2 * KisModernStyle::space3, metrics.height() + KisModernStyle::space2);
    QPixmap chip(size * ratio);
    chip.setDevicePixelRatio(ratio);
    chip.fill(Qt::transparent);
    {
        QPainter painter(&chip);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QColor ink = palette().color(QPalette::Text);
        const QColor paper = ink.lightnessF() > 0.5 ? QColor(30, 30, 30, 230) : QColor(250, 250, 250, 235);
        painter.setPen(Qt::NoPen);
        painter.setBrush(paper);
        painter.drawPath(KisModernStyle::squircle(QRectF(QPointF(), size), size.height() / 2.0));
        painter.setPen(ink);
        painter.setFont(font);
        painter.drawText(QRect(QPoint(), size), Qt::AlignCenter, tag->name());
    }
    auto *mime = new QMimeData;
    mime->setData(tagMimeType(), tag->url().toUtf8());
    auto *drag = new QDrag(this);
    drag->setMimeData(mime);
    drag->setPixmap(chip);
    drag->setHotSpot(QPoint(size.width() / 2, size.height() / 2));
    drag->exec(Qt::CopyAction);
}

QString KisTagChooserWidget::tagMimeType()
{
    return QStringLiteral("application/x-skissa-tag");
}

void KisTagChooserWidget::setExtras(const QVector<QPair<QString, QString>> &extras)
{
    d->rows->setExtras(extras);
}

QStringList KisTagChooserWidget::included() const
{
    return d->included;
}

QStringList KisTagChooserWidget::excluded() const
{
    return d->excluded;
}

void KisTagChooserWidget::combine(const QString &key, bool leaveOut)
{
    QStringList in = d->included;
    QStringList out = d->excluded;
    if (in.isEmpty()) {
        const KisTagSP tag = currentlySelectedTag();
        if (tag) in << tag->url();
    }
    if (leaveOut) {
        in.removeAll(key);
        if (!out.removeAll(key)) out << key;
    } else {
        out.removeAll(key);
        if (!in.removeAll(key)) in << key;
    }
    // leaving out with nothing else chosen: out of everything
    if (in.isEmpty()) in << KisAllTagsModel::urlAll();
    choose(in, out);
}

void KisTagChooserWidget::choose(const QStringList &included, const QStringList &excluded)
{
    const QString only = included.size() == 1 && excluded.isEmpty() ? included.first() : QString();
    if (!only.isEmpty() && (only == KisAllTagsModel::urlAll() || d->model->tagForUrl(only))) {
        d->included.clear();
        d->excluded.clear();
        d->rows->setCombined(QString());
        setCurrentItem(only);
        return;
    }
    d->included = included;
    d->excluded = excluded;
    QStringList names;
    Q_FOREACH (const QString &key, included) names << d->rows->nameOfKey(key);
    QString text = names.join(QStringLiteral(" + "));
    Q_FOREACH (const QString &key, excluded) text += QStringLiteral(" − ") + d->rows->nameOfKey(key);
    // what is chosen under the fold keeps it open
    bool folded = false;
    Q_FOREACH (const QString &key, included + excluded) {
        folded = folded || d->rows->isFolded(key) || d->rows->rowOfKey(key) < 0;
    }
    if (folded) d->rows->setOpen(true);
    d->rows->setCombined(text);
    {
        QSignalBlocker blocker(d->comboBox);
        d->comboBox->setCurrentIndex(d->rows->combinedRow());
    }
    d->comboBox->update();
    Q_EMIT sigTagChosen(KisTagSP());
    Q_EMIT sigCombinationChosen(d->included, d->excluded);
}

void KisTagChooserWidget::tagChanged(int tagIndex)
{
    if (d->relaying) return;
    const QModelIndex picked = d->rows->index(tagIndex, 0);
    const KisNewTagRow::Type type = d->rows->typeOf(picked);
    if (picked.isValid() && type == KisNewTagRow::Combined) return;
    if (picked.isValid() && type == KisNewTagRow::Extra) {
        choose({d->rows->keyAt(picked)});
        return;
    }
    if (picked.isValid() && type == KisNewTagRow::Fold) {
        QSignalBlocker blocker(d->comboBox);
        d->comboBox->setCurrentIndex(d->lastTag.isValid() ? d->lastTag.row() : 0);
        return;
    }
    if (picked.isValid() && type == KisNewTagRow::Source && !d->included.isEmpty()) {
        // one tag again: the choice of several is over
        const QString url = d->rows->keyAt(picked);
        d->included.clear();
        d->excluded.clear();
        d->rows->setCombined(QString());
        tagIndex = d->rows->rowOfKey(url);
        QSignalBlocker blocker(d->comboBox);
        d->comboBox->setCurrentIndex(tagIndex);
    }
    if (tagIndex == d->rows->newTagRow()) {
        // not a tag: the one chosen before stays; picked from the list, the box becomes the field for the name
        {
            QSignalBlocker blocker(d->comboBox);
            const int last = d->lastTag.isValid() ? d->lastTag.row() : 0;
            d->comboBox->setCurrentIndex(qMin(last, d->rows->newTagRow() - 1));
        }
        if (d->listJustClosed) {
            QTimer::singleShot(0, this, &KisTagChooserWidget::startNewTag);
        }
        return;
    }
    if (tagIndex >= 0) {
        d->lastTag = QPersistentModelIndex(d->comboBox->model()->index(tagIndex, d->comboBox->modelColumn(), d->comboBox->rootModelIndex()));
        KisTagSP tag = currentlySelectedTag();
        if (!tag) return;
        KConfigGroup group =  KSharedConfig::openConfig()->group("SelectedTags");
        group.writeEntry(d->resourceType, tag->url());
        d->model->sort(KisAllTagsModel::Name);
        Q_EMIT sigTagChosen(tag);
    } else {
        setCurrentIndex(0);
    }
}

void KisTagChooserWidget::renameTag(KisTagSP tag, const QString& tagName)
{
    bool canRenameTag = isUserTag(tag) && (tagName != tag->name());

    if (tagName == KisAllTagsModel::urlAll() || tagName == KisAllTagsModel::urlAllUntagged()) {
        QMessageBox::information(this, i18nc("Dialog title", "Can't rename the tag"), i18nc("Dialog message", "You can't use this name for your custom tags."), QMessageBox::Ok);
        return;
    }

    const bool wasCurrent = currentlySelectedTag() && currentlySelectedTag()->url() == tag->url();
    bool result = false;

    if (canRenameTag && !tagName.isEmpty()) {
         result = d->model->renameTag(tag, tagName, false);

        if (!result) {
            KisTagSP tagToRemove = d->model->tagForUrl(tagName);

            if (tagToRemove &&
                QMessageBox::question(this, i18nc("Dialog title", "Remove existing tag with that name?"),
                i18nc("Dialog message (the arguments are both somewhat user readable nouns or adjectives (names of the tags), can be treated as nouns since they represent the tags)",
                "A tag with this unique name already exists. In order to continue renaming, the existing tag needs to be removed. Do you want to continue?\n"
                "Tag to be removed: %1\n"
                "Tag's unique name: %2", tagToRemove->name(), tagToRemove->url()), QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Cancel) {
                result = d->model->renameTag(tag, tagName, true);
                KIS_SAFE_ASSERT_RECOVER_RETURN(result);
            }
        }
    }

    if (result) {
        KisResourceOrder::followTagRename(d->resourceType, tag->url(), tagName);
        d->model->sort(KisAllTagsModel::Name);
        if (wasCurrent) {
            KisTagSP renamedTag = d->model->tagForUrl(tagName);
            KIS_SAFE_ASSERT_RECOVER_RETURN(renamedTag);
            setCurrentItem(renamedTag->url());
        }
    }
}

void KisTagChooserWidget::cacheSelectedTag()
{
    d->cachedTag = currentlySelectedTag();
}

void KisTagChooserWidget::restoreTagFromCache()
{
    if (d->cachedTag && d->included.isEmpty()) {
        const int before = currentIndex();
        setCurrentItem(d->cachedTag->url());
        d->cachedTag = nullptr;
        // the same row kept sends no change, but the list under it was reset too (an image's resources added): it
        // filters again, or it stays empty
        if (currentIndex() == before) {
            if (KisTagSP tag = currentlySelectedTag()) Q_EMIT sigTagChosen(tag);
        }
    }
}

void KisTagChooserWidget::setCurrentIndex(int index)
{
    d->comboBox->setCurrentIndex(index);
}

int KisTagChooserWidget::currentIndex() const
{
    return d->comboBox->currentIndex();
}

void KisTagChooserWidget::setCurrentItem(const QString &tag)
{
    // a folded tag is under the fold, opened for it
    if (d->rows->rowOfKey(tag) < 0 && d->rows->isFolded(tag)) d->rows->setOpen(true);
    const int row = d->rows->rowOfKey(tag);
    if (row >= 0) setCurrentIndex(row);
}

void KisTagChooserWidget::addTag(const QString &tag)
{
    addTag(tag, 0);
}

QMessageBox::ButtonRole KisTagChooserWidget::overwriteTagDialog(KisTagChooserWidget* parent, bool tagIsActive)
{
    QString undeleteOption = !tagIsActive ? i18nc("Option in a dialog to undelete (reactivate) existing tag with its old assigned resources", "Restore previous tag")
                                      : i18nc("Option in a dialog to use existing tag with its old assigned resources", "Use existing tag");
    QMessageBox question = QMessageBox(QMessageBox::Question,
        i18nc("Dialog title", "Overwrite tag?"),
        i18nc("Question to the user in a dialog about creating a tag",
              "A tag with this unique name already exists. Do you want to replace it?")
    );
    question.setParent(parent);
    question.addButton(
        i18nc("Option in a dialog to discard the previously existing tag and creating a new one in its place",
              "Replace (overwrite) tag"),
        QMessageBox::DestructiveRole
    );
    question.addButton(undeleteOption, QMessageBox::AcceptRole);
    question.addButton(QMessageBox::Cancel);
    question.exec();
    return question.buttonRole(question.clickedButton());
}

void KisTagChooserWidget::addTag(const QString &tagName, KoResourceSP resource)
{
    if (tagName == KisAllTagsModel::urlAll() || tagName == KisAllTagsModel::urlAllUntagged()) {
        QMessageBox::information(this, i18nc("Dialog title", "Can't create the tag"), i18nc("Dialog message", "You can't use this name for your custom tags."), QMessageBox::Ok);
        return;
    }

    if (tagName.isEmpty()) return;

    KisTagSP tagForUrl = d->model->tagForUrl(tagName);
    if (!tagForUrl.isNull()) {
        int response = overwriteTagDialog(this, tagForUrl->active());
        if (response == QMessageBox::AcceptRole) { // Undelete
            d->model->setTagActive(tagForUrl);
            if (!resource.isNull()) {
                KisTagResourceModel(d->resourceType).tagResources(tagForUrl, QVector<int>() << resource->resourceId());
            }
            d->model->sort(KisAllTagsModel::Name);
            return;
        } else if (response == QMessageBox::RejectRole) { // Cancel
            return;
        }
    }
    QVector<KoResourceSP> resources = (resource.isNull() ? QVector<KoResourceSP>() : (QVector<KoResourceSP>() << resource));
    d->model->addTag(tagName, true, resources); // this will overwrite the tag
    d->model->sort(KisAllTagsModel::Name);
}

void KisTagChooserWidget::addTag(KisTagSP tag, KoResourceSP resource)
{
    if (tag->name() == KisAllTagsModel::urlAll() || tag->name() == KisAllTagsModel::urlAllUntagged()) {
        QMessageBox::information(this, i18nc("Dialog title", "Can't rename the tag"), i18nc("Dialog message", "You can't use this name for your custom tags."), QMessageBox::Ok);
        return;
    }

    KisTagSP tagForUrl = d->model->tagForUrl(tag->url());
    if (!tagForUrl.isNull()) {
        int response = overwriteTagDialog(this, tagForUrl->active());
        if (response == QMessageBox::AcceptRole) { // Undelete
            d->model->setTagActive(tagForUrl);
            if (!resource.isNull()) {
                KisTagResourceModel(d->resourceType).tagResources(tagForUrl, QVector<int>() << resource->resourceId());
            }
            d->model->sort(KisAllTagsModel::Name);
            return;
        } else if (response == QMessageBox::RejectRole) { // Cancel
            return;
        }
    }
    QVector<KoResourceSP> resources = (resource.isNull() ? QVector<KoResourceSP>() : (QVector<KoResourceSP>() << resource));
    d->model->addTag(tag, true, resources); // this will overwrite the tag
    d->model->sort(KisAllTagsModel::Name);
}

KisTagSP KisTagChooserWidget::currentlySelectedTag()
{
    int row = d->comboBox->currentIndex();
    if (row < 0) {
        return nullptr;
    }
    return tagAt(d->rows->index(row, 0));
}

void KisTagChooserWidget::setAddButton(const QString &toolTip, const std::function<void()> &add)
{
    if (!d->addButton) {
        d->addButton = new QToolButton(this);
        d->addButton->setAutoRaise(true);
        d->addButton->setFocusPolicy(Qt::NoFocus);
        d->addButton->setIcon(KisIconUtils::loadIcon(QStringLiteral("studio_add")));
        // just after the tag's name
        static_cast<QHBoxLayout *>(layout())->insertWidget(1, d->addButton);
        auto shown = [this]() {
            const KisTagSP tag = currentlySelectedTag();
            d->addButton->setVisible(isUserTag(tag) || (tag && tag->url() == KisAllTagsModel::urlAll()));
        };
        connect(this, &KisTagChooserWidget::sigTagChosen, d->addButton, shown);
        shown();
    }
    d->addButton->setToolTip(toolTip);
    disconnect(d->addButton, &QToolButton::clicked, nullptr, nullptr);
    connect(d->addButton, &QToolButton::clicked, this, add);
}

void KisTagChooserWidget::setAdding(bool adding, const QString &toolTip, QWidget *extra)
{
    if (!d->addButton) return;
    d->addButton->setIcon(KisIconUtils::loadIcon(adding ? QStringLiteral("studio_done") : QStringLiteral("studio_add")));
    d->addButton->setToolTip(toolTip);
    if (extra) {
        auto *row = static_cast<QHBoxLayout *>(layout());
        if (row->indexOf(extra) < 0) row->insertWidget(row->indexOf(d->addButton) + 1, extra);
        extra->setVisible(adding);
    }
}

void KisTagChooserWidget::updateIcons()
{
    d->undoButton->setIcon(koIcon("edit-undo"));
    if (d->addButton) d->addButton->setIcon(KisIconUtils::loadIcon(QStringLiteral("studio_add")));
}
