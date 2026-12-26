/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOHISTORYMODEL_H
#define KISSTUDIOHISTORYMODEL_H

#include <QAbstractListModel>
#include <QElapsedTimer>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QPointer>
#include <QRect>
#include <QSharedPointer>
#include <QTimer>
#include <QVector>

#include <kundo2qstack.h>

#include "kis_canvas2.h"
#include "kis_types.h"

class QItemSelectionModel;

/**
 * The image's undo steps, the image as opened first: each with its name, the image after it and a closer picture of
 * what it changed. Pictures are taken once the image is idle, never while a stroke is painted.
 */
class KisStudioHistoryModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum Roles {
        /// The part of the image the step changed, square; Qt::DecorationRole is the whole image after it
        ChangeRole = Qt::UserRole + 1
    };

    explicit KisStudioHistoryModel(QObject *parent = nullptr);
    ~KisStudioHistoryModel() override;

    void setCanvas(KisCanvas2 *canvas, KUndo2QStack *stack);
    void setDevicePixelRatio(qreal ratio);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

    /// Its current row is the step the image is at
    QItemSelectionModel *selectionModel() const;
    /// The step the image is at, or is on its way to
    int step() const;
    /// Takes the image to \p step, through the ones between, without holding up the interface
    void goTo(int step);

Q_SIGNALS:
    /// The steps or the current one changed; \p added when a new step was just done
    void stepsChanged(bool added);

private:
    struct Step {
        const KUndo2Command *command {nullptr}; ///< only compared, never read: it may be gone
        QString name;
    };
    struct Picture {
        QImage whole;
        QImage change;
        QRect area;
        QImage selection; ///< small, to tell whether the next step changed the selection
    };
    /// The image as opened is under the null command
    using Pictures = QHash<const KUndo2Command *, Picture>;
    struct Wanted {
        const KUndo2Command *command {nullptr};
        QRect area;
        bool again {false}; ///< in place of the picture it has
    };
    /// What the image redrew since last asked, filled from the image's threads
    struct Redrawn {
        QMutex mutex;
        QRect area;
    };

    void sync();
    void watchImage();
    QRect takeRedrawn();
    void takePictures();
    Picture pictureOf(const Wanted &wanted, const QImage &whole, const QImage &selection) const;
    void travel();
    const KUndo2Command *currentCommand() const;

    QPointer<KUndo2QStack> m_stack;
    QPointer<KisCanvas2> m_canvas;
    KisImageWSP m_image;
    QItemSelectionModel *m_selection {nullptr};
    QVector<Step> m_steps;
    int m_current {0};
    qreal m_ratio {1.0};

    QHash<QObject *, Pictures> m_pictures;
    QVector<Wanted> m_wanted;
    QSharedPointer<Redrawn> m_redrawn;
    QTimer m_whenIdle;
    int m_waited {0};

    int m_goal {-1};
    bool m_moving {false};
    qreal m_stepMs {16.0};
    QElapsedTimer m_sinceMove;
    QTimer m_travel;
};

#endif // KISSTUDIOHISTORYMODEL_H
