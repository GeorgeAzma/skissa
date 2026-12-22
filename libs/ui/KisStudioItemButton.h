/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOITEMBUTTON_H
#define KISSTUDIOITEMBUTTON_H

#include <QColor>
#include <QPoint>
#include <QPointer>
#include <QToolButton>

#include <functional>

class QAction;
class QLineEdit;

/**
 * An item's button, the same in every strip (the tool rail, the top bar, the zoom pill): a click runs it, a drag
 * carries it, a right click or long press opens its card.
 */
class KisStudioItemButton : public QToolButton
{
public:
    explicit KisStudioItemButton(QWidget *parent);

    std::function<void()> onDrag;
    std::function<void(bool touch)> onCard;
    std::function<void(int steps)> onWheel;
    /// More than one tool behind it, marked in its corner
    bool hasVariants {false};
    /// The color the artist gave it, filling its tile; invalid: none
    QColor tint;
    /// A picture of its own (a brush's stroke, a pattern, a gradient), which covers the tile
    bool picture {false};
    /// A pinned brush changed and not saved, as brush lists mark it
    std::function<bool()> tweaked;
    QPointer<QAction> shortcutAction;
    /// The number key for its place in the strip, shown when it has no key of its own
    std::function<QAction *()> placeAction;
    /// Its key in its corner (too small a button has no room for it)
    bool showsKey {true};

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    QPoint m_pressPos;
    bool m_dragged {false};
};

/// A gap between groups of items; a double click names the group after it
class KisStudioGap : public QWidget
{
public:
    /// \p side: how thick the strip is; \p flat: it lies, its items in a row
    KisStudioGap(const QString &name, bool flat, int side, QWidget *parent);

    std::function<void()> onDrag;
    std::function<void(const QString &name)> onRename;

    QFont nameFont() const;
    /// Whether \p name fits in full; names are never elided
    bool fits(const QString &name) const;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// As tall as a gap or a name needs across a standing strip; along a lying one, as wide as its name
    void setRestingSize();
    /// Edits the name in place: Return or clicking away keeps it, Escape cancels
    void startEditing();
    void finishEditing(bool keep);

    QString m_name;
    bool m_flat {false};
    int m_side {40};
    QPointer<QLineEdit> m_editor;
    QPoint m_pressPos;
    bool m_dragged {false};
};

#endif // KISSTUDIOITEMBUTTON_H
