/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioEffectsPicker.h"

#include "KisEffectPanels.h"

#include <cmath>

#include <kis_default_bounds.h>

#include <QCache>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QMutex>
#include <QMutexLocker>
#include <QPainter>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <QtConcurrent>

#include <atomic>

#include <KisGlobalResourcesInterface.h>
#include <KoColorSpaceRegistry.h>
#include <KConfigGroup>
#include <KSharedConfig>
#include <klocalizedstring.h>

#include "KisMainWindow.h"
#include "KisRetiredEffects.h"
#include "KisStudioFind.h"
#include "KisStudioLayerStyles.h"
#include <kis_layer.h>
#include "KisViewManager.h"
#include "filter/kis_filter.h"
#include "filter/kis_filter_category_ids.h"
#include "filter/kis_filter_configuration.h"
#include "filter/kis_filter_registry.h"
#include "kis_config.h"
#include "kis_filter_manager.h"
#include "KisModernStyle.h"
#include "kis_icon_utils.h"
#include "kis_image.h"
#include "kis_node.h"
#include "kis_paint_device.h"
#include <kis_selection.h>
#include <KisLanczos.h>

/// Tile thumbnails, rendered in worker threads from a small copy of the image
struct KisStudioEffectThumbnails {
    QImage base;                        ///< the image without effect, set before the workers start
    /// How much smaller than the image the base is, as a level of detail: effects scale their sizes by it
    int levelOfDetail {0};
    QMutex mutex;
    QHash<QString, QImage> made;        ///< written by the workers, guarded by the mutex
    std::atomic<bool> cancelled {false};
    std::atomic<bool> finished {false};
    QHash<QString, QImage> shown;       ///< collected from \c made, GUI thread only
};

