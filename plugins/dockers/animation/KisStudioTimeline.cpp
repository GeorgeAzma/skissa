/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "KisStudioTimeline.h"

#include <QActionGroup>
#include <QDockWidget>
#include <QFileInfo>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMainWindow>
#include <QMap>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QWheelEvent>
#include <QtMath>

#include <klocalizedstring.h>

#include <KisModernStyle.h>
#include <kis_icon_utils.h>

#include "KisAnimUtils.h"
#include "KisCanvasAnimationState.h"
#include "KisDocument.h"
#include "KisImageBarrierLock.h"
#include "KisImageConfigNotifier.h"
#include "KisImportExportManager.h"
#include "KisMainWindow.h"
#include "KisPart.h"
#include "KisPlaybackEngine.h"
#include "KisViewManager.h"
#include "commands_new/KisImageAnimSettingCommand.h"
#include "kis_action.h"
#include "kis_action_manager.h"
#include "kis_canvas2.h"
#include "kis_image.h"
#include "kis_image_animation_interface.h"
#include "kis_image_config.h"
#include "kis_keyframe_channel.h"
#include "kis_node_manager.h"
#include "kis_node_view_color_scheme.h"
#include "kis_paint_device.h"
#include "kis_paint_device_frames_interface.h"
#include "kis_processing_applicator.h"
#include "kis_raster_keyframe_channel.h"
#include "kis_time_span.h"
#include "widgets/KisStudioInlineEdit.h"

namespace
{
constexpr int rulerHeight = 28;
constexpr int rowHeight = 26;
constexpr int nameWidth = 120;
constexpr int buttonSide = 24;
constexpr int minFrameWidth = 4;
constexpr int maxFrameWidth = 48;
constexpr int defaultFps = 24;
// how near the pointer must be to a range end or a hold's edge to drag it
constexpr int edgeReach = 5;

struct Row {
    KisNodeSP node;
    QString channel;
    QVector<int> keys;
    QVector<int> otherKeys;
    QString sound;
};

enum class Drag { None, Pending, Scrub, RangeStart, RangeEnd, Move, Hold, Fps };

QIcon playIcon(bool pause, const QColor &ink, qreal dpr)
{
    QPixmap pixmap(QSize(buttonSide, buttonSide) * dpr);
    pixmap.setDevicePixelRatio(dpr);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(ink);
    if (pause) {
        p.drawRoundedRect(QRectF(7.5, 6.5, 3, 11), 1, 1);
        p.drawRoundedRect(QRectF(13.5, 6.5, 3, 11), 1, 1);
    } else {
        p.drawPolygon(QPolygonF({QPointF(8.5, 6.5), QPointF(17.5, 12), QPointF(8.5, 17.5)}));
    }
    return QIcon(pixmap);
}

QColor withAlpha(QColor color, qreal alpha)
{
    color.setAlphaF(color.alphaF() * alpha);
    return color;
}

/// The shift nearest to \p want (at least \p least) that lands no moving key on a key that stays: a dragged
/// drawing stops short of, or jumps past, the others instead of overwriting them
int freeShift(const QSet<int> &moving, const QSet<int> &staying, int want, int least)
{
    want = qMax(want, least);
    const int toward = want > 0 ? -1 : 1;
    auto fits = [&](int shift) {
        if (shift < least) return false;
        for (int key : moving) {
            if (staying.contains(key + shift)) return false;
        }
        return true;
    };
    for (int dist = 0; dist <= qAbs(want); dist++) {
        if (fits(want + toward * dist)) return want + toward * dist;
        if (fits(want - toward * dist)) return want - toward * dist;
    }
    return 0;
}
}

struct KisStudioTimeline::Private {
    explicit Private(KisStudioTimeline *owner) : q(owner) {}

    KisStudioTimeline *q;
    QPointer<KisCanvas2> canvas;
    QVector<QMetaObject::Connection> connections;
    QVector<QMetaObject::Connection> channelConnections;
    QVector<Row> rows;
    int fittedRows {0};

    qreal frameWidth {14};
    qreal scrollX {0};
    int firstRow {0};

    KisNodeSP selectedNode;
    QSet<int> selected;

    Drag drag {Drag::None};
    QPoint pressPos;
    int pressFrame {0};
    int delta {0};
    int holdKey {-1};
    // where the held drawing stopped showing at the press; for the last drawing the drag sets it anew
    int holdEdge {0};
    bool holdLast {false};
    int valueAtPress {0};

    int hoverPin {-1};
    bool hoverPlus {false};
    bool hoverFps {false};
    int hoverHandle {0};

    QToolButton *play {nullptr};
    QToolButton *onion {nullptr};
    QToolButton *more {nullptr};
    QTimer rebuildSoon;
    QTimer repaintSoon;

    KisImageSP image() const { return canvas ? KisImageSP(canvas->image()) : KisImageSP(); }
    KisImageAnimationInterface *anim() const { return canvas && canvas->image() ? canvas->image()->animationInterface() : nullptr; }
    int now() const { return anim() ? anim()->currentUITime() : 0; }
    KisTimeSpan range() const { return anim() ? anim()->documentPlaybackRange() : KisTimeSpan::fromTimeToTime(0, 24); }
    int fps() const { return anim() ? anim()->framerate() : defaultFps; }
    KisNodeSP activeNode() const { return canvas ? canvas->viewManager()->nodeManager()->activeNode() : KisNodeSP(); }
    KisAction *action(const QString &name) const { return canvas ? canvas->viewManager()->actionManager()->actionByName(name) : nullptr; }
    bool playing() const { return canvas && canvas->animationState()->playbackState() == PlaybackState::PLAYING; }

    qreal frameX(int frame) const { return nameWidth + frame * frameWidth - scrollX; }
    int frameAt(qreal x) const { return qMax(0, qFloor((x - nameWidth + scrollX) / frameWidth)); }
    // the frame line nearest to x, for the range's ends
    int lineAt(qreal x) const { return qMax(0, qRound((x - nameWidth + scrollX) / frameWidth)); }
    qreal rulerRight() const { return q->width() - buttonSide - KisModernStyle::space1; }
    QRectF fpsRect() const
    {
        const int left = onion->geometry().right() + KisModernStyle::space1;
        return QRectF(left, KisModernStyle::space1, nameWidth - left - KisModernStyle::space1, rulerHeight - 2 * KisModernStyle::space1);
    }
    int rowAt(int y) const
    {
        if (y < rulerHeight) return -1;
        const int row = firstRow + (y - rulerHeight) / rowHeight;
        return row < rows.size() ? row : -1;
    }
    int rowOf(KisNodeSP node) const
    {
        for (int i = 0; i < rows.size(); i++) {
            if (node && rows[i].node == node) return i;
        }
        return -1;
    }
    qreal rowTop(int row) const { return rulerHeight + (row - firstRow) * rowHeight; }
    int maxFirstRow() const { return qMax(0, int(rows.size()) - qMax(1, (q->height() - rulerHeight) / rowHeight)); }

