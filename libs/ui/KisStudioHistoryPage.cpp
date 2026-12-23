/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioHistoryPage.h"

#include <QAbstractItemView>
#include <QBoxLayout>
#include <QDir>
#include <QDockWidget>
#include <QFileInfo>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QSet>
#include <QSharedPointer>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QToolButton>

#include <kactioncollection.h>
#include <klocalizedstring.h>
#include <kundo2stack.h>

#include <KisModernStyle.h>
#include <KoDocumentInfo.h>
#include <KoFileDialog.h>
#include <KisImageBarrierLock.h>
#include <kis_image.h>
#include <kis_icon_utils.h>

#include "KisDocument.h"
#include "KisMainWindow.h"
#include "KisPart.h"
#include "KisView.h"
#include "widgets/KisStudioHistoryScrubber.h"

namespace
{

/// The history's rows as Krita draws them, with a bar at a step a snapshot was kept at
class SnapshotMarks : public QStyledItemDelegate
{
public:
    SnapshotMarks(QAbstractItemDelegate *theirs, QObject *parent)
        : QStyledItemDelegate(parent)
        , m_theirs(theirs)
    {
    }

    /// Whether a snapshot was kept at the step
    std::function<bool(int row)> snapshot;

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        if (m_theirs) m_theirs->paint(painter, option, index);
        else QStyledItemDelegate::paint(painter, option, index);
        if (snapshot && snapshot(index.row())) {
            // a snapshot was kept here: a bar at the row's start, as on the line above
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing, true);
            const QColor accent = KisModernStyle::hasAccent(option.palette) ? option.palette.color(QPalette::Highlight)
                                                                            : option.palette.color(QPalette::Text);
            painter->setPen(Qt::NoPen);
            painter->setBrush(accent);
            painter->drawRoundedRect(QRectF(option.rect.left() + 1, option.rect.top() + 6, 3, option.rect.height() - 12), 1.5, 1.5);
            painter->restore();
        }
    }

    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        return m_theirs ? m_theirs->sizeHint(option, index) : QStyledItemDelegate::sizeHint(option, index);
    }

private:
    QPointer<QAbstractItemDelegate> m_theirs;
};

/// Hands a widget's events to a function
class EventHook : public QObject
{
public:
    EventHook(QObject *parent, std::function<bool(QEvent *)> hook)
        : QObject(parent)
        , m_hook(std::move(hook))
    {
    }

    bool eventFilter(QObject *, QEvent *event) override
    {
        return m_hook(event);
    }

private:
    std::function<bool(QEvent *)> m_hook;
};

/// Where each snapshot was kept in the history: after which step, of which image's history
struct KeptAt {
    const void *stack {nullptr};
    const KUndo2Command *after {nullptr}; ///< none: the image as opened (or as the snapshot gone back to)
    bool gone {false};                    ///< its history is no more (another snapshot was gone back to)
};

KUndo2Stack *currentHistory()
{
    KisMainWindow *window = KisPart::instance()->currentMainwindow();
    KisView *view = window ? window->activeView() : nullptr;
    return view && view->document() ? view->document()->undoStack() : nullptr;
}

/// A copy of a snapshot as an image of its own, with no file yet
KisDocument *copyOf(KisDocument *snapshot, const QString &name)
{
    if (!snapshot || !snapshot->image()) return nullptr;
    KisDocument *copy = nullptr;
    {
        KisImageReadOnlyBarrierLock lock(snapshot->image());
        copy = snapshot->clone(true);
    }
    if (!copy) return nullptr;
    copy->documentInfo()->setAboutInfo("title", name);
    copy->resetPath();
    return copy;
}

void openSnapshot(KisDocument *snapshot, const QString &name)
{
    KisMainWindow *window = KisPart::instance()->currentMainwindow();
    KisDocument *copy = window ? copyOf(snapshot, name) : nullptr;
    if (!copy) return;
    KisPart::instance()->addDocument(copy);
    window->addViewAndNotifyLoadingCompleted(copy);
}

void saveSnapshot(KisDocument *snapshot, const QString &name)
{
    KisMainWindow *window = KisPart::instance()->currentMainwindow();
    if (!window || !snapshot) return;
    KoFileDialog dialog(window, KoFileDialog::SaveFile, QStringLiteral("SkissaSnapshot"));
    dialog.setCaption(i18nc("@title:window", "Save as image"));
    dialog.setMimeTypeFilters({QStringLiteral("application/x-krita")}, QStringLiteral("application/x-krita"));
    const QString folder = snapshot->path().isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)
                                                      : QFileInfo(snapshot->path()).absolutePath();
    dialog.setDefaultDir(QDir(folder).filePath(name + QStringLiteral(".kra")));
    QString path = dialog.filename();
    if (path.isEmpty()) return;
    if (!path.endsWith(QStringLiteral(".kra"), Qt::CaseInsensitive)) path += QStringLiteral(".kra");
    QScopedPointer<KisDocument> copy(copyOf(snapshot, name));
    if (!copy || !copy->exportDocumentSync(path, "application/x-krita")) {
        QMessageBox::warning(window, i18nc("@title:window", "Save as image"),
                             i18nc("@info", "Could not save %1", QFileInfo(path).fileName()));
    }
}

