/*
 *  SPDX-FileCopyrightText: 2002 Patrick Julien <freak@codepimps.org>
 *  SPDX-FileCopyrightText: 2009 Sven Langkamp <sven.langkamp@gmail.com>
 *  SPDX-FileCopyrightText: 2011 Silvio Heinrich <plassy@web.de>
 *  SPDX-FileCopyrightText: 2011 Srikanth Tiyyagura <srikanth.tulasiram@gmail.com>
 *  SPDX-FileCopyrightText: 2011 José Luis Vergara <pentalis@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "kis_preset_chooser.h"

#include <QVBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QFontMetricsF>
#include <QAbstractItemDelegate>
#include <QStyleOptionViewItem>
#include <QSortFilterProxyModel>
#include <KisResourceModel.h>
#include <QApplication>

#include <kis_config.h>
#include <klocalizedstring.h>
#include <KisKineticScroller.h>

#include <KoIcon.h>
#include <KisResourceItemChooser.h>
#include <KisResourceItemChooserSync.h>
#include <KisResourceItemListView.h>
#include <KisResourceLocator.h>
#include <KisResourceTypes.h>

#include <brushengine/kis_paintop_settings.h>
#include <brushengine/kis_paintop_preset.h>
#include "kis_config_notifier.h"
#include <kis_icon.h>
#include <KisResourceModelProvider.h>
#include <KisTagFilterResourceProxyModel.h>
#include <KisResourceThumbnailCache.h>
#include <KisResourceMetaDataModel.h>
#include <KisModernStyle.h>
#include "KisPresetStrokeThumbnails.h"
#include <KisIconToolTip.h>
#include <QHelpEvent>
#include <QCursor>
#include <QAbstractScrollArea>
#include <QPointer>
#include <QTimer>
#include <QRegularExpression>
#include <QLinearGradient>
#include <QHash>
#include <QWheelEvent>
#include <cmath>

#include "KisStudioItemCard.h"
#include "KisStudioTints.h"
#include "KisBrushListArranger.h"

#include <functional>
#include "KisSettingsRegistry.h"
#include <KisLanczos.h>


/// The resource item delegate for rendering the resource preview
class KisPresetDelegate : public QAbstractItemDelegate
{
public:
    KisPresetDelegate(QObject * parent = 0)
        : QAbstractItemDelegate(parent)
        , m_showText(false)
        , m_useDirtyPresets(false)
    {
        m_sharpen.setSingleShot(true);
        m_sharpen.setInterval(KisModernStyle::changeDuration);
        connect(&m_sharpen, &QTimer::timeout, this, [this]() {
            m_sharp = m_latest;
            if (m_shownIn) m_shownIn->update();
        });
    }

    ~KisPresetDelegate() override {}

    /// reimplemented
    void paint(QPainter *, const QStyleOptionViewItem &, const QModelIndex &) const override;

    /// While brushes are being added to a tag: 1 for a brush in it, 0 for one that isn't, -1 for neither
    std::function<int(const QModelIndex &)> mark;

    /// reimplemented
    QSize sizeHint(const QStyleOptionViewItem & option, const QModelIndex &) const override {
        return option.decorationSize;
    }

    void setShowText(bool showText) {
        m_showText = showText;
    }

    void setUseDirtyPresets(bool value) {
        m_useDirtyPresets = value;
    }

    /// Rows show what each brush paints rather than its picture
    void setStrokes(bool strokes) {
        m_strokes = strokes;
    }

    bool strokes() const {
        return m_strokes;
    }

    /// Stroke rows begin with the brush's picture
    void setStrokePictures(bool pictures) {
        m_strokePictures = pictures;
    }

    bool strokePictures() const {
        return m_strokePictures;
    }

    /// Stroke rows show the brush's name on its stroke
    void setStrokeNames(bool names) {
        m_strokeNames = names;
    }

    bool strokeNames() const {
        return m_strokeNames;
    }

private:
    void paintItem(QPainter *, const QStyleOptionViewItem &, const QModelIndex &) const;

    /**
     * The size to make a brush's picture at for a tile of \p pixels: a fine one takes a while, so as the list is resized
     * those there are stretched, and made anew once it rests.
     */
    QSize pictureSize(const QSize &pixels, const QWidget *view) const
    {
        const QSize off = pixels - m_sharp;
        // tiles side by side can differ by a pixel
        if (m_sharp.isEmpty() || (qAbs(off.width()) <= 1 && qAbs(off.height()) <= 1)) {
            if (m_sharp.isEmpty()) m_sharp = pixels;
            m_sharpen.stop();
            return pixels;
        }
        if (pixels != m_latest || !m_sharpen.isActive()) m_sharpen.start();
        m_latest = pixels;
        m_shownIn = const_cast<QWidget *>(view);
        return m_sharp;
    }
    mutable QSize m_sharp;
    mutable QSize m_latest;
    mutable QTimer m_sharpen;
    mutable QPointer<QWidget> m_shownIn;

    bool m_strokes {false};
    bool m_strokePictures {true};
    bool m_strokeNames {true};
    bool m_showText;
    bool m_useDirtyPresets;
};

