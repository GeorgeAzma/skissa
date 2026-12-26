/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#include "KisStudioHistoryModel.h"

#include <QItemSelectionModel>
#include <QMutexLocker>
#include <QSet>

#include <KisStudioStepName.h>
#include <klocalizedstring.h>

#include "kis_image.h"
#include "kis_paint_device.h"
#include "kis_pixel_selection.h"
#include "kis_selection.h"

namespace
{
/// Sizes the pictures are kept at: the whole image for the history line's preview, the change for the list
constexpr int wholeSize = 128;
constexpr int changeSize = 96;
constexpr int selectionSize = 64;

int mergedCommands(const KUndo2Command *command)
{
    int count = 1;
    Q_FOREACH (const KUndo2Command *merged, command->mergeCommandsVector()) count += mergedCommands(merged);
    return count;
}

/// Where two pictures of one size differ, in their pixels
QRect difference(const QImage &before, const QImage &after)
{
    const QImage a = before.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const QImage b = after.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    constexpr int tolerance = 4;
    int left = a.width(), right = -1, top = a.height(), bottom = -1;
    for (int y = 0; y < a.height(); y++) {
        const QRgb *p = reinterpret_cast<const QRgb *>(a.constScanLine(y));
        const QRgb *q = reinterpret_cast<const QRgb *>(b.constScanLine(y));
        for (int x = 0; x < a.width(); x++) {
            if (p[x] == q[x]) continue;
            if (qAbs(qRed(p[x]) - qRed(q[x])) <= tolerance && qAbs(qGreen(p[x]) - qGreen(q[x])) <= tolerance
                && qAbs(qBlue(p[x]) - qBlue(q[x])) <= tolerance && qAbs(qAlpha(p[x]) - qAlpha(q[x])) <= tolerance) continue;
            left = qMin(left, x);
            right = qMax(right, x);
            top = qMin(top, y);
            bottom = qMax(bottom, y);
        }
    }
    return right < 0 ? QRect() : QRect(QPoint(left, top), QPoint(right, bottom));
}

/// A square around \p area with a little of what surrounds it, within \p bounds
QRect squareAround(const QRect &area, const QRect &bounds)
{
    const int most = qMin(bounds.width(), bounds.height());
    const int side = qBound(qMin(changeSize, most), qRound(qMax(area.width(), area.height()) * 1.3), most);
    const QPoint center = area.center();
    return QRect(qBound(bounds.left(), center.x() - side / 2, bounds.right() + 1 - side),
                 qBound(bounds.top(), center.y() - side / 2, bounds.bottom() + 1 - side), side, side);
}

QImage squareOf(const QImage &whole)
{
    const int side = qMin(whole.width(), whole.height());
    return whole.copy((whole.width() - side) / 2, (whole.height() - side) / 2, side, side);
}

QImage picture(KisPaintDeviceSP device, const QRect &area, int size)
{
    const QSize fitted = area.size().scaled(QSize(size, size), Qt::KeepAspectRatio).boundedTo(area.size()).expandedTo(QSize(1, 1));
    return device->createThumbnailUncached(fitted.width(), fitted.height(), area);
}

/// What is outside \p mask shown faintly
QImage dimmedOutside(const QImage &picture, const QImage &mask)
{
    QImage result = picture.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const QImage inside = mask.convertToFormat(QImage::Format_ARGB32);
    if (inside.size() != result.size()) return result;
    for (int y = 0; y < result.height(); y++) {
        QRgb *pixel = reinterpret_cast<QRgb *>(result.scanLine(y));
        const QRgb *in = reinterpret_cast<const QRgb *>(inside.constScanLine(y));
        for (int x = 0; x < result.width(); x++) {
            const int keep = 64 + qRed(in[x]) * 191 / 255;
            pixel[x] = qRgba(qRed(pixel[x]) * keep / 255, qGreen(pixel[x]) * keep / 255, qBlue(pixel[x]) * keep / 255,
                             qAlpha(pixel[x]) * keep / 255);
        }
    }
    return result;
}
} // namespace

KisStudioHistoryModel::KisStudioHistoryModel(QObject *parent)
    : QAbstractListModel(parent)
    , m_selection(new QItemSelectionModel(this, this))
{
    m_whenIdle.setInterval(8);
    connect(&m_whenIdle, &QTimer::timeout, this, &KisStudioHistoryModel::takePictures);
    m_travel.setInterval(4);
    connect(&m_travel, &QTimer::timeout, this, &KisStudioHistoryModel::travel);
}

