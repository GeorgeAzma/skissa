/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioBrushPicker.h"
#include <climits>
#include <KisResourceOrder.h>
#include "KisStudioTools.h"

#include <QApplication>
#include <QPainter>
#include <QRegularExpression>
#include <QFileInfo>
#include <QSet>

#include <algorithm>

#include <KisResourceModel.h>
#include <KisResourceModelProvider.h>
#include <KisResourceTypes.h>
#include <KisTagFilterResourceProxyModel.h>
#include <KisTag.h>
#include <KisTagModel.h>
#include <KisTagResourceModel.h>
#include <KConfigGroup>
#include <KSharedConfig>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisSettingsRegistry.h"
#include "KisResourceServerProvider.h"
#include "KisViewManager.h"
#include "kis_paintop_box.h"
#include "kis_canvas_resource_provider.h"
#include "kis_config.h"
#include "kis_paintop_preset.h"
#include <KisModernStyle.h>

namespace {

using Group = KisStudioPicker::Group;

struct Brush {
    QString name;
    QString md5;
    int resourceId {-1};
    QString title;
    QString engine;
    /// For the order the brushes were dragged into
    QString file;
    QStringList tags;
    QPersistentModelIndex index;    ///< in the catalog's model
};

/// The brushes the tiles show
struct Catalog {
    QStringList ids;                ///< sorted by title
    QHash<QString, Brush> brushes;
    /// Krita's tags in the order the brush panel lists them, each with the brushes it is the first tag of
    QVector<Group> tagGroups;
    /// the brushes without a tag, sorted by title
    QStringList untagged;
    /// the presets, kept for their icons: decoding them all took most of the loading
    std::shared_ptr<KisResourceModel> model;
    QHash<QString, QImage> icons;

