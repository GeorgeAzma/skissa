/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisBrushListArranger.h"

#include <QContextMenuEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>

#include "KisStudioBrushKeys.h"
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QToolButton>
#include <QUrl>

#include <klocalizedstring.h>

#include <KisResourceModel.h>
#include <KisModernStyle.h>
#include <KisResourceItemChooser.h>
#include <KisResourceItemListView.h>
#include <KisResourceOrder.h>
#include <KisResourceTypes.h>
#include <KisResourceUserOperations.h>
#include <KisStorageModel.h>
#include <KisTagChooserWidget.h>
#include <KisTagFilterResourceProxyModel.h>
#include <KisTagModel.h>
#include <KisTagResourceModel.h>
#include <KoFileDialog.h>

#include "KisBrushKinds.h"
#include "kis_config.h"
#include "KisStudioBrushPicker.h"
#include "KisStudioItemCard.h"
#include "KisStudioTints.h"
#include "KisResourceServerProvider.h"
#include <KisResourceTagMenu.h>
#include "KisStudioTools.h"
#include "widgets/KisStudioChips.h"
#include "widgets/KisStudioItemStrip.h"
#include "KisPart.h"
#include "KisStudioBrushMemory.h"

namespace
{

const QString hiddenKey = QStringLiteral("skissa:hidden");

/**
 * Once per profile: each kind of brush (Blend, Ink…) becomes an ordinary tag of the brushes it holds, most useful first,
 * folded away; from then on it is the artist's to edit. A tag of that name in use is left alone; one of Krita's put away
 * with its others comes back with these brushes added to its own.
 */
void makeKindTags()
{
    KisConfig cfg(false);
    if (cfg.readEntry<bool>(QStringLiteral("StudioKindTags"), false)) return;
    cfg.writeEntry(QStringLiteral("StudioKindTags"), true);

    const QString type = ResourceType::PaintOpPresets;
    KisResourceModel all(type);
    all.setResourceFilter(KisResourceModel::ShowAllResources);
    QHash<QString, QPair<int, QString>> byName;
    for (int row = 0; row < all.rowCount(); row++) {
        const QModelIndex index = all.index(row, 0);
        byName.insert(index.data(Qt::UserRole + KisAbstractResourceModel::Name).toString(),
                      {index.data(Qt::UserRole + KisAbstractResourceModel::Id).toInt(),
                       index.data(Qt::UserRole + KisAbstractResourceModel::Filename).toString()});
    }

    KisTagModel tags(type);
    KisTagResourceModel tagging(type);
    QStringList folded = KisResourceOrder::foldedTags(type);
    Q_FOREACH (const auto &kind, KisBrushKinds::kinds()) {
        const QStringList names = KisBrushKinds::byUsefulness(KisBrushKinds::brushes(kind.first));
        if (names.isEmpty()) continue;
        KisTagSP tag = tags.tagForUrl(kind.second);
        if (tag && tag->active()) continue;
        if (tag) tags.setTagActive(tag);
        else tag = tags.addTag(kind.second, false, {});
        if (!tag) continue;
        QVector<int> ids;
        QStringList files;
        Q_FOREACH (const QString &name, names) {
            if (!byName.contains(name)) continue;
            ids << byName[name].first;
            files << byName[name].second;
        }
        tagging.tagResources(tag, ids);
        KisResourceOrder::setInTag(type, tag->url(), files);
        folded << tag->url();
    }
    KisResourceOrder::setFoldedTags(type, folded);
}

/// A bar of the panel's own color, so what is on it reads over the list under it
class DropBar : public QWidget
{
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor ground = palette().color(QPalette::Window);
        ground.setAlphaF(0.94);
        painter.fillPath(KisModernStyle::squircle(QRectF(rect()), KisModernStyle::tileRadius + KisModernStyle::space1), ground);
    }
};

bool isImportable(const QString &file)
{
    const QString suffix = QFileInfo(file).suffix().toLower();
    return suffix == QLatin1String("kpp") || suffix == QLatin1String("bundle") || suffix == QLatin1String("abr");
}

QStringList importableFiles(const QMimeData *mime)
{
    QStringList files;
    if (!mime || !mime->hasUrls()) return files;
    Q_FOREACH (const QUrl &url, mime->urls()) {
        if (url.isLocalFile() && isImportable(url.toLocalFile())) files << url.toLocalFile();
    }
    return files;
}

} // namespace

namespace
{
/// The lists open, whose tags a copy of a brush joins
QList<QPointer<KisBrushListArranger>> &arrangers()
{
    static QList<QPointer<KisBrushListArranger>> all;
    return all;
}
}

void KisBrushListArranger::placeCopy(int original, const QString &originalFile, int copy, const QString &copyFile)
{
    const QString type = ResourceType::PaintOpPresets;
    if (copy < 0) return;
    QVector<KisTagSP> tags = KisResourceModel(type).tagsForResource(original);
    // the tag shown, too: the user is looking there
    arrangers().removeAll(nullptr);
    Q_FOREACH (const QPointer<KisBrushListArranger> &arranger, arrangers()) {
        const KisTagSP shown = arranger->userTag();
        if (!shown) continue;
        bool known = false;
        Q_FOREACH (const KisTagSP &tag, tags) known = known || tag->url() == shown->url();
        if (!known) tags << shown;
    }
    KisTagResourceModel model(type);
    Q_FOREACH (const KisTagSP &tag, tags) {
        model.tagResources(tag, {copy});
        // a tag with an order of its own gets it beside the original, else it goes last
        QStringList order = KisResourceOrder::inTag(type, tag->url());
        if (order.isEmpty()) continue;
        order.removeAll(copyFile);
        const int at = order.indexOf(originalFile);
        order.insert(at >= 0 ? at + 1 : order.size(), copyFile);
        KisResourceOrder::setInTag(type, tag->url(), order);
    }
    QStringList all = KisResourceOrder::inTag(type, KisAllTagsModel::urlAll());
    if (all.contains(originalFile) && !all.contains(copyFile)) {
        all.insert(all.indexOf(originalFile) + 1, copyFile);
        KisResourceOrder::setInTag(type, KisAllTagsModel::urlAll(), all);
    }
}