    /// Where a drawing that starts at keys[i] stops showing
    int blockEnd(const QVector<int> &keys, int i) const
    {
        return i + 1 < keys.size() ? keys[i + 1] : qMax(range().end() + 1, keys[i] + 1);
    }
    /// The key whose drawing shows at frame, or -1
    int keyIndexAt(const QVector<int> &keys, int frame) const
    {
        for (int i = keys.size() - 1; i >= 0; i--) {
            if (keys[i] <= frame) return frame < blockEnd(keys, i) ? i : -1;
        }
        return -1;
    }

    bool moving(int key) const
    {
        if (drag == Drag::Move) return selected.contains(key);
        if (drag == Drag::Hold) return !holdLast && key > holdKey;
        return false;
    }
    /// The row's keys as the drag in progress would leave them: new time to the key's own time
    QMap<int, int> shownKeys(const Row &row) const
    {
        QMap<int, int> shown;
        const bool dragging = (drag == Drag::Move || drag == Drag::Hold) && delta && row.node == selectedNode;
        for (int key : row.keys) {
            if (!dragging || !moving(key)) shown.insert(key, key);
        }
        if (dragging) {
            for (int key : row.keys) {
                if (moving(key)) shown.insert(key + delta, key);
            }
        }
        return shown;
    }

    bool emptyDrawing(const Row &row, int key) const
    {
        if (row.channel != KisKeyframeChannel::Raster.id()) return false;
        auto *channel = dynamic_cast<KisRasterKeyframeChannel *>(row.node->getKeyframeChannel(row.channel));
        KisPaintDeviceSP device = row.node->paintDevice();
        if (!channel || !device || !device->framesInterface()) return false;
        KisRasterKeyframeSP keyframe = channel->keyframeAt<KisRasterKeyframe>(key);
        return keyframe && device->framesInterface()->frameBounds(keyframe->frameID()).isEmpty();
    }
    int colorLabel(const Row &row, int key) const
    {
        KisKeyframeChannel *channel = row.node ? row.node->getKeyframeChannel(row.channel) : nullptr;
        KisKeyframeSP keyframe = channel ? channel->keyframeAt(key) : KisKeyframeSP();
        return keyframe ? keyframe->colorLabel() : 0;
    }

    /// The + that makes a new drawing at the playhead on the current layer, when it has none there
    QRectF plusRect() const
    {
        const int row = rowOf(activeNode());
        if (row < firstRow || drag != Drag::None) return QRectF();
        const Row &r = rows[row];
        if (r.channel != KisKeyframeChannel::Raster.id() || r.keys.contains(now())) return QRectF();
        const qreal side = qMax<qreal>(frameWidth, 16);
        const qreal centre = frameX(now()) + frameWidth / 2;
        if (centre < nameWidth) return QRectF();
        return QRectF(qMax<qreal>(nameWidth + 1, centre - side / 2), rowTop(row) + 3, side, rowHeight - 6);
    }

    /// The drawing whose right edge is under x (every drawing has one, the last too), or -1
    int holdEdgeAt(const QVector<int> &keys, qreal x) const
    {
        const int frame = frameAt(x);
        for (int k = 0; k < keys.size(); k++) {
            const int edge = blockEnd(keys, k);
            if (qAbs(x - frameX(edge)) <= edgeReach && frame <= edge) return k;
        }
        return -1;
    }

    /// The pin at the end of a layer's name: pinned layers stay in the timeline when not current
    QRectF pinRect(int row) const
    {
        const qreal side = 16;
        return QRectF(nameWidth - KisModernStyle::space1 - KisModernStyle::hairline - side, rowTop(row) + (rowHeight - side) / 2, side, side);
    }
    bool showsPin(int row) const { return row >= 0 && rows[row].node && (rows[row].node->isPinnedToTimeline() || row == hoverPin); }

    /// Every key time on the row, of any channel
    QSet<int> allTimes(const Row &row) const
    {
        QSet<int> times;
        for (int key : row.keys) times.insert(key);
        for (int key : row.otherKeys) times.insert(key);
        return times;
    }
    /// The keys a block or hold drag moves
    QSet<int> movingKeys(const Row &row, Drag kind) const
    {
        QSet<int> keys;
        for (int key : row.keys) {
            if (kind == Drag::Move ? selected.contains(key) : key > holdKey) keys.insert(key);
        }
        return keys;
    }

    void rebuild();
    void fitHeight();
    void scheduleRebuild() { rebuildSoon.start(); }
    void updateButtons();
    void followPlayhead();
    void seek(int frame, bool finalize);
    void applySettings(int newFps, int start, int end);
    void addDrawing(KisNodeSP node, int time, bool copy);
    void removeKeys(KisNodeSP node, const QList<int> &keys);
    void moveKeys(KisNodeSP node, const QList<int> &keys, int by);
    void toggleDock(const QString &id);
    void showMore();
    void showFrameMenu(int row, int frame, const QPoint &globalPos);
};

void KisStudioTimeline::Private::rebuild()
{
    rows.clear();
    for (const QMetaObject::Connection &connection : channelConnections) QObject::disconnect(connection);
    channelConnections.clear();
    KisImageSP image = this->image();
    if (!image) {
        q->update();
        return;
    }
    const KisNodeSP active = activeNode();
    const QString raster = KisKeyframeChannel::Raster.id();
    std::function<void(KisNodeSP)> walk = [&](KisNodeSP parent) {
        for (KisNodeSP child = parent->lastChild(); child; child = child->prevSibling()) {
            Row row;
            row.node = child;
            const QMap<QString, KisKeyframeChannel *> channels = child->keyframeChannels();
            row.channel = (channels.contains(raster) || KisAnimUtils::supportsContentFrames(child) || channels.isEmpty())
                ? raster : channels.firstKey();
            bool hasKeys = false;
            for (auto it = channels.constBegin(); it != channels.constEnd(); ++it) {
                const QSet<int> times = it.value()->allKeyframeTimes();
                hasKeys = hasKeys || !times.isEmpty();
                for (int time : times) (it.key() == row.channel ? row.keys : row.otherKeys) << time;
                channelConnections << QObject::connect(it.value(), &KisKeyframeChannel::sigAnyKeyframeChange, q, [this]() { scheduleRebuild(); });
            }
            std::sort(row.keys.begin(), row.keys.end());
            if (child == active || child->isPinnedToTimeline() || hasKeys) rows << row;
            walk(child);
        }
    };
    walk(image->root());
    if (KisDocument *document = canvas->imageView()->document()) {
        const QVector<QFileInfo> tracks = document->getAudioTracks();
        if (!tracks.isEmpty()) {
            Row sound;
            sound.sound = tracks.first().completeBaseName();
            rows << sound;
        }
    }
    if (rowOf(selectedNode) < 0) {
        selectedNode = nullptr;
        selected.clear();
    }
    firstRow = qBound(0, firstRow, maxFirstRow());
    const int current = rowOf(active);
    if (current >= 0 && current < firstRow) firstRow = current;
    fitHeight();
    q->update();
}

