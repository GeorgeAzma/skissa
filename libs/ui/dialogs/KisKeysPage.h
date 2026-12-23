/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */
#ifndef KISKEYSPAGE_H
#define KISKEYSPAGE_H

#include <QWidget>

#include <memory>

/**
 * The Keys page of the settings: every shortcut and every key held on the
 * canvas, shown on a drawn keyboard and in a list. Nothing changes until apply().
 */
class KisKeysPage : public QWidget
{
    Q_OBJECT
public:
    explicit KisKeysPage(QWidget *parent = nullptr);
    ~KisKeysPage() override;

    void apply();

    /// Shows the commands \p text finds, only the changed ones if \p changed
    void setFilter(const QString &text, bool changed);
    int changedCount() const;

Q_SIGNALS:
    void changedCountChanged(int count);
    /// A key of the drawn keyboard was picked, or let go of (empty): its commands are shown
    void keyPicked(const QString &key);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    struct Private;
    const std::unique_ptr<Private> d;
};

#endif // KISKEYSPAGE_H