    QImage icon(const QString &id)
    {
        auto it = icons.constFind(id);
        if (it != icons.constEnd()) return *it;
        const QModelIndex index = brushes.value(id).index;
        const QImage image = index.isValid() ? index.data(Qt::UserRole + KisAbstractResourceModel::Thumbnail).value<QImage>() : QImage();
        icons.insert(id, image);
        return image;
    }
};

const QString pinnedKey = QStringLiteral("StudioBrushes");
const QString groupsKey = QStringLiteral("StudioBrushGroups");
const QString recentKey = QStringLiteral("StudioRecentBrushes");
constexpr int recentKept = 24;

/// Puts each brush under its tags, the tags in the order the brush panel's tag chooser lists them. A folded tag, one of
/// the many Krita comes with, holds only what no tag before it has.
void groupByTags(Catalog &catalog, const QHash<int, QString> &nameOfId)
{
    struct Tag {
        Group group;
        QSet<QString> has;
    };
    QVector<Tag> open, folded;
    QHash<int, QPair<bool, int>> placeOf;
    const QStringList foldedUrls = KisResourceOrder::foldedTags(ResourceType::PaintOpPresets);
    KisTagModel tags(ResourceType::PaintOpPresets);
    for (int row = 0; row < tags.rowCount(); row++) {
        const QModelIndex index = tags.index(row, 0);
        const int id = index.data(Qt::UserRole + KisAllTagsModel::Id).toInt();
        // All and All untagged
        if (id < 0) continue;
        const QString url = index.data(Qt::UserRole + KisAllTagsModel::Url).toString();
        QVector<Tag> &list = foldedUrls.contains(url) ? folded : open;
        placeOf.insert(id, {&list == &folded, list.size()});
        list << Tag{Group{index.data(Qt::UserRole + KisAllTagsModel::Name).toString(), {}, url}, {}};
    }

    KisTagResourceModel tagged(ResourceType::PaintOpPresets);
    for (int row = 0; row < tagged.rowCount(); row++) {
        const QModelIndex index = tagged.index(row, 0);
        const auto place = placeOf.constFind(index.data(Qt::UserRole + KisAllTagResourceModel::TagId).toInt());
        const QString name = nameOfId.value(index.data(Qt::UserRole + KisAllTagResourceModel::ResourceId).toInt());
        if (place == placeOf.constEnd() || name.isEmpty()) continue;
        (place->first ? folded : open)[place->second].has.insert(name);
    }

    QSet<QString> placed;
    const auto take = [&catalog, &placed](Tag &tag, bool onlyNew) {
        QHash<QString, int> order;
        const QStringList files = KisResourceOrder::inTag(ResourceType::PaintOpPresets, tag.group.key);
        for (int i = 0; i < files.size(); i++) order.insert(files[i], i);
        Q_FOREACH (const QString &id, catalog.ids) {
            if (tag.has.contains(id) && !(onlyNew && placed.contains(id))) tag.group.ids << id;
        }
        std::stable_sort(tag.group.ids.begin(), tag.group.ids.end(), [&catalog, &order](const QString &a, const QString &b) {
            return order.value(catalog.brushes.value(a).file, INT_MAX) < order.value(catalog.brushes.value(b).file, INT_MAX);
        });
        Q_FOREACH (const QString &id, tag.group.ids) placed.insert(id);
        if (!tag.group.ids.isEmpty()) catalog.tagGroups << tag.group;
    };
    for (Tag &tag : open) take(tag, false);
    for (Tag &tag : folded) take(tag, true);

    // the brushes put away from the list stay out of Other too; search still finds them
    const QStringList awayFiles = KisResourceOrder::putAway(ResourceType::PaintOpPresets);
    const QSet<QString> away(awayFiles.begin(), awayFiles.end());
    Q_FOREACH (const QString &id, catalog.ids) {
        if (!placed.contains(id) && !away.contains(catalog.brushes.value(id).file)) catalog.untagged << id;
    }
}

std::shared_ptr<Catalog> loadCatalog()
{
    auto catalog = std::make_shared<Catalog>();
    catalog->model = std::make_shared<KisResourceModel>(ResourceType::PaintOpPresets);
    const KisResourceModel &model = *catalog->model;
    // every preset's name, those of a name already taken too: their tags count for the brush of that name
    QHash<int, QString> nameOfId;
    for (int row = 0; row < model.rowCount(); row++) {
        const QModelIndex index = model.index(row, 0);
        Brush brush;
        brush.name = index.data(Qt::UserRole + KisAbstractResourceModel::Name).toString();
        brush.resourceId = index.data(Qt::UserRole + KisAbstractResourceModel::Id).toInt();
        if (!brush.name.isEmpty()) nameOfId.insert(brush.resourceId, brush.name);
        if (brush.name.isEmpty() || catalog->brushes.contains(brush.name)) {
            continue;
        }
        brush.md5 = index.data(Qt::UserRole + KisAbstractResourceModel::MD5).toString();
        brush.title = KisStudioBrushPicker::title(brush.name).replace(QLatin1Char('_'), QLatin1Char(' '));
        brush.tags = index.data(Qt::UserRole + KisAbstractResourceModel::Tags).toStringList();
        brush.engine = index.data(Qt::UserRole + KisAbstractResourceModel::MetaData).toMap().value(QStringLiteral("paintopid")).toString();
        brush.index = index;
        brush.file = index.data(Qt::UserRole + KisAbstractResourceModel::Filename).toString();
        if (KisStudioBrushPicker::isReplaced(brush.file)) continue;
        catalog->ids << brush.name;
        catalog->brushes.insert(brush.name, brush);
    }
    // in the order the brushes were dragged into in the list (All's), the rest after by name
    QHash<QString, int> order;
    const QStringList ordered = KisResourceOrder::inTag(ResourceType::PaintOpPresets, KisAllTagsModel::urlAll());
    for (int i = 0; i < ordered.size(); i++) order.insert(ordered[i], i);
    std::sort(catalog->ids.begin(), catalog->ids.end(), [catalog, &order](const QString &a, const QString &b) {
        const int left = order.value(catalog->brushes.value(a).file, INT_MAX), right = order.value(catalog->brushes.value(b).file, INT_MAX);
        if (left != right) return left < right;
        return catalog->brushes.value(a).title.localeAwareCompare(catalog->brushes.value(b).title) < 0;
    });
    groupByTags(*catalog, nameOfId);
    return catalog;
}

/// Whether the presets from \p top to \p bottom (in all the presets) are in \p catalog as they are now
bool unchangedIn(const Catalog &catalog, const QModelIndex &top, const QModelIndex &bottom)
{
    for (int row = top.row(); row <= bottom.row(); row++) {
        const QModelIndex index = top.sibling(row, 0);
        auto it = catalog.brushes.constFind(index.data(Qt::UserRole + KisAbstractResourceModel::Name).toString());
        if (it == catalog.brushes.constEnd() || !catalog.model || it->index != catalog.model->mapFromSource(index)
            || it->md5 != index.data(Qt::UserRole + KisAbstractResourceModel::MD5).toString()
            || it->tags != index.data(Qt::UserRole + KisAbstractResourceModel::Tags).toStringList()
            || it->engine != index.data(Qt::UserRole + KisAbstractResourceModel::MetaData).toMap().value(QStringLiteral("paintopid")).toString()) {
            return false;
        }
    }
    return true;
}

/// Cached until the presets or their tags change, since the canvas ring and the brush wheel need it instantly
std::shared_ptr<Catalog> catalog()
{
    static std::shared_ptr<Catalog> cached;
    static bool watching = false;
    if (!watching) {
        watching = true;
        const auto drop = []() { cached.reset(); };
        QAbstractItemModel *presets = KisResourceModelProvider::resourceModel(ResourceType::PaintOpPresets);
        const QList<QAbstractItemModel *> models{presets, KisResourceModelProvider::tagResourceModel(ResourceType::PaintOpPresets),
                                                 KisResourceModelProvider::tagModel(ResourceType::PaintOpPresets)};
        Q_FOREACH (QAbstractItemModel *model, models) {
            if (!model) continue;
            QObject::connect(model, &QAbstractItemModel::modelReset, qApp, drop);
            QObject::connect(model, &QAbstractItemModel::layoutChanged, qApp, drop);
            QObject::connect(model, &QAbstractItemModel::rowsInserted, qApp, drop);
            QObject::connect(model, &QAbstractItemModel::rowsRemoved, qApp, drop);
            if (model != presets) QObject::connect(model, &QAbstractItemModel::dataChanged, qApp, drop);
        }
        QObject::connect(KisResourceOrder::instance(), &KisResourceOrder::changed, qApp, drop);
        if (presets) {
            // a brush read again from its file (switching brushes, Reload) leaves it as the catalog has it
            QObject::connect(presets, &QAbstractItemModel::dataChanged, qApp,
                             [](const QModelIndex &top, const QModelIndex &bottom, const QVector<int> &roles) {
                                 if (cached && roles.isEmpty() && top.isValid() && bottom.isValid() && unchangedIn(*cached, top, bottom)) return;
                                 cached.reset();
                             });
        }
    }
    if (!cached) cached = loadCatalog();
    return cached;
}

/// The pop-up palette's favorites, or a default set covering each kind of work
QStringList initialBrushes()
{
    QStringList names;
    const QString url = KisConfig(true).readEntry<QString>(QStringLiteral("favoritePresetsTag"), QStringLiteral("★ My Favorites"));
    KisTagModel tags(ResourceType::PaintOpPresets);
    KisTagSP tag = tags.tagForUrl(url);
    if (tag) {
        KisTagFilterResourceProxyModel tagged(ResourceType::PaintOpPresets);
        tagged.setTagFilter(tag);
        tagged.sort(KisAbstractResourceModel::Name);
        for (int row = 0; row < tagged.rowCount() && names.size() < 16; row++) {
            names << tagged.index(row, 0).data(Qt::UserRole + KisAbstractResourceModel::Name).toString();
        }
    }
    if (names.isEmpty()) {
        names = QStringList{
            QStringLiteral("c) Pencil-2"), QStringLiteral("d) Ink-2 Fineliner"), QStringLiteral("b) Basic-5 Size Opacity"),
            QStringLiteral("f) Bristles-2 Flat Rough"), QStringLiteral("b) Airbrush Soft"), QStringLiteral("k) Blender Basic"),
            QStringLiteral("m) Texture Big"), QStringLiteral("a) Eraser Soft"),
        };
    }
    return names;
}

/// The tag \p group stands for, made or brought back if it isn't there
KisTagSP tagOf(const Group &group)
{
    KisTagModel tags(ResourceType::PaintOpPresets);
    KisTagSP tag = tags.tagForUrl(group.key.isEmpty() ? group.title : group.key);
    if (!tag) return tags.addTag(group.title, false, {});
    if (!tag->active()) tags.setTagActive(tag);
    return tag;
}

/// Makes the brushes' tags what \p groups say, where that differs from how they are
void writeTags(const QVector<Group> &groups)
{
    const QString type = ResourceType::PaintOpPresets;
    // kept while the tags change under it
    const std::shared_ptr<Catalog> now = catalog();
    const auto idsOf = [now](const QStringList &names) {
        QVector<int> ids;
        Q_FOREACH (const QString &name, names) {
            if (now->brushes.contains(name)) ids << now->brushes.value(name).resourceId;
        }
        return ids;
    };
    QStringList urls;
    Q_FOREACH (const Group &group, groups) {
        const auto same = std::find_if(now->tagGroups.cbegin(), now->tagGroups.cend(), [&group](const Group &shown) {
            return group.key.isEmpty() ? shown.title == group.title : shown.key == group.key;
        });
        const bool shown = same != now->tagGroups.cend();
        if (shown && same->title == group.title && same->ids == group.ids) {
            urls << same->key;
            continue;
        }
        KisTagSP tag = tagOf(shown ? *same : group);
        if (!tag) continue;
        if (shown && same->title != group.title) {
            const QString before = tag->url();
            if (KisTagModel(type).renameTag(tag, group.title, false)) {
                KisResourceOrder::followTagRename(type, before, group.title);
                if (KisTagSP renamed = KisTagModel(type).tagForUrl(group.title)) tag = renamed;
            }
        }
        const QStringList had = shown ? same->ids : QStringList();
        QStringList in, out;
        Q_FOREACH (const QString &id, group.ids) if (!had.contains(id)) in << id;
        Q_FOREACH (const QString &id, had) if (!group.ids.contains(id)) out << id;
        KisTagResourceModel tagging(type);
        if (!in.isEmpty()) tagging.tagResources(tag, idsOf(in));
        if (!out.isEmpty()) tagging.untagResources(tag, idsOf(out));
        if (had != group.ids) {
            QStringList files;
            Q_FOREACH (const QString &id, group.ids) if (now->brushes.contains(id)) files << now->brushes.value(id).file;
            // those the picker shows under another tag keep their place after them
            Q_FOREACH (const QString &file, KisResourceOrder::inTag(type, tag->url())) if (!files.contains(file)) files << file;
            KisResourceOrder::setInTag(type, tag->url(), files);
        }
        urls << tag->url();
    }
    QStringList were;
    Q_FOREACH (const Group &shown, now->tagGroups) {
        were << shown.key;
        const bool stays = std::any_of(groups.cbegin(), groups.cend(), [&shown](const Group &group) {
            return group.key.isEmpty() ? group.title == shown.title : group.key == shown.key;
        });
        if (stays) continue;
        KisTagModel tags(type);
        if (KisTagSP tag = tags.tagForUrl(shown.key)) tags.setTagInactive(tag);
    }
    // moved among each other: the places they had, filled in their new order
    QStringList before, after = urls;
    Q_FOREACH (const QString &url, were) if (urls.contains(url)) before << url;
    after.erase(std::remove_if(after.begin(), after.end(), [&were](const QString &url) { return !were.contains(url); }), after.end());
    if (before == after || before.size() != after.size()) return;
    QStringList all;
    KisTagModel tags(type);
    for (int row = 0; row < tags.rowCount(); row++) {
        const QModelIndex index = tags.index(row, 0);
        if (index.data(Qt::UserRole + KisAllTagsModel::Id).toInt() >= 0) all << index.data(Qt::UserRole + KisAllTagsModel::Url).toString();
    }
    int next = 0;
    for (QString &url : all) if (next < after.size() && before.contains(url)) url = after[next++];
    KisResourceOrder::setTags(type, all);
}

/// Groups made in this picker before they were the brushes' tags become tags, once
void keepOldGroups()
{
    KConfigGroup config = KSharedConfig::openConfig()->group(QString());
    if (!config.hasKey(groupsKey)) return;
    const QVector<Group> old = KisStudioPicker::groupsOf(config.readEntry(groupsKey, QString()));
    config.deleteEntry(groupsKey);
    const std::shared_ptr<Catalog> now = catalog();
    Q_FOREACH (const Group &group, old) {
        QVector<int> ids;
        Q_FOREACH (const QString &name, group.ids) {
            if (now->brushes.contains(name)) ids << now->brushes.value(name).resourceId;
        }
        if (ids.isEmpty()) continue;
        const KisTagSP known = group.key.isEmpty() ? KisTagSP() : KisTagModel(ResourceType::PaintOpPresets).tagForUrl(group.key);
        // a tag deleted since stays so
        if (known && !known->active()) continue;
        if (KisTagSP tag = tagOf(group)) KisTagResourceModel(ResourceType::PaintOpPresets).tagResources(tag, ids);
    }
}

KisStudioPicker::Source brushSource()
{
    keepOldGroups();
    const std::shared_ptr<Catalog> catalog = ::catalog();
    KisStudioPicker::Source source;
    source.pinnedKey = pinnedKey;
    source.initialPinned = initialBrushes;
    source.groupsKey = groupsKey;
    source.dragKey = QStringLiteral("brush:");
    // the brush panel's tags
    source.groupsNow = []() { return ::catalog()->tagGroups; };
    source.allIds = [catalog]() { return catalog->ids; };
    source.otherGroups = [catalog](const QStringList &pinned) {
        const QSet<QString> skipped(pinned.begin(), pinned.end());
        const auto notSkipped = [&skipped](QStringList ids) {
            ids.erase(std::remove_if(ids.begin(), ids.end(), [&skipped](const QString &id) { return skipped.contains(id); }), ids.end());
            return ids;
        };
        QVector<Group> groups;
        Q_FOREACH (const Group &tag, catalog->tagGroups) {
            const QStringList ids = notSkipped(tag.ids);
            if (!ids.isEmpty()) groups << Group{tag.title, ids, tag.key};
        }
        const QStringList untagged = notSkipped(catalog->untagged);
        if (!untagged.isEmpty()) groups << Group{i18nc("picker group of what is in no other", "Other"), untagged, QString()};
        return groups;
    };
    source.name = [catalog](const QString &id) { return catalog->brushes.value(id).title; };
    source.aliases = [catalog](const QString &id) {
        const Brush brush = catalog->brushes.value(id);
        QStringList aliases = brush.tags;
        aliases << brush.engine;
        return aliases;
    };
    source.paintPreview = [catalog](QPainter &painter, const QRect &rect, const QString &id) {
        // the brush's own picture: a small square says which brush at a glance, where a stroke needs a wide
        // tile and left most of the picker empty
        const QImage icon = catalog->icon(id);
        if (icon.isNull()) return;
        const int side = rect.height() - 2 * KisModernStyle::space1;
        const QRectF tile(rect.center().x() - side / 2, rect.top() + KisModernStyle::space1, side, side);
        painter.save();
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.setClipPath(KisModernStyle::squircle(tile, qMax<qreal>(4.0, side * 0.16)), Qt::IntersectClip);
        painter.drawImage(tile, icon);
        painter.restore();
    };
    source.tiles = true;
    // a picture and its name under it
    source.tileSize = QSize(76, 92);
    source.yoursTitle = i18nc("brush group", "Favorites");
    source.searchPlaceholder = i18nc("@info:placeholder", "Search %1 brushes", catalog->ids.size());
    return source;
}

QString currentPresetName(KisMainWindow *mainWindow)
{
    KisViewManager *view = mainWindow->viewManager();
    KisCanvasResourceProvider *resources = view ? view->canvasResourceProvider() : nullptr;
    return resources && resources->currentPreset() ? resources->currentPreset()->name() : QString();
}

} // namespace