void KisStudioTimeline::Private::fitHeight()
{
    // as tall as its rows, up to a few, so a single drawing doesn't take a strip of the canvas;
    // a height dragged by hand lasts until the rows change
    const int shown = qBound(1, int(rows.size()), 6);
    if (shown == fittedRows || !q->isVisible()) return;
    QWidget *parent = q->parentWidget();
    while (parent && !qobject_cast<QDockWidget *>(parent)) parent = parent->parentWidget();
    QDockWidget *dock = qobject_cast<QDockWidget *>(parent);
    if (!dock || dock->isFloating()) return;
    fittedRows = shown;
    const int height = rulerHeight + shown * rowHeight + KisModernStyle::space1 + dock->height() - q->height();
    // held over the canvas, its holder takes the height
    if (QMainWindow *window = qobject_cast<QMainWindow *>(dock->parentWidget())) window->resizeDocks({dock}, {height}, Qt::Vertical);
    else dock->setProperty("studioFitHeight", height);
}

void KisStudioTimeline::Private::updateButtons()
{
    const QColor ink = q->palette().color(QPalette::WindowText);
    play->setIcon(playIcon(playing(), ink, q->devicePixelRatioF()));
    play->setToolTip(playing() ? i18nc("@info:tooltip", "Pause") : i18nc("@info:tooltip", "Play"));
    KisAction *onionToggle = action(QStringLiteral("toggle_onion_skin"));
    onion->setChecked(onionToggle && onionToggle->isChecked());
}

void KisStudioTimeline::Private::followPlayhead()
{
    const qreal x = frameX(now());
    const qreal room = q->width() - nameWidth;
    if (room <= frameWidth) return;
    if (x < nameWidth) {
        scrollX = qMax<qreal>(0, now() * frameWidth - room * 0.1);
    } else if (x + frameWidth > q->width()) {
        scrollX = qMax<qreal>(0, (now() + 1) * frameWidth - room * 0.9);
    }
}

void KisStudioTimeline::Private::seek(int frame, bool finalize)
{
    if (!canvas) return;
    KisPart::instance()->playbackEngine()->seek(frame, finalize ? SEEK_FINALIZE | SEEK_PUSH_AUDIO : SeekOptionFlags(SEEK_PUSH_AUDIO));
}

void KisStudioTimeline::Private::applySettings(int newFps, int start, int end)
{
    KisImageSP image = this->image();
    if (!image) return;
    const KisTimeSpan now = range();
    if (newFps == fps() && start == now.start() && end == now.end()) return;
    KisImageAnimSettingCommand::Settings settings = {newFps, start, end};
    auto *command = new KisImageAnimSettingCommand(image->animationInterface(), settings);
    KisProcessingApplicator applicator(image, nullptr, KisProcessingApplicator::NONE, KisImageSignalVector(), command->text(), nullptr, command->id());
    applicator.applyCommand(command);
    applicator.end();
}

void KisStudioTimeline::Private::addDrawing(KisNodeSP node, int time, bool copy)
{
    KisImageSP image = this->image();
    if (!image || !node) return;
    if (node != activeNode()) canvas->viewManager()->nodeManager()->slotUiActivatedNode(node);
    KisAnimUtils::createKeyframeLazy(image, node, KisKeyframeChannel::Raster.id(), time, copy);
    seek(time, true);
}

void KisStudioTimeline::Private::removeKeys(KisNodeSP node, const QList<int> &keys)
{
    KisImageSP image = this->image();
    if (!image || !node || keys.isEmpty()) return;
    KisAnimUtils::FrameItemList items;
    const QMap<QString, KisKeyframeChannel *> channels = node->keyframeChannels();
    for (int key : keys) {
        for (auto it = channels.constBegin(); it != channels.constEnd(); ++it) {
            if (it.value()->keyframeAt(key)) items << KisAnimUtils::FrameItem(node, it.key(), key);
        }
    }
    KisAnimUtils::removeKeyframes(image, items);
    if (node == selectedNode) selected.clear();
}

void KisStudioTimeline::Private::moveKeys(KisNodeSP node, const QList<int> &keys, int by)
{
    KisImageSP image = this->image();
    if (!image || !node || keys.isEmpty() || !by) return;
    // every channel's keys at those times go along, as Krita's timeline moves a whole frame
    KisAnimUtils::FrameMovePairList moves;
    const QMap<QString, KisKeyframeChannel *> channels = node->keyframeChannels();
    for (int key : keys) {
        for (auto it = channels.constBegin(); it != channels.constEnd(); ++it) {
            if (!it.value()->keyframeAt(key)) continue;
            moves << std::make_pair(KisAnimUtils::FrameItem(node, it.key(), key), KisAnimUtils::FrameItem(node, it.key(), key + by));
        }
    }
    KUndo2Command *command = nullptr;
    {
        KisImageBarrierLock lock(image);
        command = KisAnimUtils::createMoveKeyframesCommand(moves, false, false, nullptr);
    }
    if (command) {
        KisProcessingApplicator::runSingleCommandStroke(image, command, KisStrokeJobData::BARRIER, KisStrokeJobData::EXCLUSIVE);
    }
}

void KisStudioTimeline::Private::toggleDock(const QString &id)
{
    KisMainWindow *window = canvas ? canvas->viewManager()->mainWindow() : nullptr;
    if (QDockWidget *dock = window ? window->dockWidget(id) : nullptr) dock->setVisible(!dock->isVisible());
}

