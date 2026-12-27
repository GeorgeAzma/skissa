/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISSTUDIOTOOLSTRIP_H
#define KISSTUDIOTOOLSTRIP_H

#include <functional>

#include <QComboBox>
#include <QIcon>
#include <QPointer>
#include <QWidget>

class QAbstractButton;
class QHBoxLayout;
class QToolButton;
class QSpinBox;
class QMenu;
class KisOptionButtonStrip;
class KisStudioOptionRows;
class KisStudioSelectionAdjust;

/**
 * Shows the active tool's most used options in the top bar: transform modes,
 * selection modes with Grow and Soft for the selection there is, what Move
 * moves, the crop's shape and what it crops, gradient shapes, what the fill
 * tool fills and with what and its threshold, and a shape's fill and outline.
 * The buttons drive the tool's own option widgets, so the two always agree.
 */
class KisStudioToolStrip : public QWidget
{
    Q_OBJECT
public:
    explicit KisStudioToolStrip(QWidget *parent = nullptr);

    /// Rebuilds the strip from the option widgets the active tool just provided
    void setOptionWidgets(const QList<QPointer<QWidget>> &widgets);
    bool hasOptions() const { return m_hasOptions; }
    /// False when the bar holds all of the tool's options, and so its options panel would be empty
    bool optionsLeft() const;
    /// Opens the tool's ⋯ menu, if it has one
    void showMore();

    /// Whether the shape being drawn is outlined with the brush, and filled with a pattern (each true for other tools)
    bool outlines() const { return !m_outline || m_outline->currentIndex() != 0; }
    bool fillsWithPattern() const { return !m_fill || m_fill->currentIndex() == 3; }
    /// Called when either of them changes
    std::function<void()> shapeChanged;

private:
    void clear();
    void addGap();
    QToolButton *addButton(const QIcon &icon, const QString &toolTip);
    /// Adds a button that clicks \p source and follows its checked state
    QToolButton *mirror(QAbstractButton *source, const QIcon &icon = QIcon());
    void addTransformModes(QWidget *options);
    /// Push's own modes and size, shown while Push is the mode; Krita's other liquify modes in \p menu
    void addPushModes(QWidget *options, QMenu *menu, const QList<QPointer<QWidget>> &moves);
    void mirrorCombo(QComboBox *combo, const QVector<int> &indexes, const QVector<QIcon> &icons);

    /// Grow and Soft, on the selection there is (selection tools)
    /// Grow and Soft, after a gap unless they follow the tool's own value
    void addSelectionAdjust(bool gap);
    /// Deselect and Invert
    void addSelectionCommands();
    /// The text's font, written in itself, opening the fonts
    void addFontChip();
    /// The Stay inside the lines switch, shared with brushes
    void addInsideLines();
    /// What a fill fills with, the same on the Fill tool's bar (\p fills, its own buttons) and the gradient's (null)
    void addFillWith(KisOptionButtonStrip *fills);
    /// The pattern a fill paints with, shown while \p fillsWithPattern is on; a click picks another
    void addGradientStrip();
    /// One button showing \p combo's choice as its picture, the others in its menu
    void mirrorComboAsMenu(QComboBox *combo, const QVector<QIcon> &icons, const QString &toolTip);
    /// A scrubber for \p spin, both following each other
    void mirrorSpin(QSpinBox *spin, int kind, const QString &toolTip, int defaultValue);
    /// The crop tool's shape: free or a ratio (the image's own too), held by its ratio lock
    void addCropAspects(QWidget *options);

    /// A ⋯ button whose menu is returned to fill
    QMenu *addMore();
    /// \p source, a switch of the tool's options, as a checked entry behind ⋯ (\p text, or its own), out of the options
    void addMoreSwitch(QAbstractButton *source, const QString &text = QString());
    /// \p source, a button of the tool's options, as an entry behind ⋯ that clicks it, out of the options
    void addMoreCommand(QAbstractButton *source, const QString &text);
    /// The entries gathered by addMoreSwitch() and addMoreCommand(), in the ⋯ at the bar's end
    void finishMore();
    /// The enclose and fill tool: how it encloses, its threshold, its switches behind ⋯
    void addEncloseAndFill(QWidget *options);
    /// Ways to add reference images, and their sets behind ⋯
    void addReferenceImages(QWidget *options);
    /// The comic panel tool's gutter width
    void addGutter(QWidget *options);
    /// The measured length in its unit, and the angle
    void addMeasure(QWidget *options);
    /// Puts the Studio's rows on the tool's card in place of what the bar left of Krita's forms
    void showRows();
    /// Hides the titles and lines of the card's sections that tell nothing
    void tidyCard();
    /// The text tool's commands behind ⋯, on the object Krita's text options page uses
    void addTextCommands(QObject *manager);

    QList<QPointer<QWidget>> m_options;
    QList<QPointer<KisStudioOptionRows>> m_rows;
    QPointer<QWidget> m_cardDock;
    QPointer<QToolButton> m_more;
    QPointer<QComboBox> m_fill;
    QPointer<QComboBox> m_outline;
    /// What goes behind ⋯ once the bar is made: a switch (checkable) or a command, and its text
    struct MoreEntry {
        QPointer<QAbstractButton> source;
        QString text;
        bool checkable;
    };
    QList<MoreEntry> m_moreLater;
    QHBoxLayout *m_layout {nullptr};
    /// Holds the buttons of the tool before until they are deleted, never shown
    QWidget *m_leaving {nullptr};
    KisStudioSelectionAdjust *m_adjust {nullptr};
    bool m_hasOptions {false};
};

#endif // KISSTUDIOTOOLSTRIP_H