namespace {
/// \p stroke's painted part at \p size, faint under the name (up to \p nameEnd) so the name reads on it; kept for the rows on screen
QImage underName(const QImage &stroke, const QSize &size, int nameEnd, qreal ratio)
{
    static QHash<QString, QImage> made;
    // the one used longest ago first, so the rows in view stay while a panel is resized
    static QList<QString> used;
    const QString key = QStringLiteral("%1 %2x%3 %4").arg(stroke.cacheKey()).arg(size.width()).arg(size.height()).arg(nameEnd);
    auto it = made.constFind(key);
    if (it != made.constEnd()) {
        if (used.isEmpty() || used.last() != key) {
            used.removeOne(key);
            used.append(key);
        }
        return *it;
    }
    QImage faded = KisLanczos::scaled(stroke.copy(KisPresetStrokeThumbnails::paintedPart(stroke)), size).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    if (nameEnd > 0) {
        QPainter painter(&faded);
        painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        // the stroke is in the name's own ink: this faint, the name reads on it with no outline, on any theme
        QLinearGradient fade(nameEnd + 4 * ratio, 0, nameEnd + 28 * ratio, 0);
        fade.setColorAt(0.0, QColor(0, 0, 0, 38));
        fade.setColorAt(1.0, QColor(0, 0, 0, 255));
        painter.fillRect(faded.rect(), fade);
    }
    faded.setDevicePixelRatio(ratio);
    while (made.size() >= 150 && !used.isEmpty()) made.remove(used.takeFirst());
    made.insert(key, faded);
    used.append(key);
    return faded;
}

/// Whether the brush at \p index misses a tip it needs, kept per brush: the model asks the database for every tip each time
bool isBroken(const QModelIndex &index)
{
    static QHash<int, QPair<QString, bool>> known;
    static bool watching = false;
    if (!watching) {
        watching = true;
        // any change to the brushes or their tips may break or mend one
        Q_FOREACH (const QString &type, QStringList({ResourceType::PaintOpPresets, ResourceType::Brushes})) {
            QAbstractItemModel *model = KisResourceModelProvider::resourceModel(type);
            auto forget = []() { known.clear(); };
            QObject::connect(model, &QAbstractItemModel::modelReset, qApp, forget);
            QObject::connect(model, &QAbstractItemModel::layoutChanged, qApp, forget);
            QObject::connect(model, &QAbstractItemModel::rowsInserted, qApp, forget);
            QObject::connect(model, &QAbstractItemModel::rowsRemoved, qApp, forget);
            QObject::connect(model, &QAbstractItemModel::dataChanged, qApp, forget);
        }
    }
    const int id = index.data(Qt::UserRole + KisAbstractResourceModel::Id).toInt();
    const QString md5 = index.data(Qt::UserRole + KisAbstractResourceModel::MD5).toString();
    auto it = known.constFind(id);
    if (it != known.constEnd() && it->first == md5) return it->second;
    const bool broken = index.data(Qt::UserRole + KisAbstractResourceModel::BrokenStatus).toBool();
    known.insert(id, qMakePair(md5, broken));
    return broken;
}
} // namespace

void KisPresetDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const
{
    const int marked = mark ? mark(index) : -1;
    if (marked < 0) {
        paintItem(painter, option, index);
        return;
    }
    if (marked == 2) {
        // marked to carry with others: as it is, with the check
        paintItem(painter, option, index);
    } else {
        // adding to a tag: what is in it whole and checked, the rest faded
        QStyleOptionViewItem plain = option;
        plain.state &= ~QStyle::State_Selected;
        painter->save();
        if (!marked) painter->setOpacity(0.4);
        paintItem(painter, plain, index);
        painter->restore();
    }
    if (marked) {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);
        const QColor ink = option.palette.color(QPalette::Text);
        // the check in the opposite of the ink: the panel's own colors may be see-through on glass
        const QColor paper = ink.lightnessF() > 0.5 ? Qt::black : Qt::white;
        const qreal side = qBound<qreal>(14, option.rect.height() * 0.3, 20);
        const QRectF badge(option.rect.right() - side - 3, option.rect.top() + 3, side, side);
        painter->setPen(Qt::NoPen);
        painter->setBrush(ink);
        painter->drawEllipse(badge);
        painter->setPen(QPen(paper, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        const QPointF c = badge.center();
        const qreal u = side / 14.0;
        painter->drawPolyline(QPolygonF({c + QPointF(-3.2 * u, 0.2 * u), c + QPointF(-0.9 * u, 2.5 * u), c + QPointF(3.4 * u, -2.4 * u)}));
        painter->restore();
    }
}

void KisPresetDelegate::paintItem(QPainter * painter, const QStyleOptionViewItem & option, const QModelIndex & index) const
{
    if (!index.isValid()) {
        return;
    }
    painter->save();
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter->setRenderHint(QPainter::Antialiasing, true);
    if (!(option.state & QStyle::State_Enabled)) {
        painter->setOpacity(0.2);
    }

    const bool dirty = m_useDirtyPresets && index.data(Qt::UserRole + KisAbstractResourceModel::Dirty).toBool();
    const bool selected = option.state & QStyle::State_Selected;
    const bool hovered = option.state & QStyle::State_MouseOver;
    const qreal devicePixelRatioF = painter->device()->devicePixelRatioF();
    const QColor accent = option.palette.color(QPalette::Highlight);
    const QColor ink = option.palette.color(QPalette::Text);
    // the color the artist sorted it by
    const QColor tint = KisStudioTints::of(QStringLiteral("brush:") + index.data(Qt::UserRole + KisAbstractResourceModel::Name).toString());

    // the chosen tile is ringed: a fill over the picture would change its colors
    auto ring = [&](const QRectF &tile, qreal radius) {
        if (selected) {
            // in the text's color: seen at a glance whatever the picture's colors
            painter->setPen(QPen(ink, 2.25));
            painter->setBrush(Qt::NoBrush);
            painter->drawPath(KisModernStyle::squircle(tile.adjusted(-2.5, -2.5, 2.5, 2.5), radius + 2.5));
        } else if (hovered) {
            QColor line = ink;
            line.setAlphaF(0.3);
            painter->setPen(QPen(line, 1));
            painter->setBrush(Qt::NoBrush);
            painter->drawPath(KisModernStyle::squircle(tile.adjusted(-1.5, -1.5, 1.5, 1.5), radius + 1.5));
        }
    };
    auto picture = [&](const QRectF &tile, qreal radius) {
        const QSize pixels = (tile.size() * devicePixelRatioF).toSize();
        QImage preview = KisResourceThumbnailCache::instance()->getImage(index, pictureSize(pixels, option.widget), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        painter->save();
        painter->setClipPath(KisModernStyle::squircle(tile, radius));
        if (preview.isNull()) {
            QColor empty = ink;
            empty.setAlphaF(0.08);
            painter->fillRect(tile, empty);
        } else {
            if (preview.size() == pixels) {
                preview.setDevicePixelRatio(devicePixelRatioF);
                painter->drawImage(tile.topLeft(), preview);
            } else {
                painter->setRenderHint(QPainter::SmoothPixmapTransform);
                painter->drawImage(tile, preview);
            }
        }
        painter->restore();
        // a light picture keeps its edge on a light panel
        QColor edge = ink;
        edge.setAlphaF(0.12);
        painter->setPen(QPen(edge, 1));
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(KisModernStyle::squircle(tile.adjusted(0.5, 0.5, -0.5, -0.5), radius - 0.5));
    };
    auto marks = [&](const QRectF &tile) {
        // changed and not saved: a dot in the corner
        if (dirty) {
            // top left: the brush pictures reach in from the right
            const QPointF dot = tile.topLeft() + QPointF(6, 6);
            painter->setPen(QPen(option.palette.color(QPalette::Base), 1.5));
            painter->setBrush(accent);
            painter->drawEllipse(dot, 3.5, 3.5);
        }
        if (isBroken(index)) {
            const QIcon icon = KisIconUtils::loadIcon("broken-preset");
            const int size = qMin(20, int(tile.height() / 2));
            icon.paint(painter, QRect(int(tile.right()) - size - 2, int(tile.bottom()) - size - 2, size, size));
        }
    };

    if (!m_showText) {
        // square, as the pictures are, whatever the grid's cells are
        const qreal side = qMin(option.rect.width(), option.rect.height()) - 6;
        const QRectF tile(QPointF(option.rect.center()) - QPointF(side, side) / 2 + QPointF(0.5, 0.5), QSizeF(side, side));
        const qreal radius = qMax<qreal>(4.0, tile.width() * 0.16);
        picture(tile, radius);
        // a band, not a fill: the picture covers the tile
        KisStudioTints::paintStripe(painter, tile, radius, tint);
        ring(tile, radius);
        marks(tile);
        painter->restore();
        return;
    }

    // a row: the stroke across it with the name over its start (or the name, then the picture)
    const QRectF row = QRectF(option.rect).adjusted(3, 2, -3, -2);
    const qreal radius = 8;
    if (selected || hovered) {
        // a theme with no accent has a grey one, darker than the hover's ink: the chosen row is then more of the ink
        const bool tinted = selected && accent.hslSaturationF() >= 0.2;
        QColor fill = tinted ? accent : ink;
        fill.setAlphaF(tinted ? 0.34 : selected ? 0.13 : 0.06);
        painter->setPen(Qt::NoPen);
        painter->setBrush(fill);
        painter->drawPath(KisModernStyle::squircle(row, radius));
    }
    if (tint.isValid()) {
        // the row softly in its color, with a stripe at its start to scan down a list by
        QColor wash = tint;
        wash.setAlphaF(selected ? 0.3 : 0.16);
        painter->setPen(Qt::NoPen);
        painter->setBrush(wash);
        painter->drawPath(KisModernStyle::squircle(row, radius));
        painter->save();
        painter->setClipPath(KisModernStyle::squircle(row, radius));
        painter->fillRect(QRectF(row.left(), row.top(), 4, row.height()), tint);
        painter->restore();
    }

    QImage stroke;
    if (m_strokes) {
        QColor strokeInk = ink;
        strokeInk.setAlpha(255);
        stroke = KisPresetStrokeThumbnails::instance()->stroke(index.data(Qt::UserRole + KisAbstractResourceModel::Id).toInt(),
                                                               index.data(Qt::UserRole + KisAbstractResourceModel::MD5).toString(),
                                                               strokeInk);
    }
    QString name = index.data(Qt::UserRole + KisAbstractResourceModel::Name).toString().replace("_", " ");
    // the sorting prefix of Krita's own brushes ("b) ") is not part of the name
    static const QRegularExpression sortingPrefix(QStringLiteral("^[a-z]\\)\\s+"));
    name.remove(sortingPrefix);
    QColor text = ink;
    text.setAlphaF(selected ? 1.0 : 0.9);
    painter->setFont(option.font);

    if (!stroke.isNull()) {
        QRectF art = row.adjusted(4, 3, -4, -3);
        qreal textLeft = row.left() + 8;
        if (m_strokePictures) {
            // the brush's picture first: found at a glance, before its name is read
            const qreal side = row.height() - 6;
            const QRectF tile(row.left() + 3, row.center().y() - side / 2, side, side);
            picture(tile, qMax<qreal>(3.0, side * 0.2));
            textLeft = tile.right() + 8;
            art.setLeft(tile.right() + 4);
        }
        const QFontMetricsF metrics(option.font);
        const QString shown = m_strokeNames ? metrics.elidedText(name, Qt::ElideRight, (row.right() - textLeft) * 0.8) : QString();
        // the stroke whole, as wide as the row lets it be
        const QSizeF fitted = QSizeF(KisPresetStrokeThumbnails::paintedPart(stroke).size()).scaled(art.size(), Qt::KeepAspectRatio);
        // after the name, or in the middle of a row without one
        const qreal left = shown.isEmpty() ? art.center().x() - fitted.width() / 2 : art.right() - fitted.width();
        const QRectF place(left, art.center().y() - fitted.height() / 2, fitted.width(), fitted.height());
        const int nameEnd = shown.isEmpty() ? 0 : qRound((textLeft + metrics.horizontalAdvance(shown) + 2 - place.left()) * devicePixelRatioF);
        painter->drawImage(place, underName(stroke, (place.size() * devicePixelRatioF).toSize(), nameEnd, devicePixelRatioF));
        if (!shown.isEmpty()) {
            painter->setPen(text);
            painter->drawText(QRectF(textLeft, row.top(), row.right() - textLeft, row.height()), Qt::AlignLeft | Qt::AlignVCenter, shown);
        }
        if (dirty) {
            marks(QRectF(row.right() - 12, row.top(), 12, 12));
        }
    } else if (m_strokes && !m_strokeNames) {
        // no stroke yet, and no names: its picture alone
        const qreal side = row.height() - 6;
        const QRectF tile(row.center().x() - side / 2, row.center().y() - side / 2, side, side);
        picture(tile, qMax<qreal>(3.0, side * 0.2));
        marks(tile);
    } else {
        const QRectF art = row.adjusted(row.width() * 0.42, 2, -4, -2);
        const qreal side = qMin(art.height(), row.height() - 8);
        const QRectF tile(art.right() - side, row.center().y() - side / 2, side, side);
        picture(tile, qMax<qreal>(4.0, side * 0.18));
        marks(tile);
        painter->setPen(text);
        const QRectF textRect = QRectF(row.left() + 8, row.top(), row.width() * 0.42 - 10, row.height());
        painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, name);
    }
    painter->restore();
}

KisPresetChooser::KisPresetChooser(QWidget *parent)
    : QWidget(parent)
{
    setObjectName("KisPresetChooser");

    // a brush's tip shows what its tile does not: its stroke under its picture, its picture under its stroke
    static bool tipPictures = false;
    if (!tipPictures) {
        tipPictures = true;
        KisIconToolTip::setPictureProvider([](const QModelIndex &index, const QColor &ink) {
            if (index.data(Qt::UserRole + KisAbstractResourceModel::ResourceType).toString() != ResourceType::PaintOpPresets) return QImage();
            QImage picture = index.data(Qt::UserRole + KisAbstractResourceModel::LargeThumbnail).value<QImage>();
            if (picture.isNull()) picture = index.data(Qt::UserRole + KisAbstractResourceModel::Thumbnail).value<QImage>();
            if (!KisPresetStrokeThumbnails::isEnabled()) {
                QColor strokeInk = ink;
                strokeInk.setAlpha(255);
                const QImage stroke = KisPresetStrokeThumbnails::instance()->stroke(index.data(Qt::UserRole + KisAbstractResourceModel::Id).toInt(),
                                                                                   index.data(Qt::UserRole + KisAbstractResourceModel::MD5).toString(),
                                                                                   strokeInk);
                if (!stroke.isNull()) return stroke.copy(KisPresetStrokeThumbnails::paintedPart(stroke));
            }
            return picture;
        });
        // a stroke made while its tip is up: the tip again, with it, once for a run of strokes made together
        auto *reshow = new QTimer(qApp);
        reshow->setSingleShot(true);
        reshow->setInterval(50);
        QObject::connect(KisPresetStrokeThumbnails::instance(), &KisPresetStrokeThumbnails::changed, reshow, [reshow]() {
            // tips show strokes only while the rows show pictures
            if (!KisPresetStrokeThumbnails::isEnabled() && !reshow->isActive()) reshow->start();
        });
        QObject::connect(reshow, &QTimer::timeout, qApp, []() {
            Q_FOREACH (QWidget *top, QApplication::topLevelWidgets()) {
                if (!top->isVisible() || !top->inherits("KoItemToolTip")) continue;
                auto *view = qobject_cast<QAbstractScrollArea *>(top->parentWidget());
                if (!view) continue;
                QWidget *viewport = view->viewport();
                const QPoint at = viewport->mapFromGlobal(QCursor::pos());
                if (!viewport->rect().contains(at)) continue;
                QHelpEvent help(QEvent::ToolTip, at, QCursor::pos());
                QApplication::sendEvent(viewport, &help);
            }
        });
    }

    QVBoxLayout * layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    m_chooser = new KisResourceItemChooser(ResourceType::PaintOpPresets, false, this);
    m_chooser->setRowHeight(50);
    m_delegate = new KisPresetDelegate(this);
    m_chooser->setItemDelegate(m_delegate);
    m_chooser->setSynced(true);
    m_chooser->showImportExportBtns(false);
    // a brush dragged onto the tools is pinned there
    m_chooser->itemView()->setDragKey(KisStudioShortcuts::itemMimeType(), QStringLiteral("brush:"));
    layout->addWidget(m_chooser);
    // brushes dragged into an order, added to a tag, imported
    auto *arranger = new KisBrushListArranger(m_chooser, this);
    m_delegate->mark = [arranger](const QModelIndex &index) { return arranger->markOf(index); };

    connect(m_chooser, SIGNAL(resourceSelected(KoResourceSP )),
            this, SLOT(slotResourceWasSelected(KoResourceSP )));

    connect(m_chooser, SIGNAL(resourceSelected(KoResourceSP )),
            this, SIGNAL(resourceSelected(KoResourceSP )));
    connect(m_chooser, SIGNAL(resourceClicked(KoResourceSP )),
            this, SIGNAL(resourceClicked(KoResourceSP )));

    connect(m_chooser, &KisResourceItemChooser::listViewModeChanged, this, &KisPresetChooser::showHideBrushNames);

    m_mode = ViewMode::THUMBNAIL;

    // once for the strokes finished within a moment of each other: they arrive one by one
    auto *strokesShown = new QTimer(this);
    strokesShown->setSingleShot(true);
    strokesShown->setInterval(50);
    connect(strokesShown, &QTimer::timeout, this, [this]() {
        if (m_delegate->strokes()) m_chooser->itemView()->viewport()->update();
    });
    connect(KisPresetStrokeThumbnails::instance(), &KisPresetStrokeThumbnails::changed, strokesShown, [strokesShown]() {
        if (!strokesShown->isActive()) strokesShown->start();
    });

    connect(KisConfigNotifier::instance(), SIGNAL(configChanged()),
            SLOT(notifyConfigChanged()));
    // stroke columns follow the list's width
    m_chooser->itemView()->installEventFilter(this);
    // ...and leave room for its scroll bar only while there is one
    auto *refit = new QTimer(this);
    refit->setSingleShot(true);
    connect(refit, &QTimer::timeout, this, [this]() {
        if (m_delegate->strokes()) compactStrokeRows();
    });
    const auto refitSoon = [refit]() { refit->start(0); };
    connect(m_chooser->tagFilterModel(), &QAbstractItemModel::modelReset, refit, refitSoon);
    connect(m_chooser->tagFilterModel(), &QAbstractItemModel::rowsInserted, refit, refitSoon);
    connect(m_chooser->tagFilterModel(), &QAbstractItemModel::rowsRemoved, refit, refitSoon);
    connect(m_chooser->tagFilterModel(), &QAbstractItemModel::layoutChanged, refit, refitSoon);
    // before the chooser's own, which steps squares
    m_chooser->itemView()->viewport()->installEventFilter(this);

    // the size the thumbnails were zoomed to (Ctrl+wheel), kept for the next run
    setIconSize(KisConfig(true).presetIconSize());
    connect(KisResourceItemChooserSync::instance(), &KisResourceItemChooserSync::baseLengthChanged, this, [this]() {
        saveIconSize();
        if (m_delegate->strokes()) compactStrokeRows();
    });

    notifyConfigChanged();
}

KisPresetChooser::~KisPresetChooser()
{
}

void KisPresetChooser::setViewMode(KisPresetChooser::ViewMode mode)
{
    m_mode = mode;
    updateViewSettings();
}

void KisPresetChooser::setViewModeToThumbnail()
{
    setViewMode(KisPresetChooser::ViewMode::THUMBNAIL);
}

void KisPresetChooser::setViewModeToDetail()
{
    setViewMode(KisPresetChooser::ViewMode::DETAIL);
}

void KisPresetChooser::notifyConfigChanged()
{
    KisConfig cfg(true);
    m_delegate->setUseDirtyPresets(cfg.useDirtyPresets());
    const bool pictures = cfg.readEntry("PresetStrokePictures", true);
    const bool names = cfg.readEntry("PresetStrokeNames", true);
    if (m_delegate->strokePictures() != pictures || m_delegate->strokeNames() != names) {
        m_delegate->setStrokePictures(pictures);
        m_delegate->setStrokeNames(names);
        if (m_delegate->strokes()) compactStrokeRows();
        m_chooser->itemView()->viewport()->update();
    }
    if (m_delegate->strokes() != KisPresetStrokeThumbnails::isEnabled()) {
        updateViewSettings();
    }
}

void KisPresetChooser::slotResourceWasSelected(KoResourceSP resource)
{
    m_currentPresetConnections.clear();
    if (!resource) return;

    KisPaintOpPresetSP preset = resource.dynamicCast<KisPaintOpPreset>();
    KIS_SAFE_ASSERT_RECOVER_RETURN(preset);

    m_currentPresetConnections.addUniqueConnection(
        preset->updateProxy(), SIGNAL(sigSettingsChanged()),
        this, SLOT(slotCurrentPresetChanged()));
}

void KisPresetChooser::slotCurrentPresetChanged()
{
    KoResourceSP currentResource = m_chooser->currentResource();
    if (!currentResource) return;

    QModelIndex index = m_chooser->tagFilterModel()->indexForResource(currentResource);
    Q_EMIT m_chooser->tagFilterModel()->dataChanged(index,
                                               index,
                                               {Qt::UserRole + KisAbstractResourceModel::Thumbnail});
}

void KisPresetChooser::updateViewSettings()
{
    const bool strokes = KisPresetStrokeThumbnails::isEnabled();
    m_delegate->setStrokes(strokes);
    if (strokes) {
        m_strokeColumns = 0;
        compactStrokeRows();
        return;
    }
    // back from strokes: one column as the chooser had it, cells square at the zoom again
    if (m_strokeColumns > 1) m_chooser->itemView()->setListViewMode(ListViewMode::Detail);
    m_strokeColumns = 0;
    m_chooser->setRowHeight(iconSize());
    m_chooser->setColumnWidth(iconSize());
    switch (m_mode) {
    case ViewMode::THUMBNAIL: {
        m_chooser->setListViewMode(ListViewMode::IconGrid);
        m_delegate->setShowText(false);
        break;
    }
    case ViewMode::DETAIL: {
        m_chooser->setListViewMode(ListViewMode::Detail);
        m_delegate->setShowText(true);
        break;
    }
    }
}

void KisPresetChooser::setCurrentResource(KoResourceSP resource)
{
    m_chooser->setCurrentResource(resource);
}

KoResourceSP KisPresetChooser::currentResource() const
{
    return m_chooser->currentResource();
}

void KisPresetChooser::showTaggingBar(bool show)
{
    m_chooser->showTaggingBar(show);
}

KisResourceItemChooser *KisPresetChooser::itemChooser()
{
    return m_chooser;
}

void KisPresetChooser::setPresetFilter(const QString& paintOpId)
{
    QMap<QString, QVariant> metaDataFilter;
    if (!paintOpId.isEmpty()) { // empty means "all"
        metaDataFilter["paintopid"] = paintOpId;
    }
    m_chooser->tagFilterModel()->setMetaDataFilter(metaDataFilter);
    updateViewSettings();
}

void KisPresetChooser::compactStrokeRows()
{
    // the name lies on the stroke: a row needs only the stroke's height
    const int rowHeight = qMax(28, qRound(iconSize() * 0.6));
    // as many columns as fit a stroke comfortably (with its name, it needs more room); one column is the list.
    // Measured without the scroll bar, which comes and goes as the columns change
    QAbstractItemView *view = m_chooser->itemView();
    const int width = view->width() - 2 * view->frameWidth() - view->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, view);
    const int comfortable = (m_delegate->strokeNames() ? 4 * rowHeight + 100 : 4 * rowHeight)
        + (m_delegate->strokePictures() ? rowHeight : 0);
    const int columns = qMax(1, width / qMax(1, comfortable));
    if (columns != m_strokeColumns) {
        m_strokeColumns = columns;
        // on the view itself: the chooser keeps its mode while it is laid out side by side
        m_chooser->itemView()->setListViewMode(columns > 1 ? ListViewMode::IconGrid : ListViewMode::Detail);
        m_delegate->setShowText(true);
    }
    m_chooser->setRowHeight(rowHeight);
    // a little short of the whole width: a row of cells filling it exactly wraps
    if (columns > 1) {
        const int rows = (m_chooser->tagFilterModel()->rowCount() + columns - 1) / columns;
        const bool scrolls = rows * rowHeight > view->viewport()->height();
        const int room = scrolls ? width : view->width() - 2 * view->frameWidth();
        m_chooser->itemView()->setScrolls(scrolls);
        m_chooser->setColumnWidth((room - 2) / columns);
    }
}

