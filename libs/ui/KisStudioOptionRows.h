/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */
#ifndef KISSTUDIOOPTIONROWS_H
#define KISSTUDIOOPTIONROWS_H

#include <functional>

#include <QPointer>
#include <QTimer>
#include <QVector>
#include <QWidget>

class QVBoxLayout;

/**
 * A tool's options as the Studio's own rows, in place of the form Krita made for them: a value row for each number,
 * a switch for each check box, a row opening its choices for each combo box. The form stays out of sight and keeps
 * doing the work, so the tool, its settings and the rows always agree. A row shows while the tool offers what it
 * changes: what the form hides or greys is away.
 *
 * The properties below, set on a widget of the form, say what the form can't.
 */
class KisStudioOptionRows : public QWidget
{
public:
    /// The row's name, where the form's own is missing or long
    static constexpr const char *nameProperty = "studioRowName";
    /// The value a right click puts back
    static constexpr const char *defaultProperty = "studioRowDefault";
    /// On a strip of buttons: the first is off and the second on, a switch by this name
    static constexpr const char *switchProperty = "studioRowSwitch";

    /// \p label names a widget in its form, \p hide keeps one out of sight. With \p keepForm the form also has what no
    /// row can show (a list of colors) and stays, under the rows, without what they do
    KisStudioOptionRows(QWidget *form, bool keepForm, const std::function<QString(QWidget *)> &label, const std::function<void(QWidget *)> &hide);

    /// Another tool was taken up: goes for good, and at once
    void retire();

    /// Whether \p form has anything a row can show
    static bool canShow(const QWidget *form);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    struct Row {
        QPointer<QWidget> source;
        QWidget *row;
        /// Writes the form's value in the row
        std::function<void()> show;
    };
    void collect(QWidget *widget);
    void add(QWidget *source, QWidget *row, const std::function<void()> &show);
    QString nameOf(QWidget *source) const;
    template <typename Spin>
    void addNumber(Spin *spin, int decimals);
    /// Shows the rows of what the form offers now, as it has it
    void refresh();

    QPointer<QWidget> m_form;
    std::function<QString(QWidget *)> m_label;
    QVBoxLayout *m_layout;
    QVector<Row> m_rows;
    QTimer m_later;
    /// Runs while the rows are seen
    QTimer m_following;
    bool m_keepsForm;
};

#endif // KISSTUDIOOPTIONROWS_H