void KisStudioTimeline::Private::showMore()
{
    if (!canvas) return;
    QMenu menu(q);
    menu.addAction(i18nc("@action:inmenu", "Onion skin settings"), q, [this]() { toggleDock(QStringLiteral("OnionSkinsDocker")); });

    QAction *autoKey = menu.addAction(i18nc("@action:inmenu painting on a held frame makes it a new frame", "Drawing makes a new frame"));
    autoKey->setCheckable(true);
    autoKey->setChecked(KisImageConfig(true).autoKeyEnabled());
    QObject::connect(autoKey, &QAction::toggled, q, [](bool on) {
        KisImageConfig(false).setAutoKeyEnabled(on);
        KisImageConfigNotifier::instance()->notifyAutoKeyFrameConfigurationChanged();
    });

    QMenu *speed = menu.addMenu(i18nc("@title:menu playback speed", "Speed"));
    auto *speeds = new QActionGroup(speed);
    const int percent = qRound(canvas->animationState()->playbackSpeed() * 100);
    for (int value : {25, 50, 100, 200}) {
        QAction *choice = speed->addAction(i18nc("@action:inmenu playback speed", "%1%", value));
        choice->setCheckable(true);
        choice->setChecked(value == percent);
        speeds->addAction(choice);
        QPointer<KisCanvas2> canvas = this->canvas;
        QObject::connect(choice, &QAction::triggered, q, [canvas, value]() {
            if (canvas) canvas->animationState()->setPlaybackSpeed(value / 100.0);
        });
    }
    KisPlaybackEngine *engine = KisPart::instance()->playbackEngine();
    QAction *drop = menu.addAction(i18nc("@action:inmenu playback skips frames it can't show in time", "Keep time, skip frames"));
    drop->setCheckable(true);
    drop->setChecked(engine->dropFrames());
    QObject::connect(drop, &QAction::toggled, engine, &KisPlaybackEngine::setDropFramesMode);

    if (engine->supportsAudio()) {
        menu.addSeparator();
        KisDocument *document = canvas->imageView()->document();
        const bool hasSound = document && !document->getAudioTracks().isEmpty();
        menu.addAction(hasSound ? i18nc("@action:inmenu", "Change sound…") : i18nc("@action:inmenu", "Add sound…"), q, [this, document]() {
            if (!document) return;
            const QString file = KisImportExportManager::askForAudioFileName(QStandardPaths::writableLocation(QStandardPaths::MusicLocation), q);
            if (QFileInfo(file).exists()) document->setAudioTracks({QFileInfo(file)});
        });
        if (hasSound) {
            QAction *mute = menu.addAction(i18nc("@action:inmenu", "Mute"));
            mute->setCheckable(true);
            mute->setChecked(engine->isMute());
            QObject::connect(mute, &QAction::toggled, engine, &KisPlaybackEngine::setMute);
            menu.addAction(i18nc("@action:inmenu", "Remove sound"), q, [document]() { document->setAudioTracks({}); });
        }
    }

    menu.addSeparator();
    menu.addAction(i18nc("@action:inmenu the animation curves panel", "Curves"), q, [this]() { toggleDock(QStringLiteral("AnimationCurvesDocker")); });
    if (KisAction *render = action(QStringLiteral("render_animation"))) {
        menu.addAction(i18nc("@action:inmenu", "Export animation…"), render, &QAction::trigger);
    }
    menu.exec(more->mapToGlobal(QPoint(0, more->height())));
}

void KisStudioTimeline::Private::showFrameMenu(int rowIndex, int frame, const QPoint &globalPos)
{
    const Row row = rows[rowIndex];
    if (!row.node) return;
    const bool drawings = row.channel == KisKeyframeChannel::Raster.id();
    const int index = keyIndexAt(row.keys, frame);
    const bool keyHere = row.keys.contains(frame);
    QList<int> chosen = row.node == selectedNode ? selected.values() : QList<int>();
    if (index >= 0 && !chosen.contains(row.keys[index])) chosen = {row.keys[index]};

    QMenu menu(q);
    KisNodeSP node = row.node;
    if (drawings && !keyHere) {
        menu.addAction(i18nc("@action:inmenu", "New drawing"), q, [this, node, frame]() { addDrawing(node, frame, false); });
        if (index >= 0) {
            menu.addAction(i18nc("@action:inmenu a new frame showing the same drawing", "Copy of drawing"), q, [this, node, frame]() { addDrawing(node, frame, true); });
        }
    }
    if (!chosen.isEmpty()) {
        menu.addAction(i18ncp("@action:inmenu", "Delete drawing", "Delete drawings", chosen.size()), q, [this, node, chosen]() { removeKeys(node, chosen); });
    }
    if (index >= 0) {
        menu.addSeparator();
        const int key = row.keys[index];
        QList<int> later;
        for (int k : row.keys) {
            if (k > key) later << k;
        }
        if (!later.isEmpty()) {
            menu.addAction(i18nc("@action:inmenu show this drawing one frame longer", "Hold longer"), q, [this, node, later]() { moveKeys(node, later, 1); });
            if (later.first() - key > 1) {
                menu.addAction(i18nc("@action:inmenu show this drawing one frame shorter", "Hold shorter"), q, [this, node, later]() { moveKeys(node, later, -1); });
            }
        }
    }
    if (!menu.isEmpty()) menu.exec(globalPos);
}

KisStudioTimeline::KisStudioTimeline(QWidget *parent)
    : QWidget(parent)
    , d(new Private(this))
{
    setMouseTracking(true);
    setFocusPolicy(Qt::ClickFocus);
    KisModernStyle::setWheelValue(this);

    auto button = [this](const QString &tip) {
        auto *b = new QToolButton(this);
        b->setAutoRaise(true);
        b->setFixedSize(buttonSide, buttonSide);
        b->setIconSize(QSize(buttonSide, buttonSide) - QSize(4, 4));
        b->setToolTip(tip);
        return b;
    };
    d->play = button(i18nc("@info:tooltip", "Play"));
    d->play->setIconSize(QSize(buttonSide, buttonSide));
    connect(d->play, &QToolButton::clicked, this, [this]() {
        if (d->canvas) KisPart::instance()->playbackEngine()->playPause();
    });

    d->onion = button(i18nc("@info:tooltip", "Onion skins"));
    d->onion->setObjectName(QStringLiteral("btnOnionSkinsMenu"));
    d->onion->setCheckable(true);
    d->onion->setProperty(KisModernStyle::tabButtonProperty, true);
    d->onion->setIcon(KisIconUtils::loadIcon(QStringLiteral("studio_onion")));
    d->onion->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(d->onion, &QToolButton::clicked, this, [this]() {
        if (KisAction *toggle = d->action(QStringLiteral("toggle_onion_skin"))) toggle->trigger();
        d->updateButtons();
    });
    connect(d->onion, &QToolButton::customContextMenuRequested, this, [this]() { d->toggleDock(QStringLiteral("OnionSkinsDocker")); });

    d->more = button(QString());
    d->more->setIcon(KisIconUtils::loadIcon(QStringLiteral("studio_more")));
    connect(d->more, &QToolButton::clicked, this, [this]() { d->showMore(); });

    d->rebuildSoon.setSingleShot(true);
    d->rebuildSoon.setInterval(0);
    connect(&d->rebuildSoon, &QTimer::timeout, this, [this]() { d->rebuild(); });
    // drawings turn empty or not as they are painted; once in a while is enough
    d->repaintSoon.setSingleShot(true);
    d->repaintSoon.setInterval(250);
    connect(&d->repaintSoon, &QTimer::timeout, this, qOverload<>(&QWidget::update));

    d->updateButtons();
    setEnabled(false);
}