namespace {

using Group = KisStudioPicker::Group;

const QString recentKey = QStringLiteral("StudioRecentEffects");
constexpr int recentKept = 8;
/// The picture size of a default tile (see KisStudioPicker)
const QSize thumbnailSize(112, 64);

const QString patchId = QStringLiteral("patch");

QStringList defaultEffects()
{
    return {
        QStringLiteral("skissa_color"), QStringLiteral("gaussian blur"), QStringLiteral("skissa_detail"), QStringLiteral("skissa_smooth"),
        QStringLiteral("motion blur"), QStringLiteral("gaussianhighpass"), QStringLiteral("skissa_ink"), QStringLiteral("skissa_replace"),
    };
}

/// Effect groups by purpose, in display order
QVector<QPair<QString, QString>> groupTitles()
{
    return {
        {QStringLiteral("soften"), i18nc("effect group", "Soften")},
        {QStringLiteral("sharpen"), i18nc("effect group", "Sharpen and clean up")},
        {QStringLiteral("tone"), i18nc("effect group", "Light and tone")},
        {QStringLiteral("color"), i18nc("effect group", "Color")},
        {QStringLiteral("stylize"), i18nc("effect group", "Stylize")},
        {QStringLiteral("distort"), i18nc("effect group", "Distort")},
        {QStringLiteral("edges"), i18nc("effect group", "Edges and relief")},
        {QStringLiteral("other"), i18nc("effect group", "Other")},
    };
}

/// The group of an effect: by purpose, or by its menu category if not listed
QString groupOf(const QString &id)
{
    static const QHash<QString, QString> byId = {
        {QStringLiteral("skissa_smooth"), QStringLiteral("sharpen")},
        {QStringLiteral("skissa_detail"), QStringLiteral("sharpen")},
        {patchId, QStringLiteral("sharpen")},
        {QStringLiteral("blur"), QStringLiteral("soften")},
        {QStringLiteral("gaussian blur"), QStringLiteral("soften")},
        {QStringLiteral("lens blur"), QStringLiteral("soften")},
        {QStringLiteral("skissa_focus"), QStringLiteral("soften")},
        {QStringLiteral("motion blur"), QStringLiteral("soften")},
        {QStringLiteral("skissa_radial"), QStringLiteral("soften")},
        {QStringLiteral("unsharp"), QStringLiteral("sharpen")},
        {QStringLiteral("sharpen"), QStringLiteral("sharpen")},
        {QStringLiteral("gaussianhighpass"), QStringLiteral("sharpen")},
        {QStringLiteral("mean removal"), QStringLiteral("sharpen")},
        {QStringLiteral("gaussiannoisereducer"), QStringLiteral("sharpen")},
        {QStringLiteral("waveletnoisereducer"), QStringLiteral("sharpen")},
        {QStringLiteral("levels"), QStringLiteral("tone")},
        {QStringLiteral("brightnesscontrast"), QStringLiteral("tone")},
        {QStringLiteral("perchannel"), QStringLiteral("tone")},
        {QStringLiteral("autocontrast"), QStringLiteral("tone")},
        {QStringLiteral("normalize"), QStringLiteral("tone")},
        {QStringLiteral("dodge"), QStringLiteral("tone")},
        {QStringLiteral("burn"), QStringLiteral("tone")},
        {QStringLiteral("threshold"), QStringLiteral("tone")},
        {QStringLiteral("skissa_color"), QStringLiteral("color")},
        {QStringLiteral("hsvadjustment"), QStringLiteral("color")},
        {QStringLiteral("colorbalance"), QStringLiteral("color")},
        {QStringLiteral("crosschannel"), QStringLiteral("color")},
        {QStringLiteral("desaturate"), QStringLiteral("color")},
        {QStringLiteral("invert"), QStringLiteral("color")},
        {QStringLiteral("gradientmap"), QStringLiteral("color")},
        {QStringLiteral("skissa_replace"), QStringLiteral("color")},
        {QStringLiteral("asc-cdl"), QStringLiteral("color")},
        {QStringLiteral("colortransfer"), QStringLiteral("color")},
        {QStringLiteral("fastcoloroverlay"), QStringLiteral("color")},
        {QStringLiteral("maximize"), QStringLiteral("color")},
        {QStringLiteral("minimize"), QStringLiteral("color")},
        {QStringLiteral("palettize"), QStringLiteral("color")},
        {QStringLiteral("indexcolors"), QStringLiteral("color")},
        {QStringLiteral("posterize"), QStringLiteral("stylize")},
        {QStringLiteral("pixelize"), QStringLiteral("stylize")},
        {QStringLiteral("oilpaint"), QStringLiteral("stylize")},
        {QStringLiteral("halftone"), QStringLiteral("stylize")},
        {QStringLiteral("smalltiles"), QStringLiteral("stylize")},
        {QStringLiteral("skissa_grain"), QStringLiteral("stylize")},
        {QStringLiteral("skissa_noise"), QStringLiteral("stylize")},
        {QStringLiteral("skissa_lens"), QStringLiteral("stylize")},
        {QStringLiteral("skissa_ink"), QStringLiteral("stylize")},
        {QStringLiteral("skissa_shape"), QStringLiteral("stylize")},
        {QStringLiteral("skissa_distance"), QStringLiteral("stylize")},
        {QStringLiteral("skissa_paint"), QStringLiteral("stylize")},
        {QStringLiteral("skissa_light"), QStringLiteral("stylize")},
        {QStringLiteral("skissa_fewer_colors"), QStringLiteral("stylize")},
        {QStringLiteral("randompick"), QStringLiteral("stylize")},
        {QStringLiteral("noise"), QStringLiteral("stylize")},
        {QStringLiteral("roundcorners"), QStringLiteral("stylize")},
        {QStringLiteral("wave"), QStringLiteral("distort")},
        {QStringLiteral("raindrops"), QStringLiteral("distort")},
        {QStringLiteral("edge detection"), QStringLiteral("edges")},
        {QStringLiteral("phongbumpmap"), QStringLiteral("edges")},
    };
    if (KisStudioLayerStyles::kindOf(id) >= 0) return QStringLiteral("stylize");
    const auto it = byId.constFind(id);
    if (it != byId.constEnd()) {
        return *it;
    }
    KisFilterSP filter = KisFilterRegistry::instance()->value(id);
    const QString category = filter ? filter->menuCategory().id() : QString();
    if (category == FiltersCategoryBlurId.id()) return QStringLiteral("soften");
    if (category == FiltersCategoryEnhanceId.id()) return QStringLiteral("sharpen");
    if (category == FiltersCategoryAdjustId.id()) return QStringLiteral("tone");
    if (category == FiltersCategoryColorId.id()) return QStringLiteral("color");
    if (category == FiltersCategoryArtisticId.id()) return QStringLiteral("stylize");
    if (category == FiltersCategoryEdgeDetectionId.id() || category == FiltersCategoryEmbossId.id()) return QStringLiteral("edges");
    if (category == FiltersCategoryMapId.id()) return QStringLiteral("distort");
    return QStringLiteral("other");
}

/// A thumbnail's bounds, at the level of detail its size is to the image
class ThumbnailBounds : public KisDefaultBounds
{
public:
    ThumbnailBounds(const QRect &rect, int levelOfDetail)
        : m_rect(rect)
        , m_levelOfDetail(levelOfDetail)
    {
    }

