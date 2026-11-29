/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisBrushKinds.h"

#include <QHash>
#include <QRegularExpression>

#include <tuple>

#include <klocalizedstring.h>

#include <KisResourceModel.h>
#include <KisResourceOrder.h>
#include <KisResourceTypes.h>
#include <KisTagModel.h>
#include <KisTagResourceModel.h>

#include "KisStudioBrushPicker.h"
#include "KisStudioFind.h"
#include "kis_config.h"

namespace
{
/// Krita's and Rakurri's sorting prefixes, and Skissa's own brushes
const QHash<QString, QString> &byPrefix()
{
    static const QHash<QString, QString> prefixes = {
        {"a", "eraser"}, {"b", "basic"}, {"c", "pencil"}, {"d", "ink"}, {"e", "marker"}, {"f", "paint"}, {"g", "dry"},
        {"h", "chalk"}, {"i", "paint"}, {"j", "watercolor"}, {"k", "blend"}, {"l", "light"}, {"t", "shape"},
        {"u", "pixel"}, {"v", "texture"}, {"w", "texture"}, {"y", "texture"}, {"z", "stamp"},
        {"rai", "airbrush"}, {"rbl", "blend"}, {"rbp", "texture"}, {"rbr", "paint"}, {"rbs", "blend"}, {"rbt", "texture"},
        {"rbw", "light"}, {"rch", "chalk"}, {"rcr", "chalk"}, {"rdi", "paint"}, {"rfi", "basic"}, {"rfo", "nature"},
        {"rfr", "nature"}, {"rgu", "shape"}, {"rin", "ink"}, {"rkn", "paint"}, {"rpc", "pencil"}, {"rpe", "pencil"},
        {"rps", "pencil"}, {"rsa", "paint"}, {"rsc", "paint"}, {"rsf", "light"}, {"rsl", "distort"}, {"rsm", "nature"},
        {"rsp", "texture"}, {"rst", "texture"}, {"rsx", "light"}, {"rwa", "watercolor"}, {"rxb", "pixel"},
        {"rxd", "pixel"}, {"rxl", "distort"},
    };
    return prefixes;
}

/// Brushes whose names say nothing of their kind (Skissa's own, and ones given a short name)
const QHash<QString, QString> &byName()
{
    static const QHash<QString, QString> names = {
        {"round", "basic"}, {"size", "basic"}, {"opacity", "basic"}, {"flow", "basic"}, {"fill", "basic"},
        {"rough", "basic"}, {"clone", "basic"}, {"soft", "airbrush"}, {"haze", "airbrush"}, {"cotton", "blend"},
        {"sea breeze", "blend"}, {"rusty", "paint"}, {"drybreeze", "paint"}, {"softbreeze", "paint"},
        {"fine brush", "ink"}, {"g-pen", "ink"}, {"palette knife", "paint"}, {"roller", "paint"}, {"creases", "dry"},
        {"fringe", "watercolor"}, {"hard wash", "watercolor"}, {"dodge", "light"}, {"burn", "light"},
        {"shade", "light"}, {"recolor", "light"}, {"sharpen", "light"}, {"stardust", "light"}, {"fabric", "texture"},
        {"clouds", "nature"}, {"graphite", "pencil"}, {"soft graphite", "pencil"},
    };
    return names;
}

/// Words that put a brush in a kind, whatever its prefix
const QVector<QPair<QRegularExpression, QString>> &byWord()
{
    static const QVector<QPair<QRegularExpression, QString>> words = [] {
        QVector<QPair<QRegularExpression, QString>> list;
        auto add = [&list](const char *pattern, const char *kind) {
            list.append({QRegularExpression(QString::fromLatin1(pattern), QRegularExpression::CaseInsensitiveOption), QString::fromLatin1(kind)});
        };
        add("blend|smudge|smear|blur|mix", "blend");
        add("eraser", "eraser");
        add("pencil|graphite|sketch", "pencil");
        add("\\bink|liner|\\bpen\\b|g-pen", "ink");
        add("airbrush", "airbrush");
        add("chalk|charcoal|pastel", "chalk");
        add("water|wash", "watercolor");
        add("bristle|knife|oil|wet ", "paint");
        add("pixel|dither", "pixel");
        add("leaf|leaves|grass|fur\\b|hair|smoke|cloud|tree|petal|floof", "nature");
        add("texture|noise|spray|splat|grain", "texture");
        add("glow|light|sparkle|star|glitter|bokeh|prism", "light");
        add("marker", "marker");
        return list;
    }();
    return words;
}

QString shown(const QString &name)
{
    return QString(name).replace(QLatin1Char('_'), QLatin1Char(' '));
}

/// Every brush's name, and whether it is hidden
QVector<QPair<QString, bool>> allBrushes()
{
    KisResourceModel model(ResourceType::PaintOpPresets);
    model.setResourceFilter(KisResourceModel::ShowAllResources);
    QVector<QPair<QString, bool>> brushes;
    for (int row = 0; row < model.rowCount(); row++) {
        const QModelIndex index = model.index(row, 0);
        brushes.append({index.data(Qt::UserRole + KisAbstractResourceModel::Name).toString(),
                        !index.data(Qt::UserRole + KisAbstractResourceModel::ResourceActive).toBool()});
    }
    return brushes;
}
} // namespace

