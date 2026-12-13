/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef KISSTUDIOTIMELINE_H
#define KISSTUDIOTIMELINE_H

#include <QScopedPointer>
#include <QWidget>

class KisCanvas2;
class QToolButton;

/**
 * The Studio's animation timeline: each layer that has frames is a row, each drawing a block as long as it shows.
 * The ruler scrubs and its bright part is what plays; its ends drag. Blocks drag to retime, their right edges to
 * hold longer or shorter, and the + at the playhead draws a new frame. Everything is Krita's own keyframes.
 */
class KisStudioTimeline : public QWidget
{
    Q_OBJECT
public:
    explicit KisStudioTimeline(QWidget *parent = nullptr);
    ~KisStudioTimeline() override;

    void setCanvas(KisCanvas2 *canvas);
    /// Where the onion skins' settings open
    QToolButton *onionButton() const;

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    struct Private;
    const QScopedPointer<Private> d;
};

#endif // KISSTUDIOTIMELINE_H
