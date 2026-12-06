/* This file is part of the KDE project
 * SPDX-FileCopyrightText: 2017 Scott Petrovic <scottpetrovic@gmail.com>
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "dialogs/KisDlgSavePreset.h"

#include <QDebug>
#include <QDate>
#include <QTime>
#include <QVBoxLayout>
#include <QDialogButtonBox>
#include <QMessageBox>

#include <KoFileDialog.h>
#include "KisImportExportManager.h"
#include "QDesktopServices"
#include "KisResourceServerProvider.h"
#include <kis_paintop_preset_icon_library.h>
#include <KisResourceUserOperations.h>
#include <KisResourceModel.h>
#include <QRegularExpression>
#include "widgets/KisBrushListArranger.h"

#include <kstandardguiitem.h>


KisPresetSaveWidget::KisPresetSaveWidget(QWidget * parent)
    : KisPaintOpPresetSaveDialog(parent)
{
    // this is setting the area we will "capture" for saving the brush preset. It can potentially be a different
    // area that the entire scratchpad
    brushPresetThumbnailWidget->setCutoutOverlayRect(QRect(0, 0, brushPresetThumbnailWidget->height(), brushPresetThumbnailWidget->width()));


    // we will default to reusing the previous preset thumbnail
    // have that checked by default, hide the other elements, and load the last preset image
    connect(clearBrushPresetThumbnailButton, SIGNAL(clicked(bool)), brushPresetThumbnailWidget, SLOT(fillDefault()));
    connect(loadImageIntoThumbnailButton, SIGNAL(clicked(bool)), this, SLOT(loadImageFromFile()));

    connect(loadScratchPadThumbnailButton, SIGNAL(clicked(bool)), this, SLOT(loadScratchpadThumbnail()));
    connect(loadExistingThumbnailButton, SIGNAL(clicked(bool)), this, SLOT(loadExistingThumbnail()));
    connect(loadIconLibraryThumbnailButton, SIGNAL(clicked(bool)), this, SLOT(loadImageFromLibrary()));

    KGuiItem::assign(buttons->button(QDialogButtonBox::Save), KStandardGuiItem::save());
    KGuiItem::assign(buttons->button(QDialogButtonBox::Cancel), KStandardGuiItem::cancel());
    connect(buttons, SIGNAL(accepted()), this, SLOT(savePreset()));
    connect(buttons, SIGNAL(rejected()), this, SLOT(close()));
}

KisPresetSaveWidget::~KisPresetSaveWidget()
{

}

void KisPresetSaveWidget::scratchPadSetup(KisCanvasResourceProvider* resourceProvider)
{
    m_resourceProvider = resourceProvider;

    brushPresetThumbnailWidget->setupScratchPad(m_resourceProvider, Qt::white);
}

void KisPresetSaveWidget::showDialog()
{
    setModal(true);

    // set the name of the current brush preset area.
    KisPaintOpPresetSP preset = m_resourceProvider->currentPreset();

    // UI will look a bit different if we are saving a new brush
    if (m_useNewBrushDialog) {
        setWindowTitle(i18n("Save New Brush Preset"));
        newBrushNameTexField->setVisible(true);
        clearBrushPresetThumbnailButton->setVisible(true);
        loadImageIntoThumbnailButton->setVisible(true);
        currentBrushNameLabel->setVisible(false);

        // If the id is -1, this is a new preset that has never been saved, so it cannot be a copy
        QString name = preset->name();
        if (preset && preset->resourceId() > -1) {
            name.append(" ").append(i18n("Copy"));
        }
        newBrushNameTexField->setText(name);


    } else {
        setWindowTitle(i18n("Save Brush Preset"));

        if (preset) {
            currentBrushNameLabel->setText(preset->name());
        }

        newBrushNameTexField->setVisible(false);
        currentBrushNameLabel->setVisible(true);
    }

    brushPresetThumbnailWidget->paintPresetImage();

    open();
}

void KisPresetSaveWidget::loadImageFromFile()
{
    // create a dialog to retrieve an image file.
    KoFileDialog dialog(0, KoFileDialog::OpenFile, "OpenDocument");
    dialog.setMimeTypeFilters(KisImportExportManager::supportedMimeTypes(KisImportExportManager::Import));
    dialog.setDefaultDir(QStandardPaths::writableLocation(QStandardPaths::HomeLocation));
    QString filename = dialog.filename(); // the filename() returns the entire path & file name, not just the file name


    if (filename != "") { // empty if "cancel" is pressed
        // take that file and load it into the thumbnail are
        const QImage imageToLoad(filename);

        brushPresetThumbnailWidget->fillTransparent(); // clear the background in case our new image has transparency
        brushPresetThumbnailWidget->paintCustomImage(imageToLoad);
    }

}

void KisPresetSaveWidget::loadScratchpadThumbnail()
{
    brushPresetThumbnailWidget->paintCustomImage(scratchPadThumbnailArea);
}

void KisPresetSaveWidget::loadExistingThumbnail()
{
    brushPresetThumbnailWidget->paintPresetImage();
}

void KisPresetSaveWidget::loadImageFromLibrary()
{
    //add dialog code here.
    QDialog dialog;
    dialog.setWindowTitle(i18n("Preset Icon Library"));
    QVBoxLayout *layout = new QVBoxLayout(&dialog);

    KisPaintopPresetIconLibrary *libWidget = new KisPaintopPresetIconLibrary(&dialog);
    layout->addWidget(libWidget);
    QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    KGuiItem::assign(buttons->button(QDialogButtonBox::Ok), KStandardGuiItem::ok());
    KGuiItem::assign(buttons->button(QDialogButtonBox::Cancel), KStandardGuiItem::cancel());
    connect(buttons, SIGNAL(accepted()), &dialog, SLOT(accept()));
    connect(buttons, SIGNAL(rejected()), &dialog, SLOT(reject()));
    layout->addWidget(buttons);

    //if dialog accepted, get image.
    if (dialog.exec() == QDialog::Accepted) {

        QImage presetImage = libWidget->getImage();
        brushPresetThumbnailWidget->paintCustomImage(presetImage);
    }
}

void KisPresetSaveWidget::setFavoriteResourceManager(KisFavoriteResourceManager * favManager)
{
    m_favoriteResourceManager = favManager;
}

void KisPresetSaveWidget::savePreset()
{
    KisPaintOpPresetSP curPreset = m_resourceProvider->currentPreset();
    if (!curPreset) {
        return;
    }

    // if we are saving a new brush, use what we type in for the input
    QString presetFileName = m_useNewBrushDialog ? newBrushNameTexField->text() : curPreset->name();
    // We don't want dots or spaces in the filenames
    presetFileName = presetFileName.replace(' ', '_').replace('.', '_');
    QString extension = curPreset->defaultFileExtension();

    // Ensure the filename has the corresponding extension
    if (!presetFileName.endsWith(extension)) {
        presetFileName.append(extension);
    }

    bool success = true;

    if (m_useNewBrushDialog) {
        success = addCopy(curPreset, newBrushNameTexField->text(), brushPresetThumbnailWidget->cutoutOverlay());
    }
    else { // saving a preset that is replacing an existing one
        curPreset->setName(m_useNewBrushDialog ? newBrushNameTexField->text() : curPreset->name());
        curPreset->setImage(brushPresetThumbnailWidget->cutoutOverlay());
        // Ensure it has the updated name (for mypaint serialization) -- BUG 445282
        curPreset->setFilename(presetFileName);

        if (!KisResourceUserOperations::updateResourceWithUserInput(this, curPreset)) {
            success = false;
        }

        // this helps updating the thumbnail in the big label in the editor
        if (success) Q_EMIT resourceSelected(curPreset);
    }


    //    // HACK ALERT! the server does not notify the observers
    //    // automatically, so we need to call the update manually!
    //    rServer->tagCategoryMembersChanged();
    if (success) {
        m_favoriteResourceManager->updateFavoritePresets();
        close(); // we are done... so close the save brush dialog
    }

}



bool KisPresetSaveWidget::addCopy(KisPaintOpPresetSP preset, const QString &name, const QImage &image)
{
    QString presetFileName = QString(name).replace(' ', '_').replace('.', '_');
    const QString extension = preset->defaultFileExtension();
    if (!presetFileName.endsWith(extension)) {
        presetFileName.append(extension);
    }
    KisPaintOpPresetSP newPreset = preset->clone().dynamicCast<KisPaintOpPreset>();
    newPreset->setResourceId(-1); // so it won't confuse anything into overwriting
    newPreset->setFilename(presetFileName);
    newPreset->setName(name);
    newPreset->setImage(image);
    newPreset->setValid(true);
    newPreset->setStorageLocation("");
    if (!KisResourceUserOperations::addResourceWithUserInput(this, newPreset)) {
        return false;
    }
    // found where the brush it came from is
    KisBrushListArranger::placeCopy(preset->resourceId(), preset->filename(), newPreset->resourceId(), newPreset->filename());
    // trying to get brush preset to load after it is created
    Q_EMIT resourceSelected(newPreset);
    return true;
}

void KisPresetSaveWidget::saveCopy()
{
    KisPaintOpPresetSP preset = m_resourceProvider ? m_resourceProvider->currentPreset() : KisPaintOpPresetSP();
    if (!preset) return;
    // "Flow 2", or the next number neither a brush's name nor a file holds
    QString base = preset->name();
    const QRegularExpression numbered(QStringLiteral("^(.*\\S) (\\d+)$"));
    int n = 2;
    const QRegularExpressionMatch match = numbered.match(base);
    if (match.hasMatch()) {
        base = match.captured(1);
        n = match.captured(2).toInt() + 1;
    }
    KisResourceModel model(ResourceType::PaintOpPresets);
    model.setResourceFilter(KisResourceModel::ShowAllResources);
    QString name;
    for (;; n++) {
        name = QStringLiteral("%1 %2").arg(base).arg(n);
        const QString file = QString(name).replace(' ', '_').replace('.', '_') + preset->defaultFileExtension();
        if (!KisResourceUserOperations::resourceNameIsAlreadyUsed(&model, name) && model.resourcesForFilename(file).isEmpty()) {
            break;
        }
    }
    if (addCopy(preset, name, preset->image()) && m_favoriteResourceManager) {
        m_favoriteResourceManager->updateFavoritePresets();
    }
}

void KisPresetSaveWidget::saveScratchPadThumbnailArea(QImage image)
{
    scratchPadThumbnailArea = image;
}


void KisPresetSaveWidget::useNewBrushDialog(bool show)
{
    m_useNewBrushDialog = show;
}