    QRect bounds() const override
    {
        return m_rect;
    }

    int currentLevelOfDetail() const override
    {
        return m_levelOfDetail;
    }

private:
    QRect m_rect;
    int m_levelOfDetail;
};

/// The image cropped to the tile shape, or the sample picture if the image is blank; \p levelOfDetail is how much smaller it is
QImage basePicture(KisViewManager *view, const QSize &size, int *levelOfDetail)
{
    QImage picture;
    *levelOfDetail = 0;
    KisImageSP image = view ? view->image() : nullptr;
    if (image && image->projection()) {
        const QImage whole = image->projection()->createThumbnail(size.width() * 2, size.height() * 2, Qt::KeepAspectRatio);
        if (!whole.isNull()) {
            const QImage covering = KisLanczos::scaled(whole, size, Qt::KeepAspectRatioByExpanding);
            // a blur of 20 px on the image is one of about 1 px on a thumbnail 20 times smaller
            const qreal scale = qreal(covering.width()) / qMax(1, image->width());
            *levelOfDetail = qBound(0, qRound(std::log2(1.0 / qMax(scale, 0.0001))), 10);
            picture = covering.copy((covering.width() - size.width()) / 2, (covering.height() - size.height()) / 2,
                                    size.width(), size.height());
        }
    }
    if (picture.isNull() || KisStudioPicker::isFlat(picture) || KisEffectPanels::showsLittle(picture)) {
        picture = KisStudioPicker::samplePicture(size);
        *levelOfDetail = 0;
    }
    return picture.convertToFormat(QImage::Format_ARGB32);
}

/// Favorites that were Krita's effects which Skissa's do now become those; those left out go
void replaceRetiredFavorites(const QString &key)
{
    if (!KSharedConfig::openConfig()->group(QString()).hasKey(key)) return;
    const QStringList pinned = KisConfig(true).readEntry<QStringList>(key, QStringList());
    QStringList kept;
    Q_FOREACH (const QString &id, pinned) {
        if (KisRetiredEffects::isLeftOut(id)) continue;
        kept << (KisRetiredEffects::isRetired(id) ? KisRetiredEffects::coveredBy(id) : id);
    }
    kept.removeDuplicates();
    if (kept != pinned) KisConfig(false).writeEntry(key, kept);
}

KisStudioPicker::Source effectsSource(KisMainWindow *mainWindow, std::shared_ptr<KisStudioEffectThumbnails> thumbnails)
{
    // the effects Find can run, with their titles and aliases
    struct Info {
        QString title;
        QStringList aliases;
    };
    auto infos = std::make_shared<QHash<QString, Info>>();
    QStringList ids;
    KisStudioFind *find = mainWindow->studioFind();
    Q_FOREACH (const QString &id, KisFilterRegistry::instance()->keys()) {
        KisStudioFind::Item item;
        if (find && find->item(QStringLiteral("effect:") + id, &item)) {
            infos->insert(id, {item.title, item.aliases});
            ids << id;
        }
    }
    // painting over a spot to have it filled from around it: a brush, found where one looks to repair a picture
    KisStudioFind::Item patch;
    if (find && find->item(QStringLiteral("effect:") + patchId, &patch)) {
        infos->insert(patchId, {i18nc("an effect: paint over a spot to fill it from around it", "Patch"), patch.aliases});
        ids << patchId;
    }
    Q_FOREACH (const QString &id, KisStudioLayerStyles::effectIds()) {
        KisStudioFind::Item item;
        if (find && find->item(QStringLiteral("effect:") + id, &item)) {
            infos->insert(id, {item.title, item.aliases});
            ids << id;
        }
    }
    std::sort(ids.begin(), ids.end(), [infos](const QString &a, const QString &b) {
        return infos->value(a).title.localeAwareCompare(infos->value(b).title) < 0;
    });

    KisStudioPicker::Source source;
    source.pinnedKey = QStringLiteral("StudioEffects");
    // dragged out onto the canvas or a layer, it opens there
    source.dragKey = QStringLiteral("effect:");
    replaceRetiredFavorites(source.pinnedKey);
    source.initialPinned = defaultEffects;
    source.groupsKey = QStringLiteral("StudioEffectGroups");
    source.allIds = [ids]() { return ids; };
    source.otherGroups = [ids](const QStringList &pinned) {
        QVector<Group> groups;
        Q_FOREACH (const auto &title, groupTitles()) {
            Group group{title.second, {}};
            Q_FOREACH (const QString &id, ids) {
                if (!pinned.contains(id) && groupOf(id) == title.first) group.ids << id;
            }
            if (!group.ids.isEmpty()) groups << group;
        }
        return groups;
    };
    source.name = [infos](const QString &id) { return infos->value(id).title; };
    source.aliases = [infos](const QString &id) { return infos->value(id).aliases; };
    const QIcon patchIcon = patch.icon;
    source.paintPreview = [thumbnails, patchIcon](QPainter &painter, const QRect &rect, const QString &id) {
        if (id == patchId) {
            painter.drawImage(rect, thumbnails->base);
            const int side = qMin(rect.width(), rect.height()) / 2;
            QRect spot(0, 0, side, side);
            spot.moveCenter(rect.center());
            painter.save();
            painter.setRenderHint(QPainter::Antialiasing, true);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(0, 0, 0, 130));
            painter.drawPath(KisModernStyle::squircle(QRectF(spot).adjusted(-4, -4, 4, 4), KisModernStyle::tileRadius));
            painter.restore();
            patchIcon.paint(&painter, spot);
            return;
        }
        const QImage picture = thumbnails->shown.value(id);
        if (!picture.isNull()) {
            painter.drawImage(rect, picture);
        } else {
            // not rendered yet: show the plain picture, faded
            painter.fillRect(rect, QColor(128, 128, 128, 40));
            painter.setOpacity(painter.opacity() * 0.3);
            painter.drawImage(rect, thumbnails->base);
        }
    };
    source.recent = []() { return KisConfig(true).readEntry<QStringList>(recentKey, QStringList()); };
    source.tiles = true;
    source.onceEach = true;
    // don't preview every tile the pointer passes over
    source.previewDelay = 150;
    source.yoursTitle = i18nc("effect group", "Favorites");
    source.searchPlaceholder = i18nc("@info:placeholder", "Search %1 effects", ids.size());
    return source;
}