KisStudioTimeline::~KisStudioTimeline()
{
    for (const QMetaObject::Connection &connection : d->connections) disconnect(connection);
    for (const QMetaObject::Connection &connection : d->channelConnections) disconnect(connection);
}

QToolButton *KisStudioTimeline::onionButton() const
{
    return d->onion;
}

void KisStudioTimeline::setCanvas(KisCanvas2 *canvas)
{
    // a closed image's canvas is null already, its layers still in the rows
    if (d->canvas == canvas && (canvas || d->rows.isEmpty())) return;
    for (const QMetaObject::Connection &connection : d->connections) disconnect(connection);
    d->connections.clear();
    d->canvas = canvas;
    d->selectedNode = nullptr;
    d->selected.clear();
    d->drag = Drag::None;
    setEnabled(canvas && canvas->image());
    if (canvas && canvas->image()) {
        KisImageSP image = canvas->image();
        KisImageAnimationInterface *anim = image->animationInterface();
        auto rebuild = [this]() { d->scheduleRebuild(); };
        auto repaint = [this]() { update(); };
        d->connections << connect(anim, &KisImageAnimationInterface::sigUiTimeChanged, this, [this]() {
            d->followPlayhead();
            update();
        });
        d->connections << connect(anim, &KisImageAnimationInterface::sigDocumentRangeChanged, this, repaint);
        d->connections << connect(anim, &KisImageAnimationInterface::sigPlaybackRangeChanged, this, repaint);
        d->connections << connect(anim, &KisImageAnimationInterface::sigFramerateChanged, this, repaint);
        d->connections << connect(anim, &KisImageAnimationInterface::sigKeyframeAdded, this, rebuild);
        d->connections << connect(anim, &KisImageAnimationInterface::sigKeyframeRemoved, this, rebuild);
        d->connections << connect(image.data(), &KisImage::sigNodeAddedAsync, this, rebuild);
        d->connections << connect(image.data(), &KisImage::sigRemoveNodeAsync, this, rebuild);
        d->connections << connect(image.data(), &KisImage::sigLayersChangedAsync, this, rebuild);
        // a layer's first key makes its channel, which nothing else announces
        d->connections << connect(image.data(), &KisImage::sigImageModified, this, rebuild);
        d->connections << connect(image.data(), &KisImage::sigImageModifiedWithoutUndo, this, rebuild);
        d->connections << connect(image.data(), &KisImage::sigImageUpdated, this, [this]() {
            if (!d->repaintSoon.isActive()) d->repaintSoon.start();
        });
        d->connections << connect(canvas->viewManager()->nodeManager(), &KisNodeManager::sigNodeActivated, this, rebuild);
        d->connections << connect(canvas->animationState(), &KisCanvasAnimationState::sigPlaybackStateChanged, this, [this]() { d->updateButtons(); });
        if (KisDocument *document = canvas->imageView()->document()) {
            d->connections << connect(document, &KisDocument::sigAudioTracksChanged, this, rebuild);
        }
        if (KisAction *onion = d->action(QStringLiteral("toggle_onion_skin"))) {
            d->connections << connect(onion, &QAction::toggled, this, [this]() { d->updateButtons(); });
        }
    }
    d->rebuild();
    d->updateButtons();
}

void KisStudioTimeline::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    d->fittedRows = 0;
    QTimer::singleShot(0, this, [this]() { d->fitHeight(); });
}

QSize KisStudioTimeline::sizeHint() const
{
    return QSize(560, rulerHeight + 4 * rowHeight + KisModernStyle::space1);
}

QSize KisStudioTimeline::minimumSizeHint() const
{
    return QSize(nameWidth + 120, rulerHeight + rowHeight);
}

void KisStudioTimeline::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    const int top = (rulerHeight - buttonSide) / 2;
    d->play->move(KisModernStyle::space1, top);
    d->onion->move(d->play->geometry().right() + 1 + KisModernStyle::hairline, top);
    d->more->move(width() - buttonSide - KisModernStyle::space1, top);
    d->firstRow = qBound(0, d->firstRow, d->maxFirstRow());
}

void KisStudioTimeline::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) d->updateButtons();
}