QVector<QPair<QString, QString>> KisBrushKinds::kinds()
{
    return {
        {"kind:basic", i18nc("a kind of brush", "Basic")},
        {"kind:blend", i18nc("a kind of brush", "Blend")},
        {"kind:paint", i18nc("a kind of brush: bristles, knives, wet paint", "Paint")},
        {"kind:pencil", i18nc("a kind of brush", "Pencil")},
        {"kind:ink", i18nc("a kind of brush", "Ink")},
        {"kind:airbrush", i18nc("a kind of brush", "Airbrush")},
        {"kind:chalk", i18nc("a kind of brush: chalk, charcoal, pastel", "Chalk")},
        {"kind:dry", i18nc("a kind of brush: dry, broken strokes", "Dry")},
        {"kind:watercolor", i18nc("a kind of brush", "Watercolor")},
        {"kind:marker", i18nc("a kind of brush", "Marker")},
        {"kind:texture", i18nc("a kind of brush", "Texture")},
        {"kind:nature", i18nc("a kind of brush: leaves, grass, fur, smoke", "Nature")},
        {"kind:light", i18nc("a kind of brush: glow, sparkles, dodge and burn", "Light")},
        {"kind:pixel", i18nc("a kind of brush", "Pixel")},
        {"kind:shape", i18nc("a kind of brush", "Shape")},
        {"kind:distort", i18nc("a kind of brush: pushes, grows or turns the paint", "Distort")},
        {"kind:stamp", i18nc("a kind of brush", "Stamp")},
        {"kind:eraser", i18nc("a kind of brush", "Eraser")},
    };
}

QStringList KisBrushKinds::kindsOf(const QString &name)
{
    const QString text = shown(name);
    QStringList found;
    auto add = [&found](const QString &kind) {
        const QString key = QStringLiteral("kind:") + kind;
        if (!found.contains(key)) found << key;
    };
    static const QRegularExpression prefix(QStringLiteral("^([a-z]{1,3})\\)\\s*"));
    const QRegularExpressionMatch match = prefix.match(text);
    if (match.hasMatch()) {
        const QString kind = byPrefix().value(match.captured(1));
        if (!kind.isEmpty()) add(kind);
    }
    const QString bare = match.hasMatch() ? text.mid(match.capturedLength()) : text;
    const QString named = byName().value(bare.trimmed().toLower());
    if (!named.isEmpty()) add(named);
    for (const auto &word : byWord()) {
        if (word.first.match(bare).hasMatch()) add(word.second);
    }
    return found;
}

QSet<QString> KisBrushKinds::brushes(const QString &key)
{
    QSet<QString> names;
    for (const auto &brush : allBrushes()) {
        if (kindsOf(brush.first).contains(key)) names.insert(brush.first);
    }
    return names;
}

QStringList KisBrushKinds::byUsefulness(const QSet<QString> &names)
{
    // used lately, then by how often (Find's count, fading over a month)
    const QStringList recent = KisStudioBrushPicker::recentBrushes();
    QHash<QString, qreal> uses;
    const QString prefix = QStringLiteral("brush:");
    Q_FOREACH (const QString &line, KisConfig(true).readEntry<QStringList>(QStringLiteral("StudioFindUsage"))) {
        if (!line.startsWith(prefix)) continue;
        const QString key = line.section(QLatin1Char('|'), 0, 0);
        uses.insert(key.mid(prefix.size()), KisStudioFind::usesOf(key));
    }
    // in the user's tags or set
    QSet<QString> theirs;
    {
        KisTagModel tags(ResourceType::PaintOpPresets);
        QVector<KisTagSP> userTags;
        for (int row = 0; row < tags.rowCount(); row++) {
            const KisTagSP tag = tags.tagForIndex(tags.index(row, 0));
            if (tag && tag->id() >= 0 && tag->active()) userTags << tag;
        }
        if (!userTags.isEmpty()) {
            KisTagResourceModel inTags(ResourceType::PaintOpPresets);
            inTags.setTagsFilter(userTags);
            for (int row = 0; row < inTags.rowCount(); row++) {
                theirs.insert(inTags.data(inTags.index(row, 0), Qt::UserRole + KisAbstractResourceModel::Name).toString());
            }
        }
    }
    QSet<QString> hidden;
    for (const auto &brush : allBrushes()) {
        if (brush.second) hidden.insert(brush.first);
    }
    QStringList ordered(names.begin(), names.end());
    auto rank = [&](const QString &name) {
        const int at = recent.indexOf(name);
        return std::make_tuple(hidden.contains(name), at < 0 ? INT_MAX : at, -uses.value(name), !theirs.contains(name), shown(name).toLower());
    };
    std::sort(ordered.begin(), ordered.end(), [&rank](const QString &a, const QString &b) { return rank(a) < rank(b); });
    return ordered;
}