KisStudioHistoryModel::~KisStudioHistoryModel() = default;

void KisStudioHistoryModel::setDevicePixelRatio(qreal ratio)
{
    m_ratio = ratio;
}

QItemSelectionModel *KisStudioHistoryModel::selectionModel() const
{
    return m_selection;
}

void KisStudioHistoryModel::setCanvas(KisCanvas2 *canvas, KUndo2QStack *stack)
{
    m_canvas = canvas;
    if (stack == m_stack && stack) {
        watchImage();
        return;
    }

    if (m_stack) disconnect(m_stack, &KUndo2QStack::indexChanged, this, &KisStudioHistoryModel::sync);
    if (m_stack) disconnect(m_stack, &KUndo2QStack::canRedoChanged, this, &KisStudioHistoryModel::sync);
    m_goal = -1;
    m_travel.stop();
    m_wanted.clear();

    beginResetModel();
    m_stack = stack;
    m_steps.clear();
    m_current = 0;
    endResetModel();

    if (stack) {
        connect(stack, &KUndo2QStack::indexChanged, this, &KisStudioHistoryModel::sync);
        connect(stack, &KUndo2QStack::canRedoChanged, this, &KisStudioHistoryModel::sync);
        // the pictures of the other open images stay for when they are gone back to
        if (!m_pictures.contains(stack)) {
            m_pictures.insert(stack, {});
            connect(stack, &QObject::destroyed, this, [this](QObject *gone) {
                m_pictures.remove(gone);
                if (!m_stack) setCanvas(m_canvas, nullptr);
            });
        }
    }
    sync();
}

int KisStudioHistoryModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_steps.size();
}

QVariant KisStudioHistoryModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_steps.size()) return {};
    const Step &step = m_steps[index.row()];
    if (role == Qt::DisplayRole) return step.name;
    if (role != Qt::DecorationRole && role != ChangeRole) return {};

    const auto pictures = m_pictures.constFind(m_stack.data());
    if (pictures == m_pictures.constEnd()) return {};
    const auto found = pictures->constFind(step.command);
    if (found == pictures->constEnd()) return {};
    const QImage &image = role == ChangeRole ? found->change : found->whole;
    return image.isNull() ? QVariant() : QVariant(image);
}

int KisStudioHistoryModel::step() const
{
    return m_goal >= 0 ? m_goal : m_current;
}

const KUndo2Command *KisStudioHistoryModel::currentCommand() const
{
    return m_current > 0 && m_current < m_steps.size() ? m_steps[m_current].command : nullptr;
}