KisStudioBrushPicker::KisStudioBrushPicker(KisMainWindow *mainWindow)
    : KisStudioPicker(brushSource(), currentPresetName(mainWindow), QSet<QString>(), mainWindow)
{
    connect(this, &KisStudioPicker::sigPicked, this, [mainWindow](const QString &id) {
        recordUse(id);
        use(mainWindow->viewManager(), id);
    });
}

QString KisStudioBrushPicker::tagsText()
{
    return groupsText(catalog()->tagGroups);
}

void KisStudioBrushPicker::setTagsText(const QString &text)
{
    // nothing is no list at all, not one without tags
    if (!text.isEmpty()) writeTags(groupsOf(text));
}

QStringList KisStudioBrushPicker::recentBrushes()
{
    return KisConfig(true).readEntry<QStringList>(recentKey, QStringList());
}

void KisStudioBrushPicker::recordUse(const QString &presetName)
{
    QStringList recent = KisConfig(true).readEntry<QStringList>(recentKey, QStringList());
    if (!recent.isEmpty() && recent.first() == presetName) {
        return;
    }
    recent.removeAll(presetName);
    recent.prepend(presetName);
    // saved with the next sync: every brush switch comes here, often many in a row
    KisSettingsRegistry::writeLater(recentKey, recent.mid(0, recentKept));
}