struct Job {
    QString id;
    KisFilterSP filter;
    KisFilterConfigurationSP config;
    /// The picture and the settings, which make the same tile every time
    QByteArray key;
};

/// Tiles made before, kept across openings while they fit (cost in KiB)
struct MadeBefore {
    QMutex lock;
    QCache<QByteArray, QImage> pictures {32 * 1024};
};

MadeBefore &madeBefore()
{
    static MadeBefore made;
    return made;
}

/// What a tile's picture is made from: \p base's pixels at \p levelOfDetail
QByteArray keyOf(const QImage &base, int levelOfDetail)
{
    QCryptographicHash hash(QCryptographicHash::Md5);
    hash.addData(reinterpret_cast<const char *>(base.constBits()), int(base.sizeInBytes()));
    return hash.result() + QByteArray::number(base.width()) + 'x' + QByteArray::number(base.height()) + '@'
        + QByteArray::number(levelOfDetail);
}

} // namespace

struct KisStudioEffectsPicker::Private
{
    KisMainWindow *mainWindow {nullptr};
    std::shared_ptr<KisStudioEffectThumbnails> thumbnails;
    QTimer collect;
    /// Whether the running filter stroke is this picker's preview rather than an effect being adjusted
    bool previewing {false};

    void previewOnCanvas(const QString &id);
};