/// History as a line to drag along, with the snapshots on it: a snapshot is a point of the history kept to go back to
} // namespace

std::function<void()> KisStudioHistoryPage::apply(QDockWidget *history)
{
    auto *steps = qobject_cast<QAbstractItemView *>(history->widget());
    QWidget *window = history->window();
    QDockWidget *snapshots = window ? window->findChild<QDockWidget *>(QStringLiteral("Snapshot")) : nullptr;
    QWidget *theirs = snapshots ? snapshots->widget() : nullptr;
    auto *list = theirs ? theirs->findChild<QListView *>() : nullptr;
    // Krita's add, switch to and remove, in that order
    const QList<QToolButton *> buttons = theirs ? theirs->findChildren<QToolButton *>() : QList<QToolButton *>();
    if (!steps || !list || !list->model() || buttons.size() < 3) return {};
    QPointer<QToolButton> add = buttons[0];
    QPointer<QToolButton> switchTo = buttons[1];
    QPointer<QToolButton> remove = buttons[2];
    QPointer<QListView> kept = list;

    auto *merged = new QWidget;
    auto *box = new QVBoxLayout(merged);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(KisModernStyle::space1);
    auto *row = new QHBoxLayout;
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(KisModernStyle::space1);
    auto *scrubber = new KisStudioHistoryScrubber(steps, merged);
    scrubber->setStepTo([](int step) {
        if (KUndo2Stack *stack = currentHistory()) stack->setIndex(step);
    });
    row->addWidget(scrubber, 1);
    auto *snap = new QToolButton(merged);
    snap->setAutoRaise(true);
    snap->setFocusPolicy(Qt::NoFocus);
    snap->setIcon(KisIconUtils::loadIcon(QStringLiteral("studio_snapshots")));
    snap->setIconSize(QSize(18, 18));
    snap->setToolTip(i18nc("@info:tooltip history panel", "Snapshot: a copy of the image to come back to"));
    row->addWidget(snap);
    box->addLayout(row);
    box->addWidget(steps, 1);

    QPointer<QAbstractItemView> stepsView = steps;
    QPointer<QAbstractItemDelegate> theirDelegate = steps->itemDelegate();
    auto *marks = new SnapshotMarks(theirDelegate, steps);
    // the steps snapshots were kept at, set with the line's marks below
    auto snapshotSteps = QSharedPointer<QSet<int>>::create();
    marks->snapshot = [snapshotSteps](int row) { return snapshotSteps->contains(row); };
    steps->setItemDelegate(marks);

    // a right click doesn't go to that step
    auto *rightClicks = new EventHook(steps->viewport(), [](QEvent *event) {
        return (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease)
            && static_cast<QMouseEvent *>(event)->button() == Qt::RightButton;
    });
    steps->viewport()->installEventFilter(rightClicks);

    auto places = QSharedPointer<QHash<QString, KeptAt>>::create();
    QPointer<KisStudioHistoryScrubber> line = scrubber;
    auto nameOf = [kept](int row) { return kept ? kept->model()->index(row, 0).data(Qt::DisplayRole).toString() : QString(); };
    // set once the marks' refresh is made below; going back needs it
    auto refreshMarks = QSharedPointer<std::function<void()>>::create();
    QWeakPointer<std::function<void()>> marksLater = refreshMarks;
    auto goBack = [kept, switchTo, places, nameOf, marksLater](int row, int step) {
        // still in the history: there, as the line goes, so redo and the steps after stay
        KUndo2Stack *history = currentHistory();
        if (step >= 0 && history && step <= history->count()) {
            history->setIndex(step);
            return;
        }
        if (!kept || !switchTo) return;
        kept->setCurrentIndex(kept->model()->index(row, 0));
        switchTo->click();
        // the history starts again from it; the others' histories are gone
        KUndo2Stack *stack = currentHistory();
        for (auto it = places->begin(); it != places->end(); ++it) {
            if (it->stack == stack) it->gone = true;
        }
        (*places)[nameOf(row)] = {stack, nullptr, false};
        if (const auto refreshNow = marksLater.toStrongRef()) (*refreshNow)();
    };
    auto drop = [kept, remove](int row) {
        if (!kept || !remove) return;
        kept->setCurrentIndex(kept->model()->index(row, 0));
        remove->click();
    };
    // each snapshot on the step it was kept after, or before the line when that history is gone
    auto refresh = [line, kept, places, nameOf, goBack, drop, snapshotSteps, stepsView]() {
        if (!line || !kept) return;
        KUndo2Stack *stack = currentHistory();
        QVector<KisStudioHistoryScrubber::Mark> marks;
        snapshotSteps->clear();
        for (int row = 0; row < kept->model()->rowCount(); row++) {
            const QString name = nameOf(row);
            const KeptAt place = places->value(name);
            int step = -1;
            if (stack && place.stack == stack && !place.gone) {
                if (!place.after) step = 0;
                for (int i = 0; place.after && i < stack->count(); i++) {
                    if (stack->command(i) == place.after) step = i + 1;
                }
            }
            marks.append({step, name});
            if (step >= 0) snapshotSteps->insert(step);
        }
        if (stepsView) stepsView->viewport()->update();
        line->setMarks(marks, [goBack, drop, kept, marks](int mark, bool menu) {
            const int step = mark < marks.size() ? marks[mark].step : -1;
            if (!menu) {
                goBack(mark, step);
                return;
            }
            QMenu choices;
            QAction *back = choices.addAction(KisIconUtils::loadIcon(QStringLiteral("studio_undo")),
                                              i18nc("@action history panel", "Go back to this snapshot"));
            QAction *forget = choices.addAction(KisIconUtils::loadIcon(QStringLiteral("studio_delete")),
                                                i18nc("@action history panel", "Delete snapshot"));
            choices.addSeparator();
            QAction *save = choices.addAction(KisIconUtils::loadIcon(QStringLiteral("studio_save")),
                                              i18nc("@action history panel", "Save as image…"));
            QAction *open = choices.addAction(i18nc("@action history panel", "Open as new image"));
            QAction *chosen = choices.exec(QCursor::pos());
            const QModelIndex index = kept ? kept->model()->index(mark, 0) : QModelIndex();
            QPointer<KisDocument> snapshot = qobject_cast<KisDocument *>(index.data(Qt::UserRole).value<QObject *>());
            const QString name = index.data(Qt::DisplayRole).toString();
            if (chosen == back) goBack(mark, step);
            else if (chosen == forget) drop(mark);
            else if (chosen == save) saveSnapshot(snapshot, name);
            else if (chosen == open) openSnapshot(snapshot, name);
        });
    };
    *refreshMarks = refresh;
    // held as long as the page is
    QObject::connect(snap, &QToolButton::clicked, merged, [add, refreshMarks]() {
        if (add) add->click();
    });
    QAbstractItemModel *keptModel = list->model();
    QObject::connect(keptModel, &QAbstractItemModel::rowsInserted, merged, [places, nameOf, refresh](const QModelIndex &, int, int last) {
        KUndo2Stack *stack = currentHistory();
        const int done = stack ? stack->index() : 0;
        (*places)[nameOf(last)] = {stack, done > 0 ? stack->command(done - 1) : nullptr, false};
        refresh();
    });
    for (QAbstractItemModel *model : {keptModel, steps->model()}) {
        QObject::connect(model, &QAbstractItemModel::rowsRemoved, merged, refresh);
        QObject::connect(model, &QAbstractItemModel::modelReset, merged, refresh);
        QObject::connect(model, &QAbstractItemModel::layoutChanged, merged, refresh);
    }
    QObject::connect(steps->model(), &QAbstractItemModel::rowsInserted, merged, refresh);
    refresh();

    const bool shown = !history->isHidden();
    history->setWidget(merged);
    if (shown) merged->show();

    QPointer<QDockWidget> historyDock = history;
    QPointer<QWidget> stepsList = steps;
    QPointer<QWidget> mergedPage = merged;
    QPointer<EventHook> clicksHook = rightClicks;
    QPointer<SnapshotMarks> marked = marks;
    return [historyDock, stepsList, mergedPage, clicksHook, marked, theirDelegate]() {
        if (clicksHook) clicksHook->deleteLater();
        if (stepsList && marked) {
            static_cast<QAbstractItemView *>(stepsList.data())->setItemDelegate(theirDelegate);
            marked->deleteLater();
        }
        if (historyDock && stepsList) {
            historyDock->setWidget(stepsList);
            stepsList->show();
        }
        if (mergedPage) mergedPage->deleteLater();
    };
}