void KisStudioHistoryModel::sync()
{
    watchImage();

    QVector<Step> steps;
    if (m_stack) {
        const int count = m_stack->count();
        steps.reserve(count + 1);
        // the image as it was before any step
        steps.append({nullptr, i18nc("@item:inlistbox the image before any undoable step", "Opened")});
        QHash<const KUndo2Command *, QString> known;
        for (const Step &step : qAsConst(m_steps)) known.insert(step.command, step.name);
        for (int i = 0; i < count; i++) {
            const KUndo2Command *command = m_stack->command(i);
            if (!command) break;
            // only the newest can still change, by a step merged into it
            const auto name = i < count - 2 ? known.constFind(command) : known.constEnd();
            steps.append({command, name != known.constEnd()
                              ? *name
                              : KisStudioStepName::of(command->text().toString(), command->isMerged() ? mergedCommands(command) : 0)});
        }
    }

    const int oldCurrent = m_current;
    bool added = false;
    if (m_steps.isEmpty() || steps.isEmpty()) {
        if (!m_steps.isEmpty() || !steps.isEmpty()) {
            beginResetModel();
            m_steps = steps;
            endResetModel();
        }
    } else {
        // the oldest go past the undo limit
        int dropped = 0;
        if (steps.size() > 1) {
            while (1 + dropped < m_steps.size() && m_steps[1 + dropped].command != steps[1].command) dropped++;
            if (1 + dropped >= m_steps.size()) dropped = 0;
        }
        if (dropped > 0) {
            beginRemoveRows({}, 1, dropped);
            m_steps.remove(1, dropped);
            endRemoveRows();
        }
        int same = 0;
        while (same < m_steps.size() && same < steps.size() && m_steps[same].command == steps[same].command) same++;
        if (same < m_steps.size()) {
            beginRemoveRows({}, same, m_steps.size() - 1);
            m_steps.resize(same);
            endRemoveRows();
        }
        for (int row = 0; row < same; row++) {
            if (m_steps[row].name == steps[row].name) continue;
            m_steps[row].name = steps[row].name;
            Q_EMIT dataChanged(index(row), index(row));
        }
        if (same < steps.size()) {
            added = true;
            beginInsertRows({}, same, steps.size() - 1);
            m_steps = steps;
            endInsertRows();
        }
    }

    m_current = m_stack ? qBound(0, m_stack->index(), qMax(0, m_steps.size() - 1)) : 0;
    const bool newest = m_current > 0 && m_current == m_steps.size() - 1;
    if (added) m_goal = -1;

    if (m_stack) {
        Pictures &pictures = m_pictures[m_stack.data()];
        QSet<const KUndo2Command *> here;
        for (const Step &step : qAsConst(m_steps)) here.insert(step.command);
        for (auto it = pictures.begin(); it != pictures.end();) {
            if (here.contains(it.key())) ++it;
            else it = pictures.erase(it);
        }

        const KUndo2Command *command = currentCommand();
        if (newest && (added || m_current == oldCurrent)) {
            const QRect redrawn = takeRedrawn();
            if (!m_wanted.isEmpty() && m_wanted.last().command == command) m_wanted.last().area |= redrawn;
            // a step merged into the newest one: its picture again
            else if (added || !redrawn.isEmpty()) m_wanted.append({command, redrawn, true});
        } else {
            // the image is elsewhere now: only what it shows can be pictured
            m_wanted.clear();
            m_wanted.append({command, QRect(), false});
        }
        if (!m_wanted.isEmpty()) m_whenIdle.start();
    }

    const QModelIndex current = index(m_current);
    if (current.isValid()) m_selection->setCurrentIndex(current, QItemSelectionModel::ClearAndSelect);
    else m_selection->clear();
    Q_EMIT stepsChanged(added);
}

void KisStudioHistoryModel::watchImage()
{
    KisImageWSP image = m_canvas ? KisImageWSP(m_canvas->image()) : KisImageWSP();
    if (image == m_image && m_redrawn) return;
    if (m_image.isValid()) disconnect(m_image.data(), nullptr, this, nullptr);
    m_image = image;
    // a new one, so a late call from the last image's threads can't write into it
    m_redrawn.reset(new Redrawn);
    if (!image.isValid()) return;
    QSharedPointer<Redrawn> redrawn = m_redrawn;
    connect(image.data(), &KisImage::sigImageUpdated, this, [redrawn](const QRect &area) {
        QMutexLocker locker(&redrawn->mutex);
        redrawn->area |= area;
    }, Qt::DirectConnection);
}

QRect KisStudioHistoryModel::takeRedrawn()
{
    if (!m_redrawn) return {};
    QMutexLocker locker(&m_redrawn->mutex);
    const QRect area = m_redrawn->area;
    m_redrawn->area = QRect();
    return area;
}

void KisStudioHistoryModel::takePictures()
{
    if (!m_stack || !m_image.isValid() || m_wanted.isEmpty()) {
        m_whenIdle.stop();
        return;
    }
    KisImageSP image = m_image.toStrongRef();
    if (!image || m_moving || m_goal >= 0 || !image->isIdle()) return;
    // a selection made of shapes has its pixels a moment later
    KisSelectionSP made = image->globalSelection();
    if (made && made->hasShapeSelection() && made->selectedExactRect().isEmpty() && m_waited++ < 60) return;
    m_waited = 0;
    m_whenIdle.stop();

    const QVector<Wanted> wanted = m_wanted;
    m_wanted.clear();
    // what was drawn last came after the step was noted
    const QRect late = takeRedrawn();
    Pictures &pictures = m_pictures[m_stack.data()];
    QImage whole;
    QImage selection;
    for (int i = 0; i < wanted.size(); i++) {
        Wanted now = wanted[i];
        int row = -1;
        for (int step = m_steps.size() - 1; step >= 0 && row < 0; step--) {
            if (m_steps[step].command == now.command) row = step;
        }
        if (row < 0 || (!now.again && pictures.contains(now.command))) continue;
        if (now.again && i == wanted.size() - 1) now.area |= late;

        if (whole.isNull()) {
            const QRect bounds = image->bounds();
            if (bounds.isEmpty()) return;
            whole = picture(image->projection(), bounds, qRound(wholeSize * m_ratio));
            if (KisSelectionSP global = image->globalSelection()) {
                selection = picture(global->pixelSelection(), bounds, selectionSize);
            }
        }
        // after its own earlier picture when a step was merged into it
        const Picture earlier = pictures.value(now.command);
        if (!earlier.whole.isNull()) now.area |= earlier.area;
        pictures.insert(now.command, pictureOf(now, whole, selection));
        Q_EMIT dataChanged(index(row), index(row), {Qt::DecorationRole, ChangeRole});
    }
}