void KisStudioTimeline::paintEvent(QPaintEvent *)
{
    if (!d->image()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QPalette pal = palette();
    const QColor ink = pal.color(QPalette::WindowText);
    const QColor quiet = KisModernStyle::secondaryInk(ink);
    const QColor accent = KisModernStyle::hasAccent(pal) ? pal.color(QPalette::Highlight) : ink;
    const KisTimeSpan range = d->range();
    const int start = range.start();
    const int end = range.end();
    const int now = d->now();
    const qreal fw = d->frameWidth;
    const QFont small = KisModernStyle::textFont(font(), 0.85);
    const QFontMetricsF metrics(small);

    // a label every so many frames, far enough apart to read
    int step = 1;
    for (int candidate : {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000}) {
        step = candidate;
        if (candidate * fw >= metrics.horizontalAdvance(QStringLiteral("0000"))) break;
    }
    const int firstFrame = d->frameAt(nameWidth);
    const int lastFrame = d->frameAt(width()) + 1;

    // the frame rate, a value dragged or typed in place
    {
        const QRectF rect = d->fpsRect();
        if (d->hoverFps || d->drag == Drag::Fps) p.fillPath(KisModernStyle::squircle(rect, KisModernStyle::cornerRadius), withAlpha(ink, 0.08));
        p.setFont(small);
        p.setPen(ink);
        p.drawText(rect, Qt::AlignCenter, i18nc("@label frames per second", "%1 fps", d->fps()));
    }

    // the ruler: what plays is its bright part, its ends drag
    {
        p.save();
        p.setClipRect(QRectF(nameWidth, 0, d->rulerRight() - nameWidth, rulerHeight));
        const QRectF played(d->frameX(start), KisModernStyle::space1, (end + 1 - start) * fw, rulerHeight - 2 * KisModernStyle::space1);
        p.fillPath(KisModernStyle::squircle(played, KisModernStyle::cornerRadius), withAlpha(ink, 0.09));
        for (int side : {-1, 1}) {
            const qreal x = side < 0 ? played.left() + 3 : played.right() - 3;
            const QRectF handle(x - 1, played.top() + KisModernStyle::space1, 2, played.height() - 2 * KisModernStyle::space1);
            const bool lit = d->hoverHandle == side || (side < 0 ? d->drag == Drag::RangeStart : d->drag == Drag::RangeEnd);
            p.fillPath(KisModernStyle::squircle(handle, 1), withAlpha(ink, lit ? 0.85 : 0.35));
        }
        p.setFont(small);
        const QString nowText = QString::number(now);
        const qreal tabWidth = qMax(fw, metrics.horizontalAdvance(nowText) + KisModernStyle::space2);
        const QRectF tab(d->frameX(now) + fw / 2 - tabWidth / 2, (rulerHeight - 18) / 2.0, tabWidth, 18);
        p.setPen(quiet);
        for (int frame = firstFrame - firstFrame % step; frame <= lastFrame; frame += step) {
            const QRectF cell(d->frameX(frame) + fw / 2 - 20, 0, 40, rulerHeight);
            if (qAbs(cell.center().x() - tab.center().x()) < tabWidth / 2 + metrics.horizontalAdvance(QString::number(frame)) / 2 + 2) continue;
            p.drawText(cell, Qt::AlignCenter, QString::number(frame));
        }
        p.fillPath(KisModernStyle::squircle(tab, KisModernStyle::cornerRadius), accent);
        // the panel's own color is glass, so the number takes whichever of black and white stands out
        p.setPen(KisModernStyle::hasAccent(pal) ? pal.color(QPalette::HighlightedText) : (ink.lightnessF() > 0.5 ? QColor(Qt::black) : QColor(Qt::white)));
        p.drawText(tab, Qt::AlignCenter, nowText);
        p.restore();
    }

    // the rows
    const KisNodeSP active = d->activeNode();
    KisNodeViewColorScheme *scheme = KisNodeViewColorScheme::instance();
    p.save();
    p.setClipRect(QRect(0, rulerHeight, width(), height() - rulerHeight));
    for (int i = d->firstRow; i < d->rows.size(); i++) {
        const qreal top = d->rowTop(i);
        if (top > height()) break;
        const Row &row = d->rows[i];
        const bool current = row.node && row.node == active;
        if (current) {
            const QRectF name(KisModernStyle::hairline, top + 1, nameWidth - KisModernStyle::hairline - KisModernStyle::space1, rowHeight - 2);
            p.fillPath(KisModernStyle::squircle(name, KisModernStyle::tileRadius), KisModernStyle::selectedRow(pal));
        }
        p.setFont(font());
        p.setPen(current ? KisModernStyle::selectedRowInk(pal) : (row.node ? ink : quiet));
        QRectF nameRect(KisModernStyle::space2, top, nameWidth - KisModernStyle::space2 - 2 * KisModernStyle::space1, rowHeight);
        if (d->showsPin(i)) {
            const QRectF pin = d->pinRect(i);
            nameRect.setRight(pin.left() - KisModernStyle::hairline);
            const bool pinned = row.node->isPinnedToTimeline();
            p.save();
            p.setOpacity(i == d->hoverPin ? 1.0 : 0.6);
            KisIconUtils::loadIcon(pinned ? QStringLiteral("studio_pin_on") : QStringLiteral("studio_pin")).paint(&p, pin.toRect());
            p.restore();
        }
        const QString name = row.node ? row.node->name() : row.sound;
        p.drawText(nameRect, Qt::AlignVCenter | Qt::AlignLeft, fontMetrics().elidedText(name, Qt::ElideRight, int(nameRect.width())));

        p.save();
        p.setClipRect(QRectF(nameWidth, top, width() - nameWidth, rowHeight), Qt::IntersectClip);
        // a faint line at each labelled frame, for reading time across rows
        for (int frame = firstFrame - firstFrame % step; frame <= lastFrame; frame += step) {
            p.fillRect(QRectF(d->frameX(frame), top + 4, 1, rowHeight - 8), withAlpha(ink, 0.06));
        }
        if (!row.node) {
            const QRectF strip(d->frameX(start) + 1, top + 8, (end + 1 - start) * fw - 2, rowHeight - 16);
            p.fillPath(KisModernStyle::squircle(strip, KisModernStyle::cornerRadius), withAlpha(ink, 0.12));
            p.restore();
            continue;
        }
        const QMap<int, int> shown = d->shownKeys(row);
        const QVector<int> keys = shown.keys().toVector();
        auto blocks = [&]() {
            for (int k = 0; k < keys.size(); k++) {
                const int own = shown.value(keys[k]);
                const bool heldLast = d->drag == Drag::Hold && d->holdLast && row.node == d->selectedNode && own == d->holdKey;
                const int until = heldLast ? d->holdEdge + d->delta : d->blockEnd(keys, k);
                const QRectF block(d->frameX(keys[k]) + 1, top + 3, (until - keys[k]) * fw - 2, rowHeight - 6);
                const int label = d->colorLabel(row, own);
                const QColor base = label > 0 ? scheme->colorFromLabelIndex(label) : ink;
                const bool chosen = row.node == d->selectedNode && d->selected.contains(own);
                const QPainterPath shape = KisModernStyle::squircle(block, qMin<qreal>(KisModernStyle::cornerRadius, block.width() / 2));
                if (d->emptyDrawing(row, own)) {
                    if (chosen) p.fillPath(shape, withAlpha(base, 0.25));
                    p.strokePath(shape, QPen(withAlpha(base, 0.45), 1));
                } else {
                    p.fillPath(shape, withAlpha(base, chosen ? (label > 0 ? 0.85 : 0.5) : (label > 0 ? 0.5 : 0.2)));
                }
                // where the drawing starts
                if (block.width() >= 8) {
                    const QRectF mark(block.left() + 3, block.top() + 4, 2.5, block.height() - 8);
                    p.fillPath(KisModernStyle::squircle(mark, 1.25), withAlpha(base, 0.9));
                }
            }
            for (int key : row.otherKeys) {
                p.setPen(Qt::NoPen);
                p.setBrush(withAlpha(ink, 0.6));
                p.drawEllipse(QPointF(d->frameX(key) + fw / 2, top + rowHeight - 5), 1.75, 1.75);
            }
        };
        // what lies outside the played range is dimmer
        const qreal playedLeft = d->frameX(start);
        const qreal playedRight = d->frameX(end + 1);
        p.save();
        p.setClipRect(QRectF(playedLeft, top, playedRight - playedLeft, rowHeight), Qt::IntersectClip);
        blocks();
        p.restore();
        p.save();
        p.setOpacity(0.4);
        p.setClipRect(QRectF(nameWidth, top, playedLeft - nameWidth, rowHeight), Qt::IntersectClip);
        blocks();
        p.restore();
        p.save();
        p.setOpacity(0.4);
        p.setClipRect(QRectF(playedRight, top, width() - playedRight, rowHeight), Qt::IntersectClip);
        blocks();
        p.restore();
        p.restore();
    }
    p.restore();

    // the playhead
    const qreal x = d->frameX(now) + fw / 2;
    if (x >= nameWidth && x <= width()) {
        p.fillRect(QRectF(x - 0.75, rulerHeight - 3, 1.5, height() - rulerHeight + 3), withAlpha(accent, 0.9));
    }

    const QRectF plus = d->plusRect();
    if (!plus.isNull()) {
        const QPainterPath shape = KisModernStyle::squircle(plus, KisModernStyle::cornerRadius);
        p.fillPath(shape, d->hoverPlus ? withAlpha(ink, 0.22) : withAlpha(pal.color(QPalette::Window), 0.75));
        p.strokePath(shape, QPen(withAlpha(ink, d->hoverPlus ? 0.6 : 0.3), 1));
        p.setPen(QPen(withAlpha(ink, d->hoverPlus ? 1.0 : 0.6), 1.5, Qt::SolidLine, Qt::RoundCap));
        const QPointF c = plus.center();
        p.drawLine(c - QPointF(4, 0), c + QPointF(4, 0));
        p.drawLine(c - QPointF(0, 4), c + QPointF(0, 4));
    }
}

bool KisStudioTimeline::event(QEvent *event)
{
    if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        const int row = d->rowAt(help->pos().y());
        if (row >= 0 && d->rows[row].node && d->pinRect(row).contains(help->pos())) {
            QToolTip::showText(help->globalPos(), d->rows[row].node->isPinnedToTimeline()
                ? i18nc("@info:tooltip", "Unpin: shows only while current")
                : i18nc("@info:tooltip", "Pin: stays in the timeline"), this, d->pinRect(row).toRect());
        } else {
            QToolTip::hideText();
        }
        return true;
    }
    // Delete removes the chosen drawings rather than clearing the layer
    if (event->type() == QEvent::ShortcutOverride) {
        auto *key = static_cast<QKeyEvent *>(event);
        if ((key->key() == Qt::Key_Delete || key->key() == Qt::Key_Backspace) && !d->selected.isEmpty()) {
            event->accept();
            return true;
        }
    }
    return QWidget::event(event);
}