void KisPresetChooser::stepStrokeColumns(int steps)
{
    QAbstractItemView *view = m_chooser->itemView();
    const int width = view->width() - 2 * view->frameWidth() - view->style()->pixelMetric(QStyle::PM_ScrollBarExtent, nullptr, view);
    // the row height at which a stroke is comfortable at a column's width (see compactStrokeRows())
    const int text = m_delegate->strokeNames() ? 100 : 0;
    const int rows = 4 + (m_delegate->strokePictures() ? 1 : 0);
    auto rowHeightFor = [&](int columns) { return (width / columns - text) / rows; };
    const int columns = m_strokeColumns - steps;
    int rowHeight = 0;
    if (m_strokeColumns <= 1 && steps > 0) {
        // one column already: taller rows
        rowHeight = qRound(iconSize() * 0.6) + 6 * steps;
    } else if (m_strokeColumns <= 1 && qRound(iconSize() * 0.6) - 6 > rowHeightFor(2)) {
        rowHeight = qRound(iconSize() * 0.6) - 6;
    } else if (columns <= 1) {
        rowHeight = rowHeightFor(2) + 1;
    } else {
        rowHeight = rowHeightFor(columns);
    }
    // the shortest row a stroke reads in
    if (rowHeight < 28 && steps < 0) return;
    setIconSize(int(std::ceil(qMax(28, rowHeight) / 0.6 - 0.5)));
}