KisBrushListArranger::KisBrushListArranger(KisResourceItemChooser *chooser, QObject *parent)
    : QObject(parent)
    , m_chooser(chooser)
{
    arrangers() << this;
    m_tags = chooser->findChild<KisTagChooserWidget *>();
    // the user's tags are where brushes are found; "All" and "All untagged" only while there are none
    if (m_tags) m_tags->setHidesAllRows(true);
    // All is the user's set: the brushes they put away are found by search, and picked again while adding
    chooser->tagFilterModel()->setHidesPutAway(true);

    QWidget *viewport = chooser->itemView()->viewport();
    viewport->setAcceptDrops(true);
    viewport->installEventFilter(this);
    chooser->itemView()->installEventFilter(this);

    // while adding: Import beside the +, which ends adding
    m_import = new QToolButton(m_tags ? static_cast<QWidget *>(m_tags) : chooser);
    m_import->setText(i18nc("@action:button", "Import…"));
    m_import->setAutoRaise(true);
    m_import->setFocusPolicy(Qt::NoFocus);
    m_import->setToolTip(i18nc("@info:tooltip", "Brushes, bundles and Photoshop brushes"));
    connect(m_import, &QToolButton::clicked, this, &KisBrushListArranger::chooseFilesToImport);
    m_import->hide();

    // while adding: where the brushes come from, over the list
    m_sources = new KisStudioChips(chooser->itemView());
    m_sources->hide();
    connect(m_sources, &KisStudioChips::clicked, this, &KisBrushListArranger::pickSource);

    // the tag's tools and commands, over its brushes
    m_items = new KisStudioItemStrip(chooser->itemView());
    m_items->hide();
    connect(m_items, &KisStudioItemStrip::resized, this, &KisBrushListArranger::placeHeader);
    if (QWidget *search = searchField()) {
        if (QLineEdit *field = search->findChild<QLineEdit *>()) {
            connect(field, &QLineEdit::textChanged, m_items, [this](const QString &text) {
                m_items->setSearch(text);
                placeHeader();
            });
        }
    }
    if (m_tags) connect(m_tags, &KisTagChooserWidget::sigTagChosen, this, &KisBrushListArranger::showItems, Qt::QueuedConnection);

    if (m_tags) {
        m_tags->setAddButton(i18nc("@info:tooltip", "Add brushes"), [this]() {
            if (isAdding()) stopAdding();
            else startAdding();
        });
        makeKindTags();
        // under the tag list's fold, after the folded tags: the hidden brushes
        m_tags->setExtras({{hiddenKey, i18nc("brushes taken out of every list", "Hidden")}});
        connect(m_tags, &KisTagChooserWidget::sigCombinationChosen, this, &KisBrushListArranger::showCombination);
        connect(m_tags, &KisTagChooserWidget::sigTagChosen, this, [this](const KisTagSP tag) {
            if (tag) endCombination();
        });
        // another tag picked while adding: adding is over
        connect(m_tags, &KisTagChooserWidget::sigTagChosen, this, [this](const KisTagSP tag) {
            if (isAdding() && (!tag || tag->url() != m_adding->url())) {
                m_adding.clear();
                showSources(false);
                m_chooser->tagFilterModel()->setHidesPutAway(true);
                showAdding(false);
                m_chooser->itemView()->viewport()->update();
            }
        });
    }
}

KisTagSP KisBrushListArranger::orderedTag() const
{
    const KisTagSP tag = m_tags ? m_tags->currentlySelectedTag() : KisTagSP();
    return tag && (tag->id() >= 0 || tag->url() == KisAllTagsModel::urlAll()) ? tag : KisTagSP();
}

KisTagSP KisBrushListArranger::userTag() const
{
    const KisTagSP tag = m_tags ? m_tags->currentlySelectedTag() : KisTagSP();
    return tag && tag->id() >= 0 ? tag : KisTagSP();
}

int KisBrushListArranger::markOf(const QModelIndex &index) const
{
    if (isAdding()) return m_members.contains(index.data(Qt::UserRole + KisAbstractResourceModel::Id).toInt()) ? 1 : 0;
    if (m_marked.contains(index.data(Qt::UserRole + KisAbstractResourceModel::Name).toString())) return 2;
    // hidden brushes among a kind's
    if (m_combined && !index.data(Qt::UserRole + KisAbstractResourceModel::ResourceActive).toBool()) return 0;
    return -1;
}

