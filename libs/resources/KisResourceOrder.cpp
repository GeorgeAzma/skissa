/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: LGPL-2.0-or-later
 */
#include "KisResourceOrder.h"

#include <KConfigGroup>
#include <KSharedConfig>
#include <klocalizedstring.h>

#include "KisTagModel.h"

namespace
{

const QChar separator = QLatin1Char('\t');

std::function<void(const QString &, const QStringList &)> &writerFunction()
{
    static std::function<void(const QString &, const QStringList &)> writer;
    return writer;
}

QStringList readList(const QString &key)
{
    return KSharedConfig::openConfig()->group(QString()).readEntry(key, QStringList());
}

void writeList(const QString &key, const QStringList &items)
{
    if (writerFunction()) {
        writerFunction()(key, items);
    } else {
        KConfigGroup group = KSharedConfig::openConfig()->group(QString());
        if (items.isEmpty()) group.deleteEntry(key);
        else group.writeEntry(key, items);
    }
    KisResourceOrder::noteChanged();
}

} // namespace

const QString KisResourceOrder::tagsKey = QStringLiteral("StudioTagOrder");
const QString KisResourceOrder::resourcesKey = QStringLiteral("StudioTagResourceOrder");
const QString KisResourceOrder::allNameKey = QStringLiteral("StudioAllTagName");
const QString KisResourceOrder::itemsKey = QStringLiteral("StudioTagItems");

KisResourceOrder *KisResourceOrder::instance()
{
    static KisResourceOrder *order = new KisResourceOrder();
    return order;
}

QStringList KisResourceOrder::tags(const QString &type)
{
    const QString prefix = type + separator;
    QStringList urls;
    Q_FOREACH (const QString &item, readList(tagsKey)) {
        if (item.startsWith(prefix)) urls << item.mid(prefix.size());
    }
    return urls;
}

void KisResourceOrder::setTags(const QString &type, const QStringList &urls)
{
    const QString prefix = type + separator;
    QStringList items;
    Q_FOREACH (const QString &item, readList(tagsKey)) {
        if (!item.startsWith(prefix)) items << item;
    }
    Q_FOREACH (const QString &url, urls) items << prefix + url;
    writeList(tagsKey, items);
}

namespace
{
/// The part of the list \p key kept for tag \p tagUrl
QStringList readTag(const QString &key, const QString &type, const QString &tagUrl)
{
    const QString prefix = type + separator + tagUrl + separator;
    QStringList names;
    Q_FOREACH (const QString &item, readList(key)) {
        if (item.startsWith(prefix)) names << item.mid(prefix.size());
    }
    return names;
}

void writeTag(const QString &key, const QString &type, const QString &tagUrl, const QStringList &names)
{
    const QString prefix = type + separator + tagUrl + separator;
    QStringList items;
    Q_FOREACH (const QString &item, readList(key)) {
        if (!item.startsWith(prefix)) items << item;
    }
    Q_FOREACH (const QString &name, names) items << prefix + name;
    writeList(key, items);
}
} // namespace

QStringList KisResourceOrder::inTag(const QString &type, const QString &tagUrl)
{
    return readTag(resourcesKey, type, tagUrl);
}

void KisResourceOrder::setInTag(const QString &type, const QString &tagUrl, const QStringList &fileNames)
{
    writeTag(resourcesKey, type, tagUrl, fileNames);
}

QStringList KisResourceOrder::itemsInTag(const QString &type, const QString &tagUrl)
{
    return readTag(itemsKey, type, tagUrl);
}

void KisResourceOrder::setItemsInTag(const QString &type, const QString &tagUrl, const QStringList &keys)
{
    writeTag(itemsKey, type, tagUrl, keys);
}

void KisResourceOrder::followTagRename(const QString &type, const QString &before, const QString &after)
{
    if (before == after) return;
    auto follow = [&](QStringList urls) {
        urls.removeAll(after);
        const int at = urls.indexOf(before);
        if (at >= 0) urls[at] = after;
        return urls;
    };
    if (tags(type).contains(before)) setTags(type, follow(tags(type)));
    if (foldedTags(type).contains(before)) setFoldedTags(type, follow(foldedTags(type)));
    const QStringList files = inTag(type, before);
    if (!files.isEmpty()) setInTag(type, after, files);
    const QStringList keys = itemsInTag(type, before);
    if (!keys.isEmpty()) {
        setItemsInTag(type, after, keys);
        setItemsInTag(type, before, {});
    }
}

namespace
{
/// Kept as the order of a tag no resource can have
const QString putAwayUrl = QStringLiteral("skissa:put-away");
} // namespace

QStringList KisResourceOrder::putAway(const QString &type)
{
    return inTag(type, putAwayUrl);
}

void KisResourceOrder::setPutAway(const QString &type, const QStringList &fileNames)
{
    setInTag(type, putAwayUrl, fileNames);
}

QStringList KisResourceOrder::foldedTags(const QString &type)
{
    return inTag(type, QStringLiteral("skissa:folded-tags"));
}

void KisResourceOrder::setFoldedTags(const QString &type, const QStringList &urls)
{
    setInTag(type, QStringLiteral("skissa:folded-tags"), urls);
}

void KisResourceOrder::followRename(const QString &type, const QString &before, const QString &after)
{
    if (before != after) followRenames(type, {{before, after}});
}

void KisResourceOrder::followRenames(const QString &type, const QHash<QString, QString> &renamed)
{
    if (renamed.isEmpty()) return;
    QStringList urls = tags(type);
    urls << KisAllTagsModel::urlAll() << putAwayUrl;
    Q_FOREACH (const QString &url, urls) {
        QStringList files = inTag(type, url);
        bool changed = false;
        for (QString &file : files) {
            const auto after = renamed.constFind(file);
            if (after == renamed.constEnd()) continue;
            file = after.value();
            changed = true;
        }
        if (changed) setInTag(type, url, files);
    }
}

QString KisResourceOrder::allName()
{
    const QStringList name = readList(allNameKey);
    return name.isEmpty() || name.first().isEmpty() ? i18nc("the tag holding every resource", "All") : name.first();
}

void KisResourceOrder::setAllName(const QString &name)
{
    writeList(allNameKey, name.trimmed().isEmpty() ? QStringList() : QStringList(name.trimmed()));
}

void KisResourceOrder::setWriter(const std::function<void(const QString &, const QStringList &)> &writer)
{
    writerFunction() = writer;
}

void KisResourceOrder::noteChanged()
{
    Q_EMIT instance()->changed();
}