KisStudioEffectsPicker::KisStudioEffectsPicker(KisMainWindow *mainWindow)
    : KisStudioEffectsPicker(mainWindow, std::make_shared<KisStudioEffectThumbnails>())
{
}

KisStudioEffectsPicker::KisStudioEffectsPicker(KisMainWindow *mainWindow, std::shared_ptr<KisStudioEffectThumbnails> thumbnails)
    : KisStudioPicker(effectsSource(mainWindow, thumbnails), QString(), QSet<QString>(), mainWindow)
    , d(new Private)
{
    d->mainWindow = mainWindow;
    d->thumbnails = thumbnails;
    thumbnails->base = basePicture(mainWindow->viewManager(), thumbnailSize * mainWindow->devicePixelRatioF(), &thumbnails->levelOfDetail);

    // the layer's styles as they would look on it
    KisLayerSP styled = mainWindow->viewManager() ? mainWindow->viewManager()->activeLayer() : KisLayerSP();
    Q_FOREACH (const QString &id, KisStudioLayerStyles::effectIds()) {
        const QImage picture = KisStudioLayerStyles::preview(styled, KisStudioLayerStyles::kindOf(id), thumbnailSize);
        if (!picture.isNull()) thumbnails->shown.insert(id, picture);
    }

    // render the tiles in the order they are likely to be seen
    const Source &source = pickerSource();
    QStringList order = pinnedIds(source) + source.recent() + source.allIds();
    order.removeDuplicates();
    QVector<Job> jobs;
    KisViewManager *view = mainWindow->viewManager();
    const KisPaintDeviceSP layer = view && view->activeNode() ? view->activeNode()->paintDevice() : KisPaintDeviceSP();
    const QByteArray baseKey = keyOf(thumbnails->base, thumbnails->levelOfDetail);
    Q_FOREACH (const QString &id, order) {
        KisFilterSP filter = KisFilterRegistry::instance()->value(id);
        // as the effect would open on this layer: with the settings it was last applied with
        KisFilterConfigurationSP config = filter ? KisFilterManager::lastUsedConfiguration(filter, layer) : nullptr;
        if (!config) continue;
        const QByteArray key = baseKey + '\n' + id.toUtf8() + '\n' + config->toXML().toUtf8();
        {
            QMutexLocker locker(&madeBefore().lock);
            if (const QImage *picture = madeBefore().pictures.object(key)) {
                thumbnails->shown.insert(id, *picture);
                continue;
            }
        }
        // snapshot the resources: the worker threads must not access them themselves
        jobs << Job{id, filter, config->cloneWithResourcesSnapshot(), key};
    }
    // several at once, each taking the next tile in order, in threads of their own: in Qt's shared pool they would hold up
    // everything else run there (the time-lapse's frames, the start page's pictures) until the last tile
    static QThreadPool *pool = []() {
        auto *threads = new QThreadPool(qApp);
        threads->setMaxThreadCount(qMax(1, QThread::idealThreadCount() - 1));
        return threads;
    }();
    const int workers = qMin(pool->maxThreadCount(), jobs.size());
    auto next = std::make_shared<std::atomic<int>>(0);
    auto running = std::make_shared<std::atomic<int>>(workers);
    if (!workers) thumbnails->finished = true;
    for (int worker = 0; worker < workers; worker++) {
        (void)QtConcurrent::run(pool, [thumbnails, jobs, next, running]() {
            const QImage base = thumbnails->base;
            const QRect rect(QPoint(0, 0), base.size());
            for (int i = (*next)++; i < jobs.size() && !thumbnails->cancelled; i = (*next)++) {
                const Job &job = jobs[i];
                KisPaintDeviceSP device = new KisPaintDevice(KoColorSpaceRegistry::instance()->rgb8());
                device->setDefaultBounds(new ThumbnailBounds(rect, thumbnails->levelOfDetail));
                device->convertFromQImage(base, nullptr);
                // into a device of its own, as Krita's effects run: in place, a convolution (Emboss) reads pixels it
                // has already changed and draws stripes
                KisPaintDeviceSP result = new KisPaintDevice(*device);
                job.filter->process(device, result, KisSelectionSP(), rect, job.config);
                const QImage picture = result->convertToQImage(nullptr, rect.x(), rect.y(), rect.width(), rect.height());
                {
                    QMutexLocker locker(&madeBefore().lock);
                    madeBefore().pictures.insert(job.key, new QImage(picture), qMax(1, int(picture.sizeInBytes() / 1024)));
                }
                QMutexLocker locker(&thumbnails->mutex);
                thumbnails->made.insert(job.id, picture);
            }
            if (--*running == 0) thumbnails->finished = true;
        });
    }

    d->collect.setInterval(80);
    connect(&d->collect, &QTimer::timeout, this, [this]() {
        // read before collecting, so that once finished, everything made is collected below
        const bool finished = d->thumbnails->finished;
        QHash<QString, QImage> made;
        {
            QMutexLocker locker(&d->thumbnails->mutex);
            made.swap(d->thumbnails->made);
        }
        for (auto it = made.constBegin(); it != made.constEnd(); ++it) {
            d->thumbnails->shown.insert(it.key(), it.value());
        }
        if (!made.isEmpty()) updatePreviews();
        if (finished) d->collect.stop();
    });
    d->collect.start();

    connect(this, &KisStudioPicker::sigPreview, this, [this](const QString &id) { d->previewOnCanvas(id); });
    connect(this, &KisStudioPicker::sigPicked, this, [mainWindow](const QString &id) {
        // an effect can't run on this layer: say why rather than do nothing
        KisViewManager *view = mainWindow->viewManager();
        KisNodeSP node = view ? view->activeNode() : KisNodeSP();
        if (view && node && !node->hasEditablePaintDevice() && KisStudioLayerStyles::kindOf(id) < 0) {
            if (node->paintDevice()) {
                view->showFloatingMessage(i18nc("@info:status an effect asked for on a locked layer", "The layer is locked"),
                                          KisIconUtils::loadIcon(QStringLiteral("object-locked")));
            } else {
                view->showFloatingMessage(i18nc("@info:status an effect asked for on a group or vector layer", "Effects work on paint layers"),
                                          KisIconUtils::loadIcon(QStringLiteral("studio_effects")));
            }
            return;
        }
        recordUse(id);
        // run it as Find does: opened for adjusting, or applied if there is nothing to adjust
        QTimer::singleShot(0, mainWindow, [mainWindow, id]() {
            if (KisStudioFind *find = mainWindow->studioFind()) find->run(QStringLiteral("effect:") + id);
        });
    });
}