bool KisPresetChooser::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Wheel && m_delegate->strokes() && watched == m_chooser->itemView()->viewport()
        && (static_cast<QWheelEvent *>(event)->modifiers() & Qt::ControlModifier)) {
        // a turn is a column more or fewer
        if (const int steps = KisModernStyle::wheelSteps(static_cast<QWheelEvent *>(event), this)) stepStrokeColumns(steps);
        return true;
    }
    if (watched == m_chooser->itemView() && event->type() == QEvent::Resize && m_delegate->strokes()) {
        compactStrokeRows();
    }
    return QWidget::eventFilter(watched, event);
}

void KisPresetChooser::setIconSize(int newSize)
{
    KisResourceItemChooserSync* chooserSync = KisResourceItemChooserSync::instance();
    chooserSync->setBaseLength(newSize);
}

int KisPresetChooser::iconSize()
{
    KisResourceItemChooserSync* chooserSync = KisResourceItemChooserSync::instance();
    return chooserSync->baseLength();
}

void KisPresetChooser::saveIconSize()
{
    // save icon size, once for a run of wheel steps
    if (KisConfig(true).presetIconSize() != iconSize()) {
        KisSettingsRegistry::writeLater(QStringLiteral("presetIconSize"), iconSize());
    }
}

void KisPresetChooser::showHideBrushNames(ListViewMode newViewMode)
{
    // strokes are rows in a grid too
    if (m_delegate->strokes()) {
        m_delegate->setShowText(true);
        return;
    }
    switch (newViewMode) {
    case ListViewMode::Detail: {
        m_delegate->setShowText(true);
        break;
    }
    default: {
        m_delegate->setShowText(false);
    }
    }
}