void KisBrushListArranger::showCombination(const QStringList &included, const QStringList &excluded)
{
    const QString type = ResourceType::PaintOpPresets;
    KisResourceModel all(type);
    all.setResourceFilter(KisResourceModel::ShowAllResources);
    QSet<QString> hidden;
    QSet<QString> everyone;
    for (int row = 0; row < all.rowCount(); row++) {
        const QModelIndex index = all.index(row, 0);
        const QString name = index.data(Qt::UserRole + KisAbstractResourceModel::Name).toString();
        everyone.insert(name);
        if (!index.data(Qt::UserRole + KisAbstractResourceModel::ResourceActive).toBool()) hidden.insert(name);
    }
    auto brushesOf = [&](const QString &key) {
        if (key == hiddenKey) return hidden;
        QSet<QString> names;
        if (key == KisAllTagsModel::urlAll()) {
            // the user's set: every brush not put away
            const QStringList away = KisResourceOrder::putAway(type);
            for (int row = 0; row < all.rowCount(); row++) {
                const QModelIndex index = all.index(row, 0);
                if (!away.contains(index.data(Qt::UserRole + KisAbstractResourceModel::Filename).toString())) {
                    names.insert(index.data(Qt::UserRole + KisAbstractResourceModel::Name).toString());
                }
            }
            return names;
        }
        const KisTagSP tag = KisTagModel(type).tagForUrl(key);
        if (!tag) return names;
        KisTagResourceModel inTag(type);
        inTag.setResourceFilter(KisTagResourceModel::ShowAllResources);
        inTag.setTagsFilter({tag});
        for (int row = 0; row < inTag.rowCount(); row++) {
            names.insert(inTag.data(inTag.index(row, 0), Qt::UserRole + KisAbstractResourceModel::Name).toString());
        }
        return names;
    };
    QSet<QString> shown = included.isEmpty() ? everyone : brushesOf(included.first());
    for (int i = 1; i < included.size(); i++) shown &= brushesOf(included[i]);
    Q_FOREACH (const QString &key, excluded) shown -= brushesOf(key);
    // hidden brushes stay out of the user's tags; Hidden is them
    if (!included.contains(hiddenKey)) shown -= hidden;

    m_combined = true;
    showItems();
    m_marked.clear();
    KisTagFilterResourceProxyModel *model = m_chooser->tagFilterModel();
    model->setHidesPutAway(false);
    m_showingHidden = false;
    model->setResourceFilter(KisResourceModel::ShowAllResources);
    model->setRanking(KisBrushKinds::byUsefulness(shown));
    model->setOnly(QStringList(shown.begin(), shown.end()), true);
    m_chooser->itemView()->viewport()->update();
}

void KisBrushListArranger::endCombination()
{
    if (!m_combined) return;
    m_combined = false;
    m_marked.clear();
    KisTagFilterResourceProxyModel *model = m_chooser->tagFilterModel();
    model->setOnly(QStringList(), false);
    model->setRanking(QStringList());
    model->setResourceFilter(KisResourceModel::ShowActiveResources);
    model->setHidesPutAway(true);
}

QVector<int> KisBrushListArranger::carried(const QModelIndex &index) const
{
    QVector<int> ids;
    const QString name = index.data(Qt::UserRole + KisAbstractResourceModel::Name).toString();
    if (!m_marked.contains(name)) {
        ids << index.data(Qt::UserRole + KisAbstractResourceModel::Id).toInt();
        return ids;
    }
    QAbstractItemModel *model = m_chooser->itemView()->model();
    for (int row = 0; model && row < model->rowCount(); row++) {
        const QModelIndex at = model->index(row, 0);
        if (m_marked.contains(at.data(Qt::UserRole + KisAbstractResourceModel::Name).toString())) {
            ids << at.data(Qt::UserRole + KisAbstractResourceModel::Id).toInt();
        }
    }
    return ids;
}

void KisBrushListArranger::tagBrushes(const QString &url, const QVector<int> &ids)
{
    const QString type = ResourceType::PaintOpPresets;
    if (ids.isEmpty()) return;
    if (url == hiddenKey) {
        KisResourceModel model(type);
        QList<QPersistentModelIndex> indexes;
        for (int id : ids) indexes << QPersistentModelIndex(model.indexForResourceId(id));
        Q_FOREACH (const QPersistentModelIndex &index, indexes) {
            if (index.isValid()) model.setResourceInactive(index);
        }
        return;
    }
    const KisTagSP tag = KisTagModel(type).tagForUrl(url);
    if (tag) KisTagResourceModel(type).tagResources(tag, ids);
}

void KisBrushListArranger::showDropTags(bool shown)
{
    if (!shown) {
        m_carrying = false;
        if (m_dropBar) m_dropBar->hide();
        if (m_ghost) m_ghost->hide();
        return;
    }
    m_carrying = true;
    if (!m_dropBar) {
        m_dropBar = new DropBar(m_chooser->itemView());
        m_dropTags = new KisStudioChips(m_dropBar);
    }
    // the user's tags in their order, folded ones too, then Hidden
    KisTagModel tags(ResourceType::PaintOpPresets);
    QVector<KisTagSP> theirs;
    for (int row = 0; row < tags.rowCount(); row++) {
        const KisTagSP tag = tags.tagForIndex(tags.index(row, 0));
        if (tag && tag->id() >= 0 && tag->active()) theirs.append(tag);
    }
    const QStringList order = KisResourceOrder::tags(ResourceType::PaintOpPresets);
    std::stable_sort(theirs.begin(), theirs.end(), [&order](const KisTagSP &a, const KisTagSP &b) {
        const int left = order.indexOf(a->url());
        const int right = order.indexOf(b->url());
        return (left < 0 ? INT_MAX : left) < (right < 0 ? INT_MAX : right);
    });
    QVector<KisStudioChips::Chip> chips;
    m_dropUrls.clear();
    for (const KisTagSP &tag : theirs) {
        chips.append({tag->name(), QString()});
        m_dropUrls << tag->url();
    }
    chips.append({i18nc("brushes taken out of every list", "Hidden"), QString()});
    m_dropUrls << hiddenKey;
    m_dropTags->setChips(chips);
    m_dropTags->setToolTip(i18nc("@info:tooltip tags shown while a brush is dragged", "Drop: put the brush in this tag\nCtrl+click brushes first: carry several"));
    m_dropTags->setCurrent(-1);
    const int side = KisModernStyle::space1;
    const int pad = KisModernStyle::space1;
    const int width = m_chooser->itemView()->width() - 2 * side;
    const int height = m_dropTags->heightForWidth(width - 2 * pad);
    m_dropBar->setGeometry(side, side, width, height + 2 * pad);
    m_dropTags->setGeometry(pad, pad, width - 2 * pad, height);
    m_dropTags->show();
    m_dropBar->show();
    m_dropBar->raise();
}