QString KisStudioBrushPicker::neighbour(KisMainWindow *, const QString &current, int step)
{
    const QStringList yours = pinnedIds(brushSource());
    if (yours.isEmpty()) {
        return QString();
    }
    const int index = yours.indexOf(current);
    if (index < 0) {
        // Not pinned: enter the list from its start or end
        return step > 0 ? yours.first() : yours.last();
    }
    const int to = index + step;
    return to >= 0 && to < yours.size() ? yours[to] : QString();
}

void KisStudioBrushPicker::use(KisViewManager *view, const QString &presetName)
{
    KisCanvasResourceProvider *resources = view ? view->canvasResourceProvider() : nullptr;
    if (!resources) {
        return;
    }
    KisPaintOpPresetSP preset = KisResourceServerProvider::instance()->paintOpPresetServer()->resource(QString(), QString(), presetName);
    if (!preset) return;
    // through the paintop box, as Krita's brush panel does: set only as the brush in use, one of another engine
    // kept the last engine's settings in the editors
    if (KisPaintopBox *box = view->paintOpBox()) {
        box->resourceSelected(preset);
    } else {
        resources->setPaintOpPreset(preset);
    }
}

bool KisStudioBrushPicker::isReplaced(const QString &file)
{
    // the originals packaging/skissa-brushes.py copies without changing them
    static const QSet<QString> originals{
        QStringLiteral("b)_Basic-1.kpp"), QStringLiteral("b)_Basic-2_Opacity.kpp"), QStringLiteral("b)_Basic-3_Flow.kpp"),
        QStringLiteral("b)_Basic-5_Size_default.kpp"), QStringLiteral("b)_Airbrush_Soft.kpp"), QStringLiteral("k)_Blender_Basic.kpp"),
        QStringLiteral("k)_Blender_Blur.kpp"), QStringLiteral("t)_Shapes_Fill.kpp"), QStringLiteral("v)_Clone_Tool.kpp"),
        QStringLiteral("rbr) Charred.kpp"), QStringLiteral("c)_Pencil_1_Sketch_(mypaint).myb"),
    };
    return originals.contains(QFileInfo(file).fileName());
}

QString KisStudioBrushPicker::title(const QString &presetName)
{
    static const QRegularExpression sortPrefix(QStringLiteral("^[a-z]\\)\\s+"));
    return QString(presetName).remove(sortPrefix);
}

bool KisStudioBrushPicker::paintToolActive()
{
    static const QStringList tools = {
        QStringLiteral("KritaShape/KisToolBrush"), QStringLiteral("KritaShape/KisToolDyna"),
        QStringLiteral("KritaShape/KisToolMultiBrush"), QStringLiteral("KritaShape/KisToolLine"),
    };
    return tools.contains(KisStudioTools::activeToolId());
}

QStringList KisStudioBrushPicker::yourBrushes()
{
    return pinnedIds(brushSource());
}
