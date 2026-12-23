/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSELECTIONEDGEPICTURE_H
#define KISSELECTIONEDGEPICTURE_H

#include <QImage>
#include <QObject>
#include <QPainterPath>
#include <QTransform>

#include <memory>

/**
 * A selection's edge as a picture of the view, made in the background: a light line over a dark one, a shadow fading
 * outside it. For an outline of so many pieces that stroking it each frame would hold the window (the same color
 * everywhere on a big picture): it costs what the screen holds, whatever the outline does.
 */
class KisSelectionEdgePicture : public QObject
{
    Q_OBJECT
public:
    explicit KisSelectionEdgePicture(QObject *parent = nullptr);

    /// Whether \p outline is better drawn as a picture than stroked
    static bool needed(const QPainterPath &outline);

    void setOutline(const QPainterPath &outline);

    /// The edge at \p imageToWidget over a view of \p size; the one made last, moved along, while that is being made
    void draw(QPainter &gc, const QTransform &imageToWidget, const QSize &size, qreal pixelRatio);

Q_SIGNALS:
    void made();

private:
    struct View {
        QTransform transform;
        QSize size;
        qreal pixelRatio {1};
        int outline {0};
        bool operator==(const View &other) const
        {
            return transform == other.transform && size == other.size && pixelRatio == other.pixelRatio && outline == other.outline;
        }
    };
    static QImage render(const QPainterPath &outline, const View &view);
    void make();

    std::shared_ptr<const QPainterPath> m_outline;
    View m_wanted;
    View m_shown;
    QImage m_picture;
    bool m_making {false};
};

#endif