void KisStudioTimeline::keyPressEvent(QKeyEvent *event)
{
    if ((event->key() == Qt::Key_Delete || event->key() == Qt::Key_Backspace) && !d->selected.isEmpty()) {
        d->removeKeys(d->selectedNode, d->selected.values());
        return;
    }
    QWidget::keyPressEvent(event);
}

void KisStudioTimeline::mousePressEvent(QMouseEvent *event)
{
    if (!d->image()) return;
    const QPoint pos = event->pos();
    d->pressPos = pos;
    d->delta = 0;
    const KisTimeSpan range = d->range();

    if (event->button() == Qt::RightButton) {
        if (d->fpsRect().contains(pos)) {
            d->applySettings(defaultFps, range.start(), range.end());
            return;
        }
        const int row = d->rowAt(pos.y());
        if (row >= 0 && pos.x() >= nameWidth) d->showFrameMenu(row, d->frameAt(pos.x()), event->globalPos());
        return;
    }
    if (event->button() != Qt::LeftButton) return;

    if (pos.y() < rulerHeight) {
        if (d->fpsRect().contains(pos)) {
            d->drag = Drag::Fps;
            d->valueAtPress = d->fps();
        } else if (pos.x() >= nameWidth && pos.x() < d->rulerRight()) {
            if (qAbs(pos.x() - d->frameX(range.start())) <= edgeReach) {
                d->drag = Drag::RangeStart;
            } else if (qAbs(pos.x() - d->frameX(range.end() + 1)) <= edgeReach) {
                d->drag = Drag::RangeEnd;
            } else {
                d->drag = Drag::Scrub;
                d->seek(d->frameAt(pos.x()), false);
            }
        }
        update();
        return;
    }

    int rowIndex = d->rowAt(pos.y());
    if (rowIndex < 0 || !d->rows[rowIndex].node) return;
    KisNodeSP node = d->rows[rowIndex].node;
    if (d->pinRect(rowIndex).contains(pos)) {
        node->setPinnedToTimeline(!node->isPinnedToTimeline());
        d->rebuild();
        return;
    }
    const QRectF plus = d->plusRect();
    if (!plus.isNull() && plus.contains(pos)) {
        d->addDrawing(node, d->now(), event->modifiers() & Qt::AltModifier);
        return;
    }
    if (node != d->activeNode()) {
        d->canvas->viewManager()->nodeManager()->slotUiActivatedNode(node);
        d->rebuild();
        rowIndex = d->rowOf(node);
        if (rowIndex < 0) return;
    }
    if (pos.x() < nameWidth) return;
    const QVector<int> &keys = d->rows[rowIndex].keys;
    const int frame = d->frameAt(pos.x());

    // a hold's right edge drags how long it shows; the drawings after it follow
    if (const int k = d->holdEdgeAt(keys, pos.x()); k >= 0) {
        d->drag = Drag::Hold;
        d->holdKey = keys[k];
        d->holdEdge = d->blockEnd(keys, k);
        d->holdLast = k + 1 == keys.size();
        d->selectedNode = node;
        d->selected = {keys[k]};
        update();
        return;
    }
    const int index = d->keyIndexAt(keys, frame);
    if (index >= 0) {
        const int key = keys[index];
        if (event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) {
            if (d->selectedNode != node) d->selected.clear();
            if (!d->selected.remove(key)) d->selected.insert(key);
        } else if (d->selectedNode != node || !d->selected.contains(key)) {
            d->selected = {key};
        }
        d->selectedNode = node;
    } else {
        d->selected.clear();
    }
    d->drag = Drag::Pending;
    d->pressFrame = frame;
    d->seek(frame, true);
    update();
}