void KisBrushListArranger::showGhost(const QModelIndex &index, const QPoint &pressPos)
{
    QAbstractItemView *view = m_chooser->itemView();
    const QRect row = view->visualRect(index);
    if (row.isEmpty()) return;
    // the row as it looks, a little see-through, held where it was pressed
    const qreal ratio = view->devicePixelRatioF();
    QPixmap picture(row.size() * ratio);
    picture.setDevicePixelRatio(ratio);
    picture.fill(Qt::transparent);
    {
        QPainter painter(&picture);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QPainterPath shape = KisModernStyle::squircle(QRectF(QPointF(), row.size()), KisModernStyle::tileRadius);
        QColor ground = view->palette().color(QPalette::Window);
        ground.setAlphaF(0.9);
        painter.fillPath(shape, ground);
        painter.setClipPath(shape);
        painter.setOpacity(0.9);
        painter.drawPixmap(0, 0, view->viewport()->grab(row));
    }
    if (!m_ghost) {
        m_ghost = new QLabel(nullptr, Qt::ToolTip | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
        m_ghost->setAttribute(Qt::WA_TranslucentBackground);
        m_ghost->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_ghost->setAttribute(Qt::WA_ShowWithoutActivating);
        connect(view, &QObject::destroyed, m_ghost, &QObject::deleteLater);
        connect(this, &QObject::destroyed, m_ghost, &QObject::deleteLater);
    }
    m_ghost->setPixmap(picture);
    m_ghost->resize(row.size());
    m_ghostGrab = pressPos - row.topLeft();
    moveGhost(view->viewport()->mapToGlobal(pressPos));
    m_ghost->show();
}

void KisBrushListArranger::moveGhost(const QPoint &globalPos)
{
    if (m_ghost && m_ghost->isVisible()) m_ghost->move(globalPos - m_ghostGrab);
}

void KisBrushListArranger::startAdding()
{
    const KisTagSP tag = orderedTag();
    if (!tag) return;
    m_adding = tag;
    m_members.clear();
    if (tag->id() >= 0) {
        KisTagResourceModel inTag(ResourceType::PaintOpPresets);
        inTag.setTagsFilter({tag});
        for (int row = 0; row < inTag.rowCount(); row++) {
            m_members.insert(inTag.data(inTag.index(row, 0), Qt::UserRole + KisAbstractResourceModel::Id).toInt());
        }
    } else {
        // All: every brush not put away
        const QStringList away = KisResourceOrder::putAway(ResourceType::PaintOpPresets);
        KisResourceModel all(ResourceType::PaintOpPresets);
        for (int row = 0; row < all.rowCount(); row++) {
            const QModelIndex index = all.index(row, 0);
            if (!away.contains(index.data(Qt::UserRole + KisAbstractResourceModel::Filename).toString())) {
                m_members.insert(index.data(Qt::UserRole + KisAbstractResourceModel::Id).toInt());
            }
        }
    }
    showAdding(true);
    m_chooser->tagFilterModel()->setHidesPutAway(false);
    showSources(true);
    m_chooser->itemView()->viewport()->update();
    // typing looks for a brush at once
    if (QWidget *search = searchField()) {
        if (QLineEdit *field = search->findChild<QLineEdit *>()) {
            if (!field->isVisible()) {
                if (auto *open = search->findChild<QToolButton *>()) open->click();
            }
            field->activateWindow();
            field->setFocus(Qt::OtherFocusReason);
            // a search looks among every brush
            if (!field->property("skissaSearchesAll").toBool()) {
                field->setProperty("skissaSearchesAll", true);
                connect(field, &QLineEdit::textChanged, this, [this](const QString &text) {
                    if (isAdding() && !text.isEmpty() && !m_sourceTags.isEmpty()) pickSource(m_sourceTags.size() - 1);
                });
            }
        }
    }
}

QWidget *KisBrushListArranger::searchField() const
{
    Q_FOREACH (QWidget *child, m_chooser->findChildren<QWidget *>()) {
        if (child->inherits("KisTagFilterWidget")) return child;
    }
    return nullptr;
}

namespace
{
/// The brush named by a dragged item ("brush:<name>"), or empty
QString draggedBrush(const QMimeData *mime)
{
    const QString key = QString::fromUtf8(mime->data(KisStudioShortcuts::itemMimeType()));
    const QString prefix = QStringLiteral("brush:");
    return key.startsWith(prefix) ? key.mid(prefix.size()) : QString();
}
} // namespace

bool KisBrushListArranger::dropBrush(const QString &name, const QPoint &pos)
{
    const KisTagSP tag = orderedTag();
    if (!tag || isAdding()) return false;
    KisResourceModel all(ResourceType::PaintOpPresets);
    int id = -1;
    QString file;
    for (int row = 0; row < all.rowCount() && id < 0; row++) {
        const QModelIndex index = all.index(row, 0);
        if (index.data(Qt::UserRole + KisAbstractResourceModel::Name).toString() != name) continue;
        id = index.data(Qt::UserRole + KisAbstractResourceModel::Id).toInt();
        file = index.data(Qt::UserRole + KisAbstractResourceModel::Filename).toString();
    }
    if (id < 0) return false;
    if (tag->id() >= 0) {
        KisTagResourceModel inTag(ResourceType::PaintOpPresets);
        inTag.setTagsFilter({tag});
        bool member = false;
        for (int row = 0; row < inTag.rowCount() && !member; row++) {
            member = inTag.data(inTag.index(row, 0), Qt::UserRole + KisAbstractResourceModel::Id).toInt() == id;
        }
        if (!member) KisTagResourceModel(ResourceType::PaintOpPresets).tagResources(tag, {id});
    } else {
        // All: back from being put away
        QStringList away = KisResourceOrder::putAway(ResourceType::PaintOpPresets);
        if (away.removeAll(file)) KisResourceOrder::setPutAway(ResourceType::PaintOpPresets, away);
    }
    moveBrush(file, pos);
    return true;
}

namespace
{
/// Lets the list keep room over its items for the chips
struct ScrollAreaMargins : public QAbstractScrollArea {
    using QAbstractScrollArea::setViewportMargins;
};
} // namespace

void KisBrushListArranger::showSources(bool shown)
{
    if (!shown) {
        m_sources->hide();
        placeHeader();
        m_chooser->tagFilterModel()->setOnly(QStringList(), false);
        showHidden(false);
        return;
    }
    QVector<KisStudioChips::Chip> chips;
    m_sourceTags.clear();
    m_hasRecent = !KisStudioBrushPicker::recentBrushes().isEmpty();
    if (m_hasRecent) {
        chips.append({i18nc("brushes used lately", "Recent"), QString()});
        m_sourceTags.append(KisTagSP());
    }
    // the user's other tags, in their order
    KisTagModel tags(ResourceType::PaintOpPresets);
    QVector<KisTagSP> theirs;
    for (int row = 0; row < tags.rowCount(); row++) {
        const KisTagSP tag = tags.tagForIndex(tags.index(row, 0));
        if (tag && tag->id() >= 0 && tag->active() && tag->url() != m_adding->url()) theirs.append(tag);
    }
    const QStringList order = KisResourceOrder::tags(ResourceType::PaintOpPresets);
    std::stable_sort(theirs.begin(), theirs.end(), [&order](const KisTagSP &a, const KisTagSP &b) {
        const int left = order.indexOf(a->url());
        const int right = order.indexOf(b->url());
        return (left < 0 ? INT_MAX : left) < (right < 0 ? INT_MAX : right);
    });
    for (const KisTagSP &tag : theirs) {
        chips.append({tag->name(), QString()});
        m_sourceTags.append(tag);
    }
    chips.append({KisResourceOrder::allName(), QString()});
    m_sourceTags.append(KisTagSP());
    m_hiddenChip = -1;
    {
        KisResourceModel hidden(ResourceType::PaintOpPresets);
        hidden.setResourceFilter(KisResourceModel::ShowInactiveResources);
        if (hidden.rowCount() > 0) {
            m_hiddenChip = chips.size();
            chips.append({i18nc("brushes taken out of every list", "Hidden"), QString()});
            m_sourceTags.append(KisTagSP());
        }
    }
    m_sources->setChips(chips);
    m_sources->show();
    placeHeader();
    pickSource(0);
}

void KisBrushListArranger::placeHeader()
{
    if (!m_items) return;
    KisResourceItemListView *view = m_chooser->itemView();
    const bool adding = !m_sources->isHidden();
    m_items->setVisible(!adding && m_items->wanted());
    QWidget *header = adding ? static_cast<QWidget *>(m_sources) : m_items->isHidden() ? nullptr : m_items;
    const int side = KisModernStyle::space1;
    int room = 0;
    if (header) {
        const int width = view->width() - 2 * side;
        const int height = header->heightForWidth(width);
        header->setGeometry(side, side, width, height);
        room = height + 2 * side;
    }
    // no brush, but an item: the list isn't empty
    view->setProperty("studioEmptyText", m_items->isHidden() ? QVariant() : QVariant(QString()));
    if (room == m_headerRoom) return;
    m_headerRoom = room;
    static_cast<ScrollAreaMargins *>(static_cast<QAbstractScrollArea *>(view))->setViewportMargins(0, room, 0, 0);
}

void KisBrushListArranger::showItems()
{
    const KisTagSP tag = orderedTag();
    m_items->setTag(tag && !m_combined ? tag->url() : QString());
}

void KisBrushListArranger::pickSource(int index)
{
    if (index < 0 || index >= m_sourceTags.size()) return;
    m_sources->setCurrent(index);
    showHidden(index == m_hiddenChip);
    KisTagFilterResourceProxyModel *model = m_chooser->tagFilterModel();
    const bool recent = m_hasRecent && index == 0;
    model->setTagFilter(m_sourceTags[index]);
    model->setOnly(recent ? KisStudioBrushPicker::recentBrushes() : QStringList(), recent);
}

void KisBrushListArranger::showHidden(bool shown)
{
    if (m_showingHidden == shown) return;
    m_showingHidden = shown;
    m_chooser->tagFilterModel()->setResourceFilter(shown ? KisResourceModel::ShowInactiveResources : KisResourceModel::ShowActiveResources);
}

void KisBrushListArranger::stopAdding()
{
    if (!isAdding()) return;
    const KisTagSP tag = m_adding;
    m_adding.clear();
    showAdding(false);
    showSources(false);
    // what was typed to find brushes to add
    if (QWidget *search = searchField()) QMetaObject::invokeMethod(search, "clear");
    m_chooser->tagFilterModel()->setHidesPutAway(true);
    m_chooser->tagFilterModel()->setTagFilter(tag);
    m_chooser->itemView()->viewport()->update();
    KisStudioTools::focusCanvas();
}

void KisBrushListArranger::showAdding(bool adding)
{
    if (m_tags) {
        m_tags->setAdding(adding, adding ? i18nc("@info:tooltip stop adding brushes", "Done") : i18nc("@info:tooltip", "Add brushes"), m_import);
    }
}

void KisBrushListArranger::toggle(const QModelIndex &index)
{
    const int id = index.data(Qt::UserRole + KisAbstractResourceModel::Id).toInt();
    if (!isAdding() || id < 0) return;
    if (m_showingHidden) {
        // back in the lists, and in the tag being filled
        KisResourceModel all(ResourceType::PaintOpPresets);
        all.setResourceFilter(KisResourceModel::ShowAllResources);
        const QModelIndex found = all.indexForResourceId(id);
        if (!found.isValid() || !all.setResourceActive(found, true)) return;
        if (m_adding->id() >= 0) {
            if (KisTagResourceModel(ResourceType::PaintOpPresets).tagResources(m_adding, {id})) m_members.insert(id);
        } else {
            QStringList away = KisResourceOrder::putAway(ResourceType::PaintOpPresets);
            if (away.removeAll(index.data(Qt::UserRole + KisAbstractResourceModel::Filename).toString())) {
                KisResourceOrder::setPutAway(ResourceType::PaintOpPresets, away);
            }
            m_members.insert(id);
        }
        return;
    }
    if (m_adding->id() < 0) {
        // All: put away, or back
        const QString file = index.data(Qt::UserRole + KisAbstractResourceModel::Filename).toString();
        QStringList away = KisResourceOrder::putAway(ResourceType::PaintOpPresets);
        if (m_members.contains(id)) {
            if (!away.contains(file)) away << file;
            m_members.remove(id);
        } else {
            away.removeAll(file);
            m_members.insert(id);
        }
        KisResourceOrder::setPutAway(ResourceType::PaintOpPresets, away);
        m_chooser->itemView()->viewport()->update();
        return;
    }
    KisTagResourceModel model(ResourceType::PaintOpPresets);
    if (m_members.contains(id)) {
        if (model.untagResources(m_adding, {id})) m_members.remove(id);
    } else {
        if (model.tagResources(m_adding, {id})) m_members.insert(id);
    }
    m_chooser->itemView()->viewport()->update();
}

void KisBrushListArranger::importFiles(const QStringList &files)
{
    const KisTagSP tag = userTag();
    Q_FOREACH (const QString &file, files) {
        const QString suffix = QFileInfo(file).suffix().toLower();
        if (suffix == QLatin1String("kpp")) {
            // a brush: into the tag shown
            KoResourceSP resource = KisResourceUserOperations::importResourceFileWithUserInput(m_chooser, QString(), ResourceType::PaintOpPresets, file);
            if (resource && tag) KisTagResourceModel(ResourceType::PaintOpPresets).tagResources(tag, {resource->resourceId()});
            if (resource) m_chooser->setCurrentResource(resource);
        } else {
            // a bundle or a Photoshop brush set: its brushes come with their own tags
            KisStorageModel::instance()->importStorage(file, KisStorageModel::None);
        }
    }
}

void KisBrushListArranger::chooseFilesToImport()
{
    KoFileDialog dialog(m_chooser, KoFileDialog::OpenFiles, QStringLiteral("SkissaImportBrushes"));
    dialog.setCaption(i18nc("@title:window", "Import brushes"));
    dialog.setMimeTypeFilters({QStringLiteral("application/x-krita-paintoppreset"), QStringLiteral("application/x-krita-bundle"),
                               QStringLiteral("image/x-adobe-brushlibrary")});
    const QStringList files = dialog.filenames();
    if (!files.isEmpty()) importFiles(files);
}

void KisBrushListArranger::showMenu(const QPoint &globalPos)
{
    QMenu menu(m_chooser);
    if (isAdding()) {
        menu.addAction(i18nc("@action stop adding brushes to the tag", "Done"), this, &KisBrushListArranger::stopAdding);
    } else if (const KisTagSP tag = userTag()) {
        menu.addAction(i18nc("@action %1 is a tag", "Add brushes to %1", tag->name()), this, &KisBrushListArranger::startAdding);
    } else if (orderedTag()) {
        menu.addAction(i18nc("@action", "Choose brushes"), this, &KisBrushListArranger::startAdding);
    }
    menu.addAction(i18nc("@action", "Import brushes…"), this, &KisBrushListArranger::chooseFilesToImport);
    menu.exec(globalPos);
}

int KisBrushListArranger::dropRowAt(const QPoint &pos) const
{
    KisResourceItemListView *view = m_chooser->itemView();
    QAbstractItemModel *model = view->model();
    const int count = model ? model->rowCount() : 0;
    if (!count) return 0;
    const bool across = view->flow() == QListView::LeftToRight;
    const QModelIndex at = view->indexAt(pos);
    if (at.isValid()) {
        const QRect cell = view->visualRect(at);
        const bool after = across ? pos.x() > cell.center().x() : pos.y() > cell.center().y();
        return at.row() + (after ? 1 : 0);
    }
    // past the last one
    const QRect last = view->visualRect(model->index(count - 1, 0));
    return pos.y() > last.bottom() || (pos.y() >= last.top() && pos.x() > last.right()) ? count : 0;
}

void KisBrushListArranger::showDropLine(const QPoint &pos)
{
    KisResourceItemListView *view = m_chooser->itemView();
    QAbstractItemModel *model = view->model();
    const int count = model ? model->rowCount() : 0;
    if (!count) return;
    if (!m_dropLine) {
        m_dropLine = new QWidget(view->viewport());
        m_dropLine->setAttribute(Qt::WA_TransparentForMouseEvents);
        m_dropLine->setAutoFillBackground(true);
    }
    QPalette palette = m_dropLine->palette();
    palette.setColor(QPalette::Window, view->palette().color(QPalette::Text));
    m_dropLine->setPalette(palette);
    const int row = dropRowAt(pos);
    const bool across = view->flow() == QListView::LeftToRight;
    const QRect cell = view->visualRect(model->index(qMin(row, count - 1), 0));
    if (across) {
        const int x = row < count ? cell.left() : cell.right() + 1;
        m_dropLine->setGeometry(x - 1, cell.top() + 2, 2, cell.height() - 4);
    } else {
        const int y = row < count ? cell.top() : cell.bottom() + 1;
        m_dropLine->setGeometry(cell.left() + 4, y - 1, cell.width() - 8, 2);
    }
    m_dropLine->show();
    m_dropLine->raise();
}

void KisBrushListArranger::hideDropLine()
{
    if (m_dropLine) m_dropLine->hide();
}

void KisBrushListArranger::moveBrush(const QString &moved, const QPoint &pos)
{
    const KisTagSP tag = orderedTag();
    QAbstractItemModel *model = m_chooser->itemView()->model();
    if (!tag || !model || moved.isEmpty()) return;
    // the tag's brushes as shown
    QStringList shown;
    for (int row = 0; row < model->rowCount(); row++) {
        shown << model->index(row, 0).data(Qt::UserRole + KisAbstractResourceModel::Filename).toString();
    }
    const int to = dropRowAt(pos);
    const QString before = to < shown.size() ? shown[to] : QString();
    if (before == moved) return;
    // the order kept so far, then what shows that it doesn't hold: brushes a search hides keep their places
    QStringList order = KisResourceOrder::inTag(ResourceType::PaintOpPresets, tag->url());
    Q_FOREACH (const QString &file, shown) {
        if (!order.contains(file)) order << file;
    }
    order.removeAll(moved);
    if (!before.isEmpty()) {
        order.insert(qMax(0, order.indexOf(before)), moved);
    } else {
        // after the last one shown
        int after = -1;
        Q_FOREACH (const QString &file, shown) {
            if (file != moved) after = qMax(after, order.indexOf(file));
        }
        order.insert(after + 1, moved);
    }
    KisResourceOrder::setInTag(ResourceType::PaintOpPresets, tag->url(), order);
}

bool KisBrushListArranger::eventFilter(QObject *watched, QEvent *event)
{
    KisResourceItemListView *view = m_chooser->itemView();
    if (watched == view && event->type() == QEvent::Resize) {
        placeHeader();
        return false;
    }
    if (watched == view && event->type() == QEvent::Show) {
        // once the window has its commands
        QTimer::singleShot(0, this, [this]() {
            showItems();
            m_items->complete();
        });
        return false;
    }
    if (watched == view && event->type() == QEvent::KeyPress && isAdding()) {
        auto *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Escape || key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            stopAdding();
            return true;
        }
        // typing looks for a brush
        const QString text = key->text();
        if (!text.isEmpty() && text.at(0).isPrint() && !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier))) {
            // the search's magnifier opens its field
            QWidget *search = searchField();
            QLineEdit *field = search ? search->findChild<QLineEdit *>() : nullptr;
            if (field) {
                if (!field->isVisible()) {
                    if (auto *open = search->findChild<QToolButton *>()) open->click();
                }
                field->setFocus(Qt::OtherFocusReason);
                field->insert(text);
                return true;
            }
        }
        return false;
    }
    if (watched != view->viewport()) return false;

    switch (event->type()) {
    case QEvent::ContextMenu: {
        auto *menu = static_cast<QContextMenuEvent *>(event);
        // on a brush, its color and tags; elsewhere, adding and importing
        const QModelIndex at = view->indexAt(menu->pos());
        if (!isAdding() && at.isValid()) {
            const QString name = at.data(Qt::UserRole + KisAbstractResourceModel::Name).toString();
            KisPaintOpPresetResourceServer *server = KisResourceServerProvider::instance()->paintOpPresetServer();
            KoResourceSP resource = server ? server->resource(at.data(Qt::UserRole + KisAbstractResourceModel::MD5).toString(), QString(), name) : nullptr;
            if (!resource || !m_tags) return false;
            KisResourceTagMenu brushMenu(resource, m_tags);
            // under its picture and name
            KisStudioTints::addRow(&brushMenu, QStringLiteral("brush:") + name, 1);
            const QKeySequence own = KisStudioBrushKeys::keyOf(name);
            QAction *keyRow = brushMenu.addAction(own.isEmpty() ? i18nc("@action:inmenu give a brush its own key", "Key…")
                                                                : i18nc("@action:inmenu a brush's own key", "Key: %1", own.toString(QKeySequence::NativeText)));
            if (KisPaintOpPresetSP brush = resource.dynamicCast<KisPaintOpPreset>(); KisStudioBrushMemory::isChanged(brush)) {
                QAction *resetRow = brushMenu.addAction(i18nc("@action drop the brush's unsaved changes", "Back to the saved brush"));
                connect(resetRow, &QAction::triggered, this, [brush]() {
                    KisStudioBrushMemory::reset(KisPart::instance()->currentMainwindow(), brush);
                });
            }
            const QPoint at = menu->globalPos();
            QPointer<QWidget> owner(view);
            connect(keyRow, &QAction::triggered, this, [name, at, owner]() {
                if (owner) KisStudioBrushKeys::edit(name, at, owner->window());
            });
            brushMenu.exec(menu->globalPos());
            return true;
        }
        showMenu(menu->globalPos());
        return true;
    }
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonDblClick: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        const QModelIndex pressed = view->indexAt(mouse->pos());
        m_pressedRow = mouse->button() == Qt::LeftButton ? pressed.row() : -1;
        m_pressPos = mouse->pos();
        m_reordering = false;
        m_marking = false;
        // adding: a click puts the brush in the tag or takes it out; it isn't picked
        if (isAdding()) return mouse->button() == Qt::LeftButton;
        if (mouse->button() == Qt::LeftButton && pressed.isValid() && (mouse->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier))) {
            // marks brushes to carry together; Shift marks the ones between too
            QAbstractItemModel *model = view->model();
            const int from = mouse->modifiers() & Qt::ShiftModifier && m_markFrom >= 0 ? m_markFrom : pressed.row();
            const QString name = pressed.data(Qt::UserRole + KisAbstractResourceModel::Name).toString();
            if (from == pressed.row()) {
                if (!m_marked.removeAll(name)) m_marked << name;
            } else {
                for (int row = qMin(from, pressed.row()); row <= qMax(from, pressed.row()) && row < model->rowCount(); row++) {
                    const QString between = model->index(row, 0).data(Qt::UserRole + KisAbstractResourceModel::Name).toString();
                    if (!m_marked.contains(between)) m_marked << between;
                }
            }
            m_markFrom = pressed.row();
            m_marking = true;
            view->viewport()->update();
            return true;
        }
        if (mouse->button() == Qt::LeftButton && !m_marked.isEmpty()
            && !m_marked.contains(pressed.data(Qt::UserRole + KisAbstractResourceModel::Name).toString())) {
            m_marked.clear();
            view->viewport()->update();
        }
        return false;
    }
    case QEvent::MouseMove: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (!(mouse->buttons() & Qt::LeftButton)) return false;
        if (isAdding() || m_marking) return true;
        // a brush dragged within the list goes elsewhere in its tag, or onto a tag over the list; out of the list,
        // it is carried off (to the tools, to pin it) as the list's own drag
        if (m_pressedRow < 0) return false;
        const bool inside = view->viewport()->rect().contains(mouse->pos());
        if (!m_carrying && inside && QLineF(mouse->pos(), m_pressPos).length() > KisModernStyle::dragDistance(mouse)) {
            m_reordering = bool(orderedTag());
            showDropTags(true);
            if (QAbstractItemModel *model = view->model()) {
                if (m_pressedRow < model->rowCount()) showGhost(model->index(m_pressedRow, 0), m_pressPos);
            }
        }
        if (m_carrying && !inside) {
            m_reordering = false;
            hideDropLine();
            showDropTags(false);
            return false;
        }
        if (m_carrying) {
            moveGhost(mouse->globalPos());
            const int chip = m_dropTags->chipAt(m_dropTags->mapFromGlobal(mouse->globalPos()));
            m_dropTags->setCurrent(chip);
            if (chip < 0 && m_reordering) showDropLine(mouse->pos());
            else hideDropLine();
            return true;
        }
        return false;
    }
    case QEvent::MouseButtonRelease: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        const int pressed = m_pressedRow;
        m_pressedRow = -1;
        if (m_marking) {
            m_marking = false;
            return true;
        }
        if (m_carrying) {
            // dropped on a tag: the brush, or the marked ones, go in it
            const int chip = m_dropTags->chipAt(m_dropTags->mapFromGlobal(mouse->globalPos()));
            showDropTags(false);
            QAbstractItemModel *model = view->model();
            if (chip >= 0 && chip < m_dropUrls.size() && model && pressed >= 0 && pressed < model->rowCount()) {
                m_reordering = false;
                hideDropLine();
                tagBrushes(m_dropUrls[chip], carried(model->index(pressed, 0)));
                m_marked.clear();
                view->viewport()->update();
                return true;
            }
            if (!m_reordering) return true;
        }
        if (m_reordering) {
            m_reordering = false;
            hideDropLine();
            QAbstractItemModel *model = view->model();
            if (model && pressed >= 0 && pressed < model->rowCount()) {
                moveBrush(model->index(pressed, 0).data(Qt::UserRole + KisAbstractResourceModel::Filename).toString(), mouse->pos());
            }
            return true;
        }
        if (!isAdding()) return false;
        const QModelIndex index = view->indexAt(mouse->pos());
        if (mouse->button() == Qt::LeftButton && index.isValid() && index.row() == pressed) toggle(index);
        return mouse->button() == Qt::LeftButton;
    }
    case QEvent::DragEnter:
    case QEvent::DragMove: {
        auto *drag = static_cast<QDragMoveEvent *>(event);
        if (!importableFiles(drag->mimeData()).isEmpty()) {
            drag->acceptProposedAction();
            return true;
        }
        // a tag dragged out of the tag list: onto the brush it goes to
        if (drag->mimeData()->hasFormat(KisTagChooserWidget::tagMimeType())) {
            if (view->indexAt(drag->pos()).isValid()) drag->acceptProposedAction();
            else drag->ignore();
            return true;
        }
        // a brush from elsewhere goes into the tag shown, where the line is
        if (!draggedBrush(drag->mimeData()).isEmpty() && orderedTag() && !isAdding()) {
            drag->acceptProposedAction();
            showDropLine(drag->pos());
            return true;
        }
        // a tool or a command goes over the brushes; one of the tag's own dragged down here is on its way out
        if (!isAdding() && !m_items->isDragging() && m_items->takes(drag->mimeData())) {
            drag->acceptProposedAction();
            m_items->dragOver(drag->mimeData(), view->viewport()->mapToGlobal(drag->pos()));
            return true;
        }
        return false;
    }
    case QEvent::DragLeave:
        hideDropLine();
        m_items->leaveDrag();
        return false;
    case QEvent::Drop: {
        auto *drop = static_cast<QDropEvent *>(event);
        hideDropLine();
        const QStringList files = importableFiles(drop->mimeData());
        if (!files.isEmpty()) {
            drop->acceptProposedAction();
            importFiles(files);
            return true;
        }
        if (drop->mimeData()->hasFormat(KisTagChooserWidget::tagMimeType())) {
            const QModelIndex onto = view->indexAt(drop->pos());
            if (!onto.isValid()) return true;
            drop->acceptProposedAction();
            tagBrushes(QString::fromUtf8(drop->mimeData()->data(KisTagChooserWidget::tagMimeType())), carried(onto));
            m_marked.clear();
            view->viewport()->update();
            return true;
        }
        const QString brush = draggedBrush(drop->mimeData());
        if (!brush.isEmpty() && dropBrush(brush, drop->pos())) {
            drop->acceptProposedAction();
            return true;
        }
        if (!isAdding() && !m_items->isDragging() && m_items->takes(drop->mimeData())) {
            drop->setDropAction(Qt::CopyAction);
            drop->accept();
            m_items->drop(drop->mimeData(), view->viewport()->mapToGlobal(drop->pos()));
            return true;
        }
        return false;
    }
    default:
        return false;
    }
}
