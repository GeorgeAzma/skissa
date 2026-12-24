/*
 *  SPDX-FileCopyrightText: 2013 Sven Langkamp <sven.langkamp@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */


#ifndef PALETTEDOCKER_DOCK_H
#define PALETTEDOCKER_DOCK_H

#include <QDockWidget>
#include <QModelIndex>
#include <QScopedPointer>
#include <QPointer>
#include <KisStudioPaint.h>
#include <QTimer>

#include <KoResourceServer.h>
#include <resources/KoColorSet.h>

#include <kis_canvas2.h>
#include <kis_mainwindow_observer.h>
#include <KisView.h>


class KisViewManager;
class KisCanvasResourceProvider;
class KisPaletteModel;
class KisPaletteEditor;
class KisPopupButton;
class PaletteGrid;
class PaletteList;
class RecentStrip;
class QToolButton;

/**
 * One row of the colors painted with, a button for the palettes at its end; the chosen palette's swatches under it. A swatch is
 * dragged to move it, off the panel to remove it; its card (right click) edits it; "+" adds the current color.
 */
class PaletteDockerDock : public QDockWidget, public KisMainwindowObserver, public KoResourceServerObserver<KoColorSet>
{
    Q_OBJECT
public:
    PaletteDockerDock();
    ~PaletteDockerDock() override;

public: // QDockWidget
    void setCanvas(KoCanvasBase *canvas) override;
    void unsetCanvas() override;

public: // KisMainWindowObserver
    void setViewManager(KisViewManager* kisview) override;

public: //KoResourceServerObserver
    void unsetResourceServer() override;
    void resourceAdded(QSharedPointer<KoColorSet> resource) override;
    void removingResource(QSharedPointer<KoColorSet> resource) override;
    void resourceChanged(QSharedPointer<KoColorSet> resource) override;

private Q_SLOTS:
    void slotAddPalette();
    void slotRemovePalette(KoColorSetSP );
    void slotImportPalette();
    void slotExportPalette(KoColorSetSP );
    void slotSetColorSet(KoColorSetSP colorSet);
    void slotFGColorResourceChanged(const KoColor& color);
    /// A color painted with: first among the recent ones
    void slotColorUsed(const KoColor &color);
    void slotStoragesChanged(const QString &location);
    void updateHeader();

private:
    bool canEdit() const;
    bool isGlobal() const;
    /// A new palette of \p colors, shown at once
    void addPalette(const QVector<QColor> &colors);
    KisSwatch newSwatch(const KoColor &color) const;
    void pickSwatch(const QModelIndex &index);
    /// In \p emptySlot, or a new row under the first group when it is invalid
    void addColor(const KoColor &color, const QModelIndex &emptySlot);
    /// \p palette picked by the user, or none, which then stays so
    void choosePalette(KoColorSetSP palette);
    /// The patterns or the gradients in the palette's place; Color: the palette
    void showPaints(KisStudioPaint::Kind kind);
    void paintChanged();
    void showPaintCard(KoResourceSP paint, QWidget *anchor);
    void updateRecentStrip();
    void saveRecent();
    void pickRecent(int index);
    void showRecentCard(int index, QWidget *anchor);
    void moveSwatch(const QModelIndex &from, const QModelIndex &to);
    void removeSwatch(const QModelIndex &index);
    void showSwatchCard(const QModelIndex &index, QWidget *anchor);
    /// What can be done with \p palette, beside \p anchor
    void showPaletteCard(KoColorSetSP palette, QWidget *anchor);

private /* member variables */:
    KisPaletteModel *m_model;
    PaletteList *m_paletteList;
    PaletteGrid *m_grid {nullptr};
    RecentStrip *m_recentStrip {nullptr};
    KisStudioPaintGrid *m_paints {nullptr};
    KisStudioPaint::Kind m_shownPaints {KisStudioPaint::Color};
    /// The patterns and gradients last painted with, newest first
    QVector<KoResourceSP> m_recentPaints;
    /// The colors last painted with, newest first
    QVector<KoColor> m_recent;
    /// What the row shows: the image's colors, then the other recent ones
    QVector<KoColor> m_shownRecent;
    /// Not written to the config after every stroke
    QTimer m_recentSave;
    KisPopupButton *m_paletteButton {nullptr};
    QToolButton *m_undo {nullptr};
    QToolButton *m_redo {nullptr};

    QPointer<KisViewManager> m_view;
    KisCanvasResourceProvider *m_resourceProvider {nullptr};

    KoResourceServer<KoColorSet> * const m_rServer;

    QPointer<KisDocument> m_activeDocument;
    QSharedPointer<KoColorSet> m_currentColorSet;
    QScopedPointer<KisPaletteEditor> m_paletteEditor;
    /// To the current palette's undo stack
    QList<QMetaObject::Connection> m_paletteConnections;
    /// To the image's color history
    QList<QMetaObject::Connection> m_historyConnections;

    bool m_colorSelfUpdate {false};
};


#endif