void KisStudioTimeline::mouseMoveEvent(QMouseEvent *event)
{
    const QPoint pos = event->pos();
    if (d->drag == Drag::None) {
        const KisTimeSpan range = d->range();
        const bool inRuler = pos.y() < rulerHeight && pos.x() >= nameWidth && pos.x() < d->rulerRight();
        const int handle = !inRuler ? 0
            : qAbs(pos.x() - d->frameX(range.start())) <= edgeReach ? -1
            : qAbs(pos.x() - d->frameX(range.end() + 1)) <= edgeReach ? 1 : 0;
        const int row = d->rowAt(pos.y());
        const bool edge = row >= 0 && pos.x() >= nameWidth && d->rows[row].node && d->holdEdgeAt(d->rows[row].keys, pos.x()) >= 0;
        const int hoverPin = row >= 0 && d->rows[row].node && pos.x() < nameWidth ? row : -1;
        const QRectF plus = d->plusRect();
        const bool hoverPlus = !plus.isNull() && plus.contains(pos);
        const bool hoverFps = d->fpsRect().contains(pos);
        setCursor(handle || (edge && !hoverPlus) ? Qt::SizeHorCursor : Qt::ArrowCursor);
        if (handle != d->hoverHandle || hoverPlus != d->hoverPlus || hoverFps != d->hoverFps || hoverPin != d->hoverPin) {
            d->hoverHandle = handle;
            d->hoverPlus = hoverPlus;
            d->hoverFps = hoverFps;
            d->hoverPin = hoverPin;
            update();
        }
        return;
    }
    const KisTimeSpan range = d->range();
    const int frames = qRound((pos.x() - d->pressPos.x()) / d->frameWidth);
    switch (d->drag) {
    case Drag::Scrub:
        d->seek(d->frameAt(pos.x()), false);
        break;
    case Drag::RangeStart:
        d->applySettings(d->fps(), qMin(d->lineAt(pos.x()), range.end()), range.end());
        break;
    case Drag::RangeEnd:
        d->applySettings(d->fps(), range.start(), qMax(d->lineAt(pos.x()) - 1, range.start()));
        break;
    case Drag::Fps:
        d->applySettings(qBound(1, d->valueAtPress + (pos.x() - d->pressPos.x()) / 6, 240), range.start(), range.end());
        break;
    case Drag::Pending:
        if ((pos - d->pressPos).manhattanLength() < KisModernStyle::dragDistance(event) || d->selected.isEmpty()) break;
        d->drag = Drag::Move;
        Q_FALLTHROUGH();
    case Drag::Move:
    case Drag::Hold: {
        const int rowIndex = d->rowOf(d->selectedNode);
        if (rowIndex < 0) break;
        const Row &row = d->rows[rowIndex];
        if (d->drag == Drag::Hold && d->holdLast) {
            // the last drawing ends where it is let go; an empty drawing beside it can't be cut shorter, nor can a
            // value (a group's opacity), which has no empty drawing to end it
            const bool endless = row.channel != KisKeyframeChannel::Raster.id() || d->emptyDrawing(row, d->holdKey);
            d->delta = qMax(frames, endless ? 0 : d->holdKey + 1 - d->holdEdge);
        } else {
            const QSet<int> moving = d->movingKeys(row, d->drag);
            if (moving.isEmpty()) break;
            const QSet<int> staying = d->allTimes(row) - moving;
            const int first = *std::min_element(moving.begin(), moving.end());
            // a hold shortens until the next drawing meets it; a block goes no earlier than frame 0
            const int least = d->drag == Drag::Hold ? d->holdKey + 1 - first : -first;
            d->delta = freeShift(moving, staying, frames, least);
        }
        update();
        break;
    }
    case Drag::None:
        break;
    }
}

void KisStudioTimeline::mouseReleaseEvent(QMouseEvent *event)
{
    const Drag drag = d->drag;
    const int delta = d->delta;
    d->drag = Drag::None;
    d->delta = 0;
    if (drag == Drag::Scrub) d->seek(d->frameAt(event->pos().x()), true);
    if (drag == Drag::Hold && d->holdLast && delta && d->selectedNode && d->image()) {
        const int end = d->holdEdge + delta;
        const KisTimeSpan range = d->range();
        if (delta > 0) {
            // held past the end, the animation grows to show it
            if (end - 1 > range.end()) d->applySettings(d->fps(), range.start(), end - 1);
        } else {
            // cut short, an empty drawing takes over where it ends
            KisAnimUtils::createKeyframeLazy(d->image(), d->selectedNode, KisKeyframeChannel::Raster.id(), end, false);
        }
    } else if ((drag == Drag::Move || drag == Drag::Hold) && delta && d->selectedNode) {
        const int row = d->rowOf(d->selectedNode);
        const QList<int> keys = row >= 0 ? d->movingKeys(d->rows[row], drag).values() : QList<int>();
        d->moveKeys(d->selectedNode, keys, delta);
        if (drag == Drag::Move) {
            QSet<int> moved;
            for (int key : d->selected) moved.insert(key + delta);
            d->selected = moved;
            d->seek(d->pressFrame + delta, true);
        }
    }
    update();
}

void KisStudioTimeline::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (!d->image() || !d->fpsRect().contains(event->pos())) {
        mousePressEvent(event);
        return;
    }
    QPointer<KisStudioTimeline> self(this);
    KisStudioInlineEdit::open(this, d->fpsRect().toRect(), QString::number(d->fps()), Qt::AlignCenter, KisModernStyle::textFont(font(), 0.85),
                              [self](const QString &typed) {
                                  if (!self) return;
                                  bool ok = false;
                                  const int value = typed.trimmed().section(QLatin1Char(' '), 0, 0).toInt(&ok);
                                  const KisTimeSpan range = self->d->range();
                                  if (ok) self->d->applySettings(qBound(1, value, 240), range.start(), range.end());
                              });
}

void KisStudioTimeline::wheelEvent(QWheelEvent *event)
{
    if (!d->image()) return;
    const QPointF pos = event->position();
    const QPoint angle = event->angleDelta();
    if (event->modifiers() & Qt::ControlModifier) {
        const int steps = KisModernStyle::wheelSteps(event, this);
        const qreal anchor = (pos.x() - nameWidth + d->scrollX) / d->frameWidth;
        d->frameWidth = qBound<qreal>(minFrameWidth, qRound(d->frameWidth * std::pow(1.25, steps)), maxFrameWidth);
        d->scrollX = qMax<qreal>(0, anchor * d->frameWidth - (pos.x() - nameWidth));
    } else if (d->fpsRect().contains(pos)) {
        const KisTimeSpan range = d->range();
        d->applySettings(qBound(1, d->fps() + KisModernStyle::wheelSteps(event, this), 240), range.start(), range.end());
    } else if (!(event->modifiers() & Qt::ShiftModifier) && qAbs(angle.y()) > qAbs(angle.x()) && pos.y() >= rulerHeight && d->maxFirstRow() > 0) {
        d->firstRow = qBound(0, d->firstRow - KisModernStyle::wheelSteps(event, this), d->maxFirstRow());
    } else {
        const int delta = angle.x() ? angle.x() : angle.y();
        d->scrollX = qMax<qreal>(0, d->scrollX - delta / 120.0 * d->frameWidth * 3);
    }
    event->accept();
    update();
}

void KisStudioTimeline::leaveEvent(QEvent *event)
{
    QWidget::leaveEvent(event);
    if (d->hoverPlus || d->hoverFps || d->hoverHandle || d->hoverPin >= 0) {
        d->hoverPin = -1;
        d->hoverPlus = d->hoverFps = false;
        d->hoverHandle = 0;
        update();
    }
}