KisStudioEffectsPicker::~KisStudioEffectsPicker()
{
    // not waited for: the workers stop after the thumbnails in progress
    d->thumbnails->cancelled = true;
}

void KisStudioEffectsPicker::Private::previewOnCanvas(const QString &id)
{
    KisViewManager *view = mainWindow->viewManager();
    KisFilterManager *filterManager = view ? view->filterManager() : nullptr;
    if (!filterManager) {
        return;
    }
    auto end = [this, filterManager]() {
        if (previewing && filterManager->isStrokeRunning()) {
            filterManager->cancelRunningStroke();
        }
        previewing = false;
    };
    if (id.isEmpty()) {
        end();
        return;
    }
    // an effect being adjusted owns the filter stroke: leave it alone
    if (filterManager->isStrokeRunning() && !previewing) {
        return;
    }
    KisNodeSP node = view->activeNode();
    KisFilterSP filter = KisFilterRegistry::instance()->value(id);
    if (!node || !node->paintDevice() || !node->isEditable() || !filter) {
        end();
        return;
    }
    KisFilterConfigurationSP config = KisFilterManager::lastUsedConfiguration(filter, node->paintDevice());
    if (!config) {
        end();
        return;
    }
    filterManager->apply(config);
    previewing = true;
}

void KisStudioEffectsPicker::recordUse(const QString &filterId)
{
    QStringList recent = KisConfig(true).readEntry<QStringList>(recentKey, QStringList());
    recent.removeAll(filterId);
    recent.prepend(filterId);
    KisConfig(false).writeEntry(recentKey, recent.mid(0, recentKept));
}
