/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef KISSTUDIOGRIDPAGE_H
#define KISSTUDIOGRIDPAGE_H

#include <functional>

#include <QWidget>

class KisGridConfig;
class KisGuidesConfig;

/**
 * The Studio's Grid and guides panel, one page: what the grid is, its sizes as rows to drag and its colors, then the
 * guides. It stands for the form of GridConfigWidget, which keeps the values.
 */
class KisStudioGridPage : public QWidget
{
    Q_OBJECT
public:
    explicit KisStudioGridPage(QWidget *parent = nullptr);
    ~KisStudioGridPage() override;

    void setGrid(const KisGridConfig &config);
    void setGuides(const KisGuidesConfig &config);
    void setRulers(bool shown);

    /// Told what was changed here
    std::function<void(const KisGridConfig &)> gridChanged;
    std::function<void(const KisGuidesConfig &)> guidesChanged;
    std::function<void(bool)> rulersChanged;
    std::function<void()> guidesCleared;

private:
    void refresh();
    struct Private;
    QScopedPointer<Private> d;
};

#endif
