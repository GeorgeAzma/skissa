/*
 * SPDX-FileCopyrightText: 2019 Boudewijn Rempt <boud@valdyas.org>
 * SPDX-FileCopyrightText: 2020 Agata Cacko <cacko.azh@gmail.com>
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#ifndef KISTAGCHOOSERWIDGET_H
#define KISTAGCHOOSERWIDGET_H

#include <QWidget>

#include <functional>
#include <QMessageBox>
#include "kritaresourcewidgets_export.h"

#include <KisTag.h>
#include <KisTagModel.h>

/**
 * The tag combo box of resource choosers, on KisTagModel. "New tag…" in the list turns the box into
 * a name field; a right click (or long press) renames a tag in place; a hovered tag shows a delete
 * button, and an undo button brings it back for a few seconds. "All" and "All Untagged" are fixed.
 */
class KRITARESOURCEWIDGETS_EXPORT KisTagChooserWidget : public QWidget
{
    Q_OBJECT

public:
    explicit KisTagChooserWidget(KisTagModel* model, QString resourceType, QWidget* parent);
    ~KisTagChooserWidget() override;


    /// \brief setCurrentItem sets the tag from the param as the current tag in the combobox
    /// \param tag tag url to be set as current in the combobox
    /// \return true if successful, false if not successful
    void setCurrentItem(const QString &tag);

    /// \brief currentIndex returns the current index in tags combobox
    /// \return the index of the current item in tags combobox
    int currentIndex() const;

    /// \brief currentlySelectedTag returns the current tag from combobox
    /// \see currentIndex
    /// \return the tag that is currently selected in the tag combobox
    KisTagSP currentlySelectedTag();

    /// \brief update icon files on loading and theme change
    void updateIcons();

    /// Leaves "All" and "All untagged" out of the list while there are tags of the user's
    void setHidesAllRows(bool hides);

    /// A + beside the tag, shown while the tag is one of the user's: \p add puts things in it
    void setAddButton(const QString &toolTip, const std::function<void()> &add);
    /// While adding, the + is a ✓ that ends it, with \p extra (if any) shown beside it
    void setAdding(bool adding, const QString &toolTip, QWidget *extra = nullptr);

    /// Rows after the fold at the list's end, (key, name), chosen as tags are: kinds of resources
    void setExtras(const QVector<QPair<QString, QString>> &extras);
    /// What is shown when several are chosen: what is in all of \p included and none of \p excluded (tag urls and
    /// extras' keys); one tag alone is chosen as before
    void choose(const QStringList &included, const QStringList &excluded = QStringList());
    QStringList included() const;
    QStringList excluded() const;
    /// A tag dragged out of the list carries its url as this type
    static QString tagMimeType();

Q_SIGNALS:

    /// \brief sigTagChosen is emitted when the selected tag in the combobox changes due to user interaction or by other means
    /// \param tag current tag
    void sigTagChosen(const KisTagSP tag);
    /// Several tags or an extra are chosen; sigTagChosen came first with no tag
    void sigCombinationChosen(const QStringList &included, const QStringList &excluded);

public Q_SLOTS:

    /// \brief tagChanged slot for the signal from the combobox that the index changed
    /// \param index new index
    ///
    /// When the index in the combobox changes, for example because of user's interaction,
    ///  combobox emits a signal; this method is called when it happens.
    void tagChanged(int index);

    /// \brief addTag creates a tag with this name (asking first when one exists)
    void addTag(const QString &tag);
    void addTag(const QString &tag, KoResourceSP resource);
    void addTag(KisTagSP tag, KoResourceSP resource);

private Q_SLOTS:

    /// \brief cacheSelectedTag slot that stores current tag selection.
    ///
    /// Used to allow restoration of tag even after a model reset. Will store
    /// the tag just before model resets.
    void cacheSelectedTag();

    /// \brief restoreTagFromCache slot designed to restore a selected tag from previously cached selection.
    ///
    /// Companion to `cacheSelectedTag`, this method restore the selection after model reset.
    void restoreTagFromCache();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:


    /// \brief setCurrentIndex sets the current index in the combobox
    /// \param index index is the index of the tag in the combobox
    void setCurrentIndex(int index);

    QMessageBox::ButtonRole overwriteTagDialog(KisTagChooserWidget* parent, bool undelete);

    /// Tags made by Krita ("All", "All Untagged") have no id of their own
    static bool isUserTag(const KisTagSP tag);
    void renameTag(KisTagSP tag, const QString &name);
    /// Not deleted, only marked inactive in the database: the undo button brings it back
    void deleteTag(KisTagSP tag);
    void restoreDeletedTag();
    void startNewTag();
    /// The tag of a list row (none for "New tag…")
    KisTagSP tagAt(const QModelIndex &rowIndex) const;
    void startRename(const QModelIndex &index);
    /// Dragging a tag in the list: the row it would go before, the line showing it, and the drop
    int dropRowAt(const QPoint &pos) const;
    void showDropLine(const QPoint &pos);
    void dropTag(const QPoint &pos);
    /// The tag at \p row dragged out of the list
    void dragTagOut(int row);
    /// Ctrl or Shift: \p key joins what is chosen; Alt: its resources are left out
    void combine(const QString &key, bool leaveOut);

private:
    class Private;
    Private* const d;

};

#endif // KISTAGCHOOSERWIDGET_H