KisStudioHistoryModel::Picture KisStudioHistoryModel::pictureOf(const Wanted &wanted, const QImage &whole, const QImage &selection) const
{
    KisImageSP image = m_image.toStrongRef();
    const QRect bounds = image->bounds();
    Picture result;
    result.whole = whole;
    result.whole.setDevicePixelRatio(m_ratio);
    result.selection = selection;
    result.change = squareOf(whole);

    Picture before;
    for (int row = 1; row < m_steps.size(); row++) {
        if (m_steps[row].command == wanted.command) before = m_pictures.value(m_stack.data()).value(m_steps[row - 1].command);
    }
    if (!wanted.command || before.whole.size() != whole.size()) return result;

    const QRect changed = difference(before.whole, whole);
    QRect differs;
    if (!changed.isEmpty()) {
        const qreal scale = qreal(bounds.width()) / whole.width();
        const QRectF grown = QRectF(changed).adjusted(-1, -1, 1, 1);
        differs = QRectF(grown.topLeft() * scale, grown.size() * scale).toAlignedRect().translated(bounds.topLeft()) & bounds;
    }
    if (differs.isEmpty() && selection != before.selection) {
        // only what is selected changed: that part of the image, the rest faint
        KisSelectionSP global = image->globalSelection();
        const QRect selected = global ? global->selectedExactRect() & bounds : QRect();
        if (selected.isEmpty()) return result;
        const QRect square = squareAround(selected, bounds);
        const int size = qRound(changeSize * m_ratio);
        result.change = dimmedOutside(picture(image->projection(), square, size), picture(global->pixelSelection(), square, size));
        return result;
    }
    // what was redrawn is exact, unless all of the image was; then only the pictures tell what changed
    QRect area = wanted.area & bounds;
    if (area.isEmpty() || qint64(area.width()) * area.height() * 2 > qint64(bounds.width()) * bounds.height()) area = differs;
    result.area = area;
    if (!area.isEmpty()) result.change = picture(image->projection(), squareAround(area, bounds), qRound(changeSize * m_ratio));
    return result;
}

void KisStudioHistoryModel::goTo(int step)
{
    if (!m_stack) return;
    step = qBound(0, step, m_steps.size() - 1);
    if (step == this->step()) return;
    m_goal = step;
    m_sinceMove.invalidate();
    m_travel.start();
}

void KisStudioHistoryModel::travel()
{
    if (m_moving) return;
    if (!m_stack || m_goal < 0 || m_goal == m_stack->index()) {
        m_goal = -1;
        m_travel.stop();
        return;
    }
    KisImageSP image = m_image.toStrongRef();
    // a step at a time as each is drawn. Something still going on (a transform) is ended by asking, then it is waited for
    if (!image || (!image->isIdle() && m_sinceMove.isValid() && m_sinceMove.elapsed() < 250)) return;

    const int from = m_stack->index();
    const int left = m_goal - from;
    const int many = qMin(qAbs(left), qMax(qRound(16.0 / m_stepMs), qAbs(left) / 16 + 1));
    QElapsedTimer took;
    took.start();
    m_moving = true;
    QPointer<KisStudioHistoryModel> self(this);
    m_stack->setIndex(from + (left > 0 ? many : -many));
    if (!self) return;
    m_moving = false;
    m_sinceMove.start();
    if (!m_stack) return;
    if (m_stack->index() != from) m_stepMs = qBound(0.5, took.nsecsElapsed() / 1.0e6 / many, 1000.0);
    if (m_goal == m_stack->index()) {
        m_goal = -1;
        m_travel.stop();
    }
}
