/*
 *  SPDX-FileCopyrightText: 2014 Dmitry Kazakov <dimula73@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "kis_liquify_transform_worker.h"

#include <KoColorSpace.h>
#include <Eigen/Dense>
#include <cmath>
#include <memory>
#include "kis_grid_interpolation_tools.h"
#include "KisGridRenderer.h"
#include "kis_dom_utils.h"
#include "krita_utils.h"
#include "KisSpatialContainer.h"


namespace {

// a spatial container shared by copies of a worker until one of them changes it:
// copying a worker's containers took most of a liquify update
class SharedContainer
{
public:
    SharedContainer(const QRect &bounds)
        : m_container(std::make_shared<KisSpatialContainer>(bounds))
    {
    }

    KisSpatialContainer *operator->() {
        if (!m_container) {
            m_container = std::make_shared<KisSpatialContainer>(m_pendingBounds);
            m_container->initializeWith(m_pending);
            m_pending.clear();
        } else if (m_container.use_count() > 1) {
            m_container = std::make_shared<KisSpatialContainer>(*m_container);
        }
        applyScale();
        return m_container.get();
    }

    /// for queries that change nothing
    KisSpatialContainer &read() {
        if (!m_container || m_scale != QPointF(1, 1)) return *operator->();
        return *m_container;
    }

    /// made again from \p points when next used: Bend places all the points at once, every move
    void rebuildFrom(const QVector<QPointF> &points, const QRect &bounds) {
        m_container.reset();
        m_pending = points;
        m_pendingBounds = bounds;
        m_scale = QPointF(1, 1);
    }

    /// scaled when next used: drawing never asks a scaled copy (a level of detail) for its points
    void scale(qreal sx, qreal sy) {
        m_scale = QPointF(m_scale.x() * sx, m_scale.y() * sy);
    }

private:
    void applyScale() {
        if (m_scale == QPointF(1, 1)) return;
        m_container->scale(m_scale.x(), m_scale.y());
        m_scale = QPointF(1, 1);
    }

    std::shared_ptr<KisSpatialContainer> m_container;
    QPointF m_scale {1, 1};
    QVector<QPointF> m_pending;
    QRect m_pendingBounds;
};

}

struct Q_DECL_HIDDEN KisLiquifyTransformWorker::Private
{
    Private(const QRect &_srcBounds,
            KoUpdater *_progress,
            int _pixelPrecision)
        : srcBounds(_srcBounds)
        , originalPointsContainer(_srcBounds)
        , transformedPointsContainer(_srcBounds)
        , progress(_progress)
        , pixelPrecision(_pixelPrecision)
    {
    }

    QRect srcBounds;

    QVector<QPointF> originalPoints;
    QVector<QPointF> transformedPoints;

    SharedContainer originalPointsContainer;
    SharedContainer transformedPointsContainer;

    QRectF accumulatedBrushStrokes;

    // Bend's pins, where on the unbent picture and where now
    QVector<QPointF> pinsRest;
    QVector<QPointF> pinsAt;

    KoUpdater *progress;
    int pixelPrecision;
    QSize gridSize;

    void preparePoints();

    struct MapIndexesOp;

    template <class ProcessOp>
    void processTransformedPixelsBuildUp(ProcessOp op,
                                         const QPointF &base,
                                         qreal sigma);

    template <class ProcessOp>
    void processTransformedPixelsWash(ProcessOp op,
                                      const QPointF &base,
                                      qreal sigma,
                                      qreal flow);

    template <class ProcessOp>
    void processTransformedPixels(ProcessOp op,
                                  const QPointF &base,
                                  qreal sigma,
                                  bool useWashMode,
                                  qreal flow);
};

KisLiquifyTransformWorker::KisLiquifyTransformWorker(const QRect &srcBounds,
                                                     KoUpdater *progress,
                                                     int pixelPrecision)
    : m_d(new Private(srcBounds, progress, pixelPrecision))
{
    KIS_ASSERT_RECOVER_RETURN(!srcBounds.isEmpty());

    // TODO: implement 'progress' stuff
    m_d->preparePoints();
}

KisLiquifyTransformWorker::KisLiquifyTransformWorker(const KisLiquifyTransformWorker &rhs)
    : m_d(new Private(*rhs.m_d.data()))
{
}

KisLiquifyTransformWorker::~KisLiquifyTransformWorker()
{
}

bool KisLiquifyTransformWorker::operator==(const KisLiquifyTransformWorker &other) const
{
    bool result =
            m_d->srcBounds == other.m_d->srcBounds &&
            m_d->pixelPrecision == other.m_d->pixelPrecision &&
            m_d->gridSize == other.m_d->gridSize &&
            m_d->originalPoints.size() == other.m_d->originalPoints.size() &&
            m_d->transformedPoints.size() == other.m_d->transformedPoints.size();

    if (!result) return false;

    const qreal eps = 1e-6;

    result =
        KisAlgebra2D::fuzzyPointCompare(m_d->originalPoints, other.m_d->originalPoints, eps) &&
        KisAlgebra2D::fuzzyPointCompare(m_d->transformedPoints, other.m_d->transformedPoints, eps);

    return result;
}

bool KisLiquifyTransformWorker::isIdentity() const
{
    const qreal eps = 1e-6;
    return KisAlgebra2D::fuzzyPointCompare(m_d->originalPoints, m_d->transformedPoints, eps);
}

int KisLiquifyTransformWorker::pointToIndex(const QPoint &cellPt)
{
    return GridIterationTools::pointToIndex(cellPt, m_d->gridSize);
}

QSize KisLiquifyTransformWorker::gridSize() const
{
    return m_d->gridSize;
}

const QVector<QPointF>& KisLiquifyTransformWorker::originalPoints() const
{
    return m_d->originalPoints;
}

QVector<QPointF>& KisLiquifyTransformWorker::transformedPoints()
{
    return m_d->transformedPoints;
}

struct AllPointsFetcherOp
{
    AllPointsFetcherOp(QRectF srcRect) : m_srcRect(srcRect) {}

    inline void processPoint(int col, int row,
                             int prevCol, int prevRow,
                             int colIndex, int rowIndex) {

        Q_UNUSED(prevCol);
        Q_UNUSED(prevRow);
        Q_UNUSED(colIndex);
        Q_UNUSED(rowIndex);

        QPointF pt(col, row);
        m_points << pt;
    }

    inline void nextLine() {
    }

    QVector<QPointF> m_points;
    QRectF m_srcRect;
};

void KisLiquifyTransformWorker::Private::preparePoints()
{
    gridSize =
        GridIterationTools::calcGridSize(srcBounds, pixelPrecision);

    AllPointsFetcherOp pointsOp(srcBounds);
    GridIterationTools::processGrid(pointsOp, srcBounds, pixelPrecision);

    const int numPoints = pointsOp.m_points.size();

    KIS_ASSERT_RECOVER_RETURN(numPoints == gridSize.width() * gridSize.height());

    originalPoints = pointsOp.m_points;
    transformedPoints = pointsOp.m_points;

    originalPointsContainer->initializeWithGridPoints(srcBounds, pixelPrecision);
    transformedPointsContainer->initializeWithGridPoints(srcBounds, pixelPrecision);

}

void KisLiquifyTransformWorker::translate(const QPointF &offset)
{
    KIS_ASSERT_RECOVER_RETURN(m_d->originalPoints.size() ==
                              m_d->transformedPoints.size());

    // TODO: make it within Spatial Container, either a hidden offset, or just offsetting all points at once
    // and benchmark
    for (int i = 0; i < m_d->transformedPoints.count(); i++) {
        m_d->originalPointsContainer->movePoint(i, m_d->originalPoints[i], m_d->originalPoints[i] + offset);
        m_d->transformedPointsContainer->movePoint(i, m_d->transformedPoints[i], m_d->transformedPoints[i] + offset);

        m_d->originalPoints[i] += offset;
        m_d->transformedPoints[i] += offset;
    }

    m_d->accumulatedBrushStrokes.translate(offset);
}

void KisLiquifyTransformWorker::translateDstSpace(const QPointF &offset)
{
    // TODO: make it within Spatial Container, either a hidden offset, or just offsetting all points at once
    // and benchmark
    for (int i = 0; i < m_d->transformedPoints.count(); i++) {
        m_d->transformedPointsContainer->movePoint(i, m_d->transformedPoints[i], m_d->transformedPoints[i] + offset);
        m_d->transformedPoints[i] += offset;
    }
}

void KisLiquifyTransformWorker::undoPoints(const QPointF &base,
                                           qreal amount,
                                           qreal sigma)
{
    const qreal maxDistCoeff = 3.0;
    const qreal maxDist = maxDistCoeff * sigma;

    KIS_ASSERT_RECOVER_RETURN(m_d->originalPoints.size() ==
                              m_d->transformedPoints.size());

    QVector<int> indexes;
    m_d->transformedPointsContainer->findAllInRange(indexes, base, maxDist);
    for (int i = 0; i < indexes.count(); i++) {

        QPointF diff = m_d->transformedPoints[indexes[i]] - base;
        qreal dist = KisAlgebra2D::norm(diff);
        qreal lambda = exp(-0.5 * pow2(dist / sigma));
        lambda *= amount;

        QPointF oldPosition = m_d->transformedPoints[indexes[i]];
        m_d->transformedPoints[indexes[i]] = m_d->originalPoints[indexes[i]] * lambda + m_d->transformedPoints[indexes[i]] * (1.0 - lambda);

        m_d->transformedPointsContainer->movePoint(indexes[i], oldPosition, m_d->transformedPoints[indexes[i]]);
    }
}

namespace {

struct PointUpdate
{
    int index = -1;
    QPointF oldPosition;
    QPointF newPosition;
};

struct RestoreShapeSample
{
    int index = -1;
    qreal weight = 0.0;
    qreal lambda = 0.0;
};

Eigen::Vector2d toEigenPoint(const QPointF &pt)
{
    return Eigen::Vector2d(pt.x(), pt.y());
}

QPointF fromEigenPoint(const Eigen::Vector2d &pt)
{
    return QPointF(pt.x(), pt.y());
}

bool isFinite(const Eigen::Matrix2d &m)
{
    return std::isfinite(m(0, 0)) &&
        std::isfinite(m(0, 1)) &&
        std::isfinite(m(1, 0)) &&
        std::isfinite(m(1, 1));
}

}

// A restore-shape dab determines its samples and Gaussian falloff from the
// points' positions at the beginning of the dab. The centroid correction keeps
// this fixed weighted sample set centered; subsequent dabs query the moved
// points and calculate their falloff again.
void KisLiquifyTransformWorker::restoreShapePoints(const QPointF &base,
                                                   qreal amount,
                                                   qreal sigma,
                                                   bool preserveRotation,
                                                   bool preserveScale,
                                                   bool preserveStretch)
{
    const qreal maxDistCoeff = 3.0;
    const qreal maxDist = maxDistCoeff * sigma;

    KIS_ASSERT_RECOVER_RETURN(m_d->originalPoints.size() ==
                              m_d->transformedPoints.size());

    QRectF clipRect(base.x() - maxDist, base.y() - maxDist,
                    2 * maxDist, 2 * maxDist);
    m_d->accumulatedBrushStrokes |= kisGrowRect(clipRect, m_d->pixelPrecision);

    QVector<int> indexes;
    m_d->transformedPointsContainer->findAllInRange(indexes, base, maxDist);

    QVector<RestoreShapeSample> samples;
    samples.reserve(indexes.count());

    qreal weightSum = 0.0;
    Eigen::Vector2d originalCentroid(0.0, 0.0);
    Eigen::Vector2d transformedCentroid(0.0, 0.0);

    for (int i = 0; i < indexes.count(); i++) {
        const int index = indexes[i];

        const QPointF diff = m_d->transformedPoints[index] - base;
        const qreal dist = KisAlgebra2D::norm(diff);
        if (dist > maxDist) continue;

        const qreal weight = exp(-0.5 * pow2(dist / sigma));
        const qreal lambda = qBound<qreal>(0.0, weight * amount, 1.0);
        if (lambda <= 0.0) continue;

        samples << RestoreShapeSample{index, weight, lambda};

        originalCentroid += weight * toEigenPoint(m_d->originalPoints[index]);
        transformedCentroid += weight * toEigenPoint(m_d->transformedPoints[index]);
        weightSum += weight;
    }

    if (samples.count() < 3 || weightSum <= 1e-12) return;

    originalCentroid /= weightSum;
    transformedCentroid /= weightSum;

    Eigen::Matrix2d originalMoment = Eigen::Matrix2d::Zero();
    Eigen::Matrix2d transformedOriginalMoment = Eigen::Matrix2d::Zero();

    for (int i = 0; i < samples.count(); i++) {
        const RestoreShapeSample &sample = samples[i];

        const Eigen::Vector2d originalOffset =
            toEigenPoint(m_d->originalPoints[sample.index]) - originalCentroid;
        const Eigen::Vector2d transformedOffset =
            toEigenPoint(m_d->transformedPoints[sample.index]) - transformedCentroid;

        originalMoment += sample.weight * originalOffset * originalOffset.transpose();
        transformedOriginalMoment += sample.weight * transformedOffset * originalOffset.transpose();
    }

    if (qAbs(originalMoment.determinant()) < 1e-12) return;

    const Eigen::Matrix2d affine =
        transformedOriginalMoment * originalMoment.inverse();

    if (!isFinite(affine)) return;

    Eigen::JacobiSVD<Eigen::Matrix2d> svd(affine, Eigen::ComputeFullU | Eigen::ComputeFullV);
    Eigen::Matrix2d rotation = svd.matrixU() * svd.matrixV().transpose();

    if (rotation.determinant() < 0.0) {
        Eigen::Matrix2d u = svd.matrixU();
        u.col(1) *= -1.0;
        rotation = u * svd.matrixV().transpose();
    }

    if (!isFinite(rotation)) return;

    const Eigen::Vector2d singularValues = svd.singularValues();
    const qreal uniformScale =
        preserveScale ? qMax<qreal>(1e-6, 0.5 * (singularValues.x() + singularValues.y())) : 1.0;

    Eigen::Matrix2d targetLinear = Eigen::Matrix2d::Identity();
    if (preserveRotation) {
        targetLinear = rotation;
    }
    targetLinear *= uniformScale;

    if (preserveStretch) {
        const Eigen::Matrix2d stretchInRotationSpace = rotation.transpose() * affine;
        qreal stretchX = qMax<qreal>(1e-6, qAbs(stretchInRotationSpace(0, 0)));
        qreal stretchY = qMax<qreal>(1e-6, qAbs(stretchInRotationSpace(1, 1)));
        const qreal stretchNormalization =
            preserveScale ? uniformScale : qMax<qreal>(1e-6, std::sqrt(stretchX * stretchY));

        Eigen::Matrix2d stretch = Eigen::Matrix2d::Identity();
        stretch(0, 0) = stretchX / stretchNormalization;
        stretch(1, 1) = stretchY / stretchNormalization;
        targetLinear *= stretch;
    }

    QVector<PointUpdate> updates;
    updates.reserve(samples.count());

    Eigen::Vector2d updatedCentroid(0.0, 0.0);
    qreal updatedWeightSum = 0.0;

    for (int i = 0; i < samples.count(); i++) {
        const RestoreShapeSample &sample = samples[i];
        const Eigen::Vector2d oldPosition = toEigenPoint(m_d->transformedPoints[sample.index]);
        const Eigen::Vector2d originalOffset =
            toEigenPoint(m_d->originalPoints[sample.index]) - originalCentroid;
        const Eigen::Vector2d targetPosition =
            transformedCentroid + targetLinear * originalOffset;
        const Eigen::Vector2d newPosition =
            oldPosition * (1.0 - sample.lambda) + targetPosition * sample.lambda;

        updates << PointUpdate{sample.index,
                               m_d->transformedPoints[sample.index],
                               fromEigenPoint(newPosition)};

        updatedCentroid += sample.weight * newPosition;
        updatedWeightSum += sample.weight;
    }

    if (updatedWeightSum <= 1e-12) return;
    updatedCentroid /= updatedWeightSum;

    const QPointF centroidCorrection = fromEigenPoint(transformedCentroid - updatedCentroid);

    for (int i = 0; i < updates.count(); i++) {
        PointUpdate &update = updates[i];
        update.newPosition += centroidCorrection;
        m_d->transformedPoints[update.index] = update.newPosition;
        m_d->transformedPointsContainer->movePoint(update.index,
                                                 update.oldPosition,
                                                 update.newPosition);
    }
}

template <class ProcessOp>
void KisLiquifyTransformWorker::Private::
processTransformedPixelsBuildUp(ProcessOp op,
                                const QPointF &base,
                                qreal sigma)
{
    const qreal maxDist = ProcessOp::maxDistCoeff * sigma;
    QRectF clipRect(base.x() - maxDist, base.y() - maxDist,
                    2 * maxDist, 2 * maxDist);

    accumulatedBrushStrokes |= kisGrowRect(clipRect, pixelPrecision);

    QVector<int> indexes;
    transformedPointsContainer->findAllInRange(indexes, base, maxDist);

    for (int i = 0; i < indexes.count(); i++) {

        QPointF diff = transformedPoints[indexes[i]] - base;
        qreal dist = KisAlgebra2D::norm(diff);
        if (dist > maxDist) continue;

        const qreal lambda = exp(-0.5 * pow2(dist / sigma));
        QPointF oldPosition = transformedPoints[indexes[i]];
        transformedPoints[indexes[i]] = op(transformedPoints[indexes[i]], base, diff, lambda);


        transformedPointsContainer->movePoint(indexes[i], oldPosition, transformedPoints[indexes[i]]);

    }
}

template <class ProcessOp>
void KisLiquifyTransformWorker::Private::
processTransformedPixelsWash(ProcessOp op,
                             const QPointF &base,
                             qreal sigma,
                             qreal flow)
{
    const qreal maxDist = ProcessOp::maxDistCoeff * sigma;
    QRectF clipRect(base.x() - maxDist, base.y() - maxDist,
                    2 * maxDist, 2 * maxDist);

    accumulatedBrushStrokes |= kisGrowRect(clipRect, pixelPrecision);

    KIS_ASSERT_RECOVER_RETURN(originalPoints.size() ==
                              transformedPoints.size());

    // TODO: remove the originalPointsContainer entirely, and use GridIterationTools to figure out indexes instead
    // and add unit tests for it

    QVector<int> indexes;
    originalPointsContainer.read().findAllInRange(indexes, base, maxDist);
    for (int i = 0; i < indexes.count(); i++) {

        QPointF diff = originalPoints[indexes[i]] - base;
        qreal dist = KisAlgebra2D::norm(diff);

        const qreal lambda = exp(-0.5 * pow2(dist / sigma));
        QPointF dstPt = op(originalPoints[indexes[i]], base, diff, lambda);

        if (kisDistance(dstPt, originalPoints[indexes[i]]) > kisDistance(transformedPoints[indexes[i]], originalPoints[indexes[i]])) {
            QPointF oldPosition = transformedPoints[indexes[i]];
            transformedPoints[indexes[i]] = (1.0 - flow) * transformedPoints[indexes[i]] + flow * dstPt;

            transformedPointsContainer->movePoint(indexes[i], oldPosition, transformedPoints[indexes[i]]);
        }
    }
}

template <class ProcessOp>
void KisLiquifyTransformWorker::Private::
processTransformedPixels(ProcessOp op,
                         const QPointF &base,
                         qreal sigma,
                         bool useWashMode,
                         qreal flow)
{
    if (useWashMode) {
        processTransformedPixelsWash(op, base, sigma, flow);
    } else {
        processTransformedPixelsBuildUp(op, base, sigma);
    }
}

struct TranslateOp
{
    TranslateOp(const QPointF &offset) : m_offset(offset) {}

    QPointF operator() (const QPointF &pt,
                        const QPointF &base,
                        const QPointF &diff,
                        qreal lambda)
    {
        Q_UNUSED(base);
        Q_UNUSED(diff);
        return pt + lambda * m_offset;
    }

    static const qreal maxDistCoeff;

    QPointF m_offset;
};

const qreal TranslateOp::maxDistCoeff = 3.0;

struct ScaleOp
{
    ScaleOp(qreal scale) : m_scale(scale) {}

    QPointF operator() (const QPointF &pt,
                        const QPointF &base,
                        const QPointF &diff,
                        qreal lambda)
    {
        Q_UNUSED(pt);
        Q_UNUSED(diff);
        return base + (1.0 + m_scale * lambda) * diff;
    }

    static const qreal maxDistCoeff;

    qreal m_scale;
};

const qreal ScaleOp::maxDistCoeff = 3.0;

struct RotateOp
{
    RotateOp(qreal angle) : m_angle(angle) {}

    QPointF operator() (const QPointF &pt,
                        const QPointF &base,
                        const QPointF &diff,
                        qreal lambda)
    {
        Q_UNUSED(pt);

        const qreal angle = m_angle * lambda;
        const qreal sinA = std::sin(angle);
        const qreal cosA = std::cos(angle);

        qreal x =  cosA * diff.x() + sinA * diff.y();
        qreal y = -sinA * diff.x() + cosA * diff.y();

        return base + QPointF(x, y);
    }

    static const qreal maxDistCoeff;

    qreal m_angle;
};

const qreal RotateOp::maxDistCoeff = 3.0;

void KisLiquifyTransformWorker::translatePoints(const QPointF &base,
                                                const QPointF &offset,
                                                qreal sigma,
                                                bool useWashMode,
                                                qreal flow)
{
    TranslateOp op(offset);
    m_d->processTransformedPixels(op, base, sigma, useWashMode, flow);
}

void KisLiquifyTransformWorker::scalePoints(const QPointF &base,
                                            qreal scale,
                                            qreal sigma,
                                            bool useWashMode,
                                            qreal flow)
{
    ScaleOp op(scale);
    m_d->processTransformedPixels(op, base, sigma, useWashMode, flow);
}

void KisLiquifyTransformWorker::rotatePoints(const QPointF &base,
                                             qreal angle,
                                             qreal sigma,
                                             bool useWashMode,
                                             qreal flow)
{
    RotateOp op(angle);
    m_d->processTransformedPixels(op, base, sigma, useWashMode, flow);
}

void KisLiquifyTransformWorker::run(KisPaintDeviceSP srcDevice, KisPaintDeviceSP dstDevice)
{
    KIS_SAFE_ASSERT_RECOVER_RETURN(*srcDevice->colorSpace() == *dstDevice->colorSpace());

    dstDevice->clear();

    using namespace GridIterationTools;
    QRect correctSubGrid = calculateCorrectSubGrid(m_d->srcBounds, m_d->pixelPrecision, m_d->accumulatedBrushStrokes, m_d->gridSize);

    KisGridRenderer(m_d->gridSize, m_d->originalPoints, m_d->transformedPoints, correctSubGrid).render(srcDevice, dstDevice);

    QList<QRectF> areasToCopy = cutOutSubgridFromBounds(correctSubGrid, m_d->srcBounds, m_d->gridSize, m_d->originalPoints);
    for (int i = 0; i < areasToCopy.length(); i++) {
        const QRect area = areasToCopy[i].toRect();
        KisPainter::copyAreaOptimized(area.topLeft(), srcDevice, dstDevice, area);
    }
}

void KisLiquifyTransformWorker::setTransformedPoints(const QVector<QPointF> &points)
{
    KIS_SAFE_ASSERT_RECOVER_RETURN(points.size() == m_d->transformedPoints.size());
    m_d->transformedPoints = points;
    m_d->transformedPointsContainer.rebuildFrom(points, m_d->srcBounds);
    m_d->accumulatedBrushStrokes = m_d->srcBounds;
}

void KisLiquifyTransformWorker::setPins(const QVector<QPointF> &rest, const QVector<QPointF> &at)
{
    KIS_SAFE_ASSERT_RECOVER_RETURN(rest.size() == at.size());
    m_d->pinsRest = rest;
    m_d->pinsAt = at;
}

const QVector<QPointF> &KisLiquifyTransformWorker::pinsRest() const
{
    return m_d->pinsRest;
}

const QVector<QPointF> &KisLiquifyTransformWorker::pinsAt() const
{
    return m_d->pinsAt;
}

bool KisLiquifyTransformWorker::runChanges(const KisLiquifyTransformWorker &previous,
                                           KisPaintDeviceSP srcDevice, KisPaintDeviceSP dstDevice,
                                           QRect *changed) const
{
    const Private &was = *previous.m_d;
    if (m_d->srcBounds != was.srcBounds ||
        m_d->pixelPrecision != was.pixelPrecision ||
        m_d->gridSize != was.gridSize ||
        m_d->transformedPoints.size() != was.transformedPoints.size() ||
        m_d->originalPoints.size() != was.originalPoints.size()) {
        return false;
    }

    for (int i = 0; i < m_d->originalPoints.size(); i++) {
        const QPointF &a = m_d->originalPoints[i];
        const QPointF &b = was.originalPoints[i];
        if (a.x() != b.x() || a.y() != b.y()) return false;
    }

    using namespace GridIterationTools;
    const QRect subGrid = calculateCorrectSubGrid(m_d->srcBounds, m_d->pixelPrecision, m_d->accumulatedBrushStrokes, m_d->gridSize);
    const QRect previousSubGrid = calculateCorrectSubGrid(was.srcBounds, was.pixelPrecision, was.accumulatedBrushStrokes, was.gridSize);
    if (!previousSubGrid.isEmpty() && !subGrid.contains(previousSubGrid)) return false;

    // the points that moved, and those of the cells drawn now that weren't
    QVector<int> moved;
    for (int i = 0; i < m_d->transformedPoints.size(); i++) {
        const QPointF &a = m_d->transformedPoints[i];
        const QPointF &b = was.transformedPoints[i];
        if (a.x() != b.x() || a.y() != b.y()) moved << i;
    }
    if (subGrid != previousSubGrid) {
        for (int row = subGrid.top(); row <= subGrid.bottom(); row++) {
            for (int col = subGrid.left(); col <= subGrid.right(); col++) {
                if (!previousSubGrid.contains(col, row)) moved << GridIterationTools::pointToIndex(QPoint(col, row), m_d->gridSize);
            }
        }
    }

    *changed = QRect();
    if (moved.isEmpty()) return true;

    const KisGridRenderer renderer(m_d->gridSize, m_d->originalPoints, m_d->transformedPoints, subGrid);
    const QRect area = renderer.cellsBounds(moved) |
        KisGridRenderer(was.gridSize, was.originalPoints, was.transformedPoints, previousSubGrid).cellsBounds(moved);
    renderer.render(srcDevice, dstDevice, {area});

    const QList<QRectF> areasToCopy = cutOutSubgridFromBounds(subGrid, m_d->srcBounds, m_d->gridSize, m_d->originalPoints);
    for (const QRectF &copy : areasToCopy) {
        const QRect part = copy.toRect() & area;
        if (!part.isEmpty()) KisPainter::copyAreaOptimized(part.topLeft(), srcDevice, dstDevice, part);
    }

    *changed = area;
    return true;
}

QRect KisLiquifyTransformWorker::approxChangeRect(const QRect &rc)
{
    const qreal margin = 0.05;
    QRect resultRect = m_d->transformedPointsContainer.read().exactBounds().toRect();
    return KisAlgebra2D::blowRect(resultRect | rc, margin);
}

QRect KisLiquifyTransformWorker::approxNeedRect(const QRect &rc, const QRect &fullBounds)
{
    Q_UNUSED(rc);
    return fullBounds;
}

QRectF KisLiquifyTransformWorker::accumulatedStrokesBounds() const
{
    return m_d->accumulatedBrushStrokes;
}

void KisLiquifyTransformWorker::transformSrcAndDst(const QTransform &t)
{
    KIS_SAFE_ASSERT_RECOVER_RETURN(t.type() <= QTransform::TxScale);

    m_d->srcBounds = t.mapRect(m_d->srcBounds);
    for (int i = 0; i < m_d->pinsRest.size(); i++) {
        m_d->pinsRest[i] = t.map(m_d->pinsRest[i]);
        m_d->pinsAt[i] = t.map(m_d->pinsAt[i]);
    }

    // a scale by powers of two (levels of detail) moves the containers' trees whole, exactly
    auto powerOfTwo = [](qreal v) { int e; return v > 0 && std::frexp(v, &e) == 0.5; };
    if (t.type() == QTransform::TxScale && t.dx() == 0 && t.dy() == 0 && powerOfTwo(t.m11()) && powerOfTwo(t.m22())) {
        for (int i = 0; i < m_d->transformedPoints.count(); i++) {
            m_d->originalPoints[i] = t.map(m_d->originalPoints[i]);
            m_d->transformedPoints[i] = t.map(m_d->transformedPoints[i]);
        }
        m_d->originalPointsContainer.scale(t.m11(), t.m22());
        m_d->transformedPointsContainer.scale(t.m11(), t.m22());
    } else {
        for (int i = 0; i < m_d->transformedPoints.count(); i++) {
            m_d->originalPointsContainer->movePoint(i, m_d->originalPoints[i], t.map(m_d->originalPoints[i]));
            m_d->transformedPointsContainer->movePoint(i, m_d->transformedPoints[i], t.map(m_d->transformedPoints[i]));

            m_d->originalPoints[i] = t.map(m_d->originalPoints[i]);
            m_d->transformedPoints[i] = t.map(m_d->transformedPoints[i]);
        }
    }
    m_d->accumulatedBrushStrokes = t.map(m_d->accumulatedBrushStrokes).boundingRect();
    if (t == QTransform::fromScale(t.m11(), t.m22()) && t.m11() == t.m22()) {
        m_d->pixelPrecision *= t.m11();
        KIS_SAFE_ASSERT_RECOVER(m_d->pixelPrecision > 0) { m_d->pixelPrecision = 1; }
        KIS_SAFE_ASSERT_RECOVER(QList<int>({1, 2, 4, 8, 16}).contains(m_d->pixelPrecision) || m_d->pixelPrecision%16 == 0) { m_d->pixelPrecision = 1; }
        // should check if pixelPrecision is a power of 2, but that's more complicated
    }
}

#include <functional>
#include <QTransform>

using PointMapFunction = std::function<QPointF (const QPointF&)>;


PointMapFunction bindPointMapTransform(const QTransform &transform) {
    using namespace std::placeholders;

    typedef QPointF (QTransform::*MapFuncType)(const QPointF&) const;
    return std::bind(static_cast<MapFuncType>(&QTransform::map), &transform, _1);
}

QImage KisLiquifyTransformWorker::runOnQImage(const QImage &srcImage,
                                              const QPointF &srcImageOffset,
                                              const QTransform &imageToThumbTransform,
                                              QPointF *newOffset)
{
    KIS_ASSERT_RECOVER(m_d->originalPoints.size() == m_d->transformedPoints.size()) {
        return QImage();
    }

    KIS_ASSERT_RECOVER(!srcImage.isNull()) {
        return QImage();
    }

    KIS_ASSERT_RECOVER(srcImage.format() == QImage::Format_ARGB32) {
        return QImage();
    }

    QVector<QPointF> originalPointsLocal(m_d->originalPoints);
    QVector<QPointF> transformedPointsLocal(m_d->transformedPoints);

    PointMapFunction mapFunc = bindPointMapTransform(imageToThumbTransform);

    std::transform(originalPointsLocal.begin(), originalPointsLocal.end(),
                   originalPointsLocal.begin(), mapFunc);

    std::transform(transformedPointsLocal.begin(), transformedPointsLocal.end(),
                   transformedPointsLocal.begin(), mapFunc);

    QRectF dstBounds;
    Q_FOREACH (const QPointF &pt, transformedPointsLocal) {
        KisAlgebra2D::accumulateBounds(pt, &dstBounds);
    }

    const QRectF srcBounds(srcImageOffset, srcImage.size());
    dstBounds |= srcBounds;

    QPointF dstQImageOffset = dstBounds.topLeft();
    *newOffset = dstQImageOffset;

    QRect dstBoundsI = dstBounds.toAlignedRect();

    QImage dstImage(dstBoundsI.size(), srcImage.format());
    dstImage.fill(0);

    GridIterationTools::QImagePolygonOp polygonOp(srcImage, dstImage, srcImageOffset, dstQImageOffset);
    GridIterationTools::RegularGridIndexesOp indexesOp(m_d->gridSize);


    QRect correctSubGrid = GridIterationTools::calculateCorrectSubGrid(m_d->srcBounds, m_d->pixelPrecision, m_d->accumulatedBrushStrokes, m_d->gridSize);
    bool canMergeRects = GridIterationTools::canProcessRectsInRandomOrder(indexesOp, m_d->transformedPoints, correctSubGrid);
    polygonOp.setCanMergeRects(canMergeRects);


    GridIterationTools::iterateThroughGrid<GridIterationTools::AlwaysCompletePolygonPolicy>(polygonOp, indexesOp,
                                                    m_d->gridSize,
                                                    originalPointsLocal,
                                                    transformedPointsLocal,
                                                    correctSubGrid);


    QList<QRectF> areasToCopy = GridIterationTools::cutOutSubgridFromBounds(correctSubGrid, m_d->srcBounds, m_d->gridSize, m_d->originalPoints);
    polygonOp.setCanMergeRects(false);
    const qreal eps = 0.001;
    for (int i = 0; i < areasToCopy.length(); i++) {
        QPolygonF transformed = imageToThumbTransform.map(QPolygonF(areasToCopy[i]));
        if (KisAlgebra2D::isPolygonPixelAlignedRect(transformed, eps)) {
            polygonOp.fastCopyArea(transformed.boundingRect().toRect());
        } else {
            polygonOp.operator()(transformed, transformed);
        }
    }
    return dstImage;
}


void KisLiquifyTransformWorker::toXML(QDomElement *e) const
{
    QDomDocument doc = e->ownerDocument();
    QDomElement liqEl = doc.createElement("liquify_points");
    e->appendChild(liqEl);

    KisDomUtils::saveValue(&liqEl, "srcBounds", m_d->srcBounds);
    KisDomUtils::saveValue(&liqEl, "originalPoints", m_d->originalPoints);
    KisDomUtils::saveValue(&liqEl, "transformedPoints", m_d->transformedPoints);
    KisDomUtils::saveValue(&liqEl, "pixelPrecision", m_d->pixelPrecision);
    KisDomUtils::saveValue(&liqEl, "gridSize", m_d->gridSize);

    // beside Krita's own element, which is all Krita reads
    if (!m_d->pinsRest.isEmpty()) {
        QDomElement pinsEl = doc.createElement("skissa_pins");
        e->appendChild(pinsEl);
        KisDomUtils::saveValue(&pinsEl, "rest", m_d->pinsRest);
        KisDomUtils::saveValue(&pinsEl, "at", m_d->pinsAt);
    }
}

KisLiquifyTransformWorker* KisLiquifyTransformWorker::fromXML(const QDomElement &e)
{
    QDomElement liquifyEl;

    QRect srcBounds;
    QVector<QPointF> originalPoints;
    QVector<QPointF> transformedPoints;
    int pixelPrecision;
    QSize gridSize;

    bool result = false;


    result =
        KisDomUtils::findOnlyElement(e, "liquify_points", &liquifyEl) &&

        KisDomUtils::loadValue(liquifyEl, "srcBounds", &srcBounds) &&
        KisDomUtils::loadValue(liquifyEl, "originalPoints", &originalPoints) &&
        KisDomUtils::loadValue(liquifyEl, "transformedPoints", &transformedPoints) &&
        KisDomUtils::loadValue(liquifyEl, "pixelPrecision", &pixelPrecision) &&
        KisDomUtils::loadValue(liquifyEl, "gridSize", &gridSize);

    if (!result) {
        warnKrita << "WARNING: Failed to load liquify worker from XML";
        return new KisLiquifyTransformWorker(QRect(0,0,1024, 1024), 0, 8);
    }

    KisLiquifyTransformWorker *worker =
        new KisLiquifyTransformWorker(srcBounds, 0, pixelPrecision);

    const int numPoints = originalPoints.size();

    if (numPoints != transformedPoints.size() ||
        numPoints != worker->m_d->originalPoints.size() ||
        gridSize != worker->m_d->gridSize) {
        warnKrita << "WARNING: Inconsistent number of points!";
        warnKrita << ppVar(originalPoints.size());
        warnKrita << ppVar(transformedPoints.size());
        warnKrita << ppVar(gridSize);
        warnKrita << ppVar(worker->m_d->originalPoints.size());
        warnKrita << ppVar(worker->m_d->transformedPoints.size());
        warnKrita << ppVar(worker->m_d->gridSize);

        return worker;
    }

    QRectF changedRect = QRectF();

    for (int i = 0; i < numPoints; i++) {
        worker->m_d->originalPoints[i] = originalPoints[i];
        worker->m_d->transformedPoints[i] = transformedPoints[i];
        if (!KisAlgebra2D::fuzzyPointCompare(transformedPoints[i], originalPoints[i])) {
            KisAlgebra2D::accumulateBounds(transformedPoints[i], &changedRect);
            KisAlgebra2D::accumulateBounds(originalPoints[i], &changedRect);
        }
    }
    changedRect = kisGrowRect(changedRect, pixelPrecision);

    worker->m_d->transformedPointsContainer->initializeWith(worker->m_d->transformedPoints);
    worker->m_d->originalPointsContainer->initializeWith(worker->m_d->originalPoints);

    worker->m_d->accumulatedBrushStrokes = changedRect;

    const QDomElement pinsEl = e.firstChildElement("skissa_pins");
    QVector<QPointF> pinsRest;
    QVector<QPointF> pinsAt;
    if (!pinsEl.isNull() &&
        KisDomUtils::loadValue(pinsEl, "rest", &pinsRest) &&
        KisDomUtils::loadValue(pinsEl, "at", &pinsAt) &&
        pinsRest.size() == pinsAt.size()) {

        worker->setPins(pinsRest, pinsAt);
    }


    return worker;
}
