#
# SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Skissa's own files in kritaui, compiled as a part of their own: changing one doesn't make Qt's moc
# check every kritaui header again (a quarter of a million timestamps, seconds on every build), and
# merges from Krita don't meet the fork's lines in kritaui's list.

set(skissa_ui_SRCS
    KisColorAreas.cpp
    KisColorDrop.cpp
    KisHiddenColors.cpp
    KisLastStrokeReplay.cpp
    KisSafeSave.cpp
    KisSelectionSoftness.cpp
    KisSelectionEdgePicture.cpp
    KisSettingsRegistry.cpp
    KisSettingsTransfer.cpp
    KisSettingsUndo.cpp
    KisSkissaUpdater.cpp
    KisStudioAimedLayer.cpp
    KisStudioBarButtons.cpp
    KisStudioBrushEditor.cpp
    KisStudioBrushMemory.cpp
    KisLayerColorNames.cpp
    KisStudioBrushKeys.cpp
    KisStudioBrushPicker.cpp
    KisStudioBrushTweaks.cpp
    KisStudioCanvasHud.cpp
    KisStudioItemButton.cpp
    KisStudioItems.cpp
    KisStudioNear.cpp
    KisStudioStayInside.cpp
    KisStudioGuides.cpp
    KisStudioStripLayout.cpp
    KisStudioZoomButton.cpp
    KisStudioRing.cpp
    KisStudioColorPanel.cpp
    KisStudioControls.cpp
    KisStudioEffectOverlay.cpp
    KisStudioEffectBrush.cpp
    KisStudioEffectsPicker.cpp
    KisStudioEmptyStates.cpp
    KisStudioFind.cpp
    KisStudioGestures.cpp
    KisStudioImagePage.cpp
    KisStudioGlass.cpp
    KisStudioGround.cpp
    KisStudioGroups.cpp
    KisStudioHoldKeys.cpp
    KisStudioItemCard.cpp
    KisStudioLayout.cpp
    KisStudioLayoutBars.cpp
    KisStudioLayoutPanels.cpp
    KisStudioMakeBrush.cpp
    KisStudioMixing.cpp
    KisStudioUnderLines.cpp
    KisBrushKinds.cpp
    KisStudioMaskColors.cpp
    KisStudioMotion.cpp
    KisClipStudioKeys.cpp
    KisStudioKeySets.cpp
    KisStudioMouseKeys.cpp
    KisStudioPanelPicker.cpp
    KisStudioHistoryPage.cpp
    KisStudioPanelPages.cpp
    KisStudioSymbols.cpp
    KisStudioPenPopup.cpp
    KisStudioRings.cpp
    KisStudioPaint.cpp
    KisStudioReopen.cpp
    KisStudioScrubber.cpp
    KisStudioSelectionAdjust.cpp
    KisRedoLast.cpp
    KisNewerAutosave.cpp
    KisStudioSolo.cpp
    KisSuperellipse.cpp
    KisStudioExport.cpp
    KisStudioFontPicker.cpp
    KisStudioSettings.cpp
    KisStudioPenPreview.cpp
    KisStudioSmoothing.cpp
    KisStudioStartPage.cpp
    KisStartWindow.cpp
    $<$<PLATFORM_ID:Windows>:KisStartFrame.cpp>
    KisStudioTimelineHolder.cpp
    KisStudioTips.cpp
    KisStudioSymmetry.cpp
    KisStudioTheme.cpp
    KisStudioTools.cpp
    KisStudioToolRail.cpp
    KisStudioOptionRows.cpp
    KisStudioToolStrip.cpp
    KisStudioWindowDrag.cpp
    KisStudioWindowFrame.cpp
    KisCanvasSizeCatch.cpp
    KisPenLatency.cpp
    KisPenRecorder.cpp
    KisEffectPanels.cpp
    KisFilterStop.cpp
    KisStudioCanvasSize.cpp
    KisStudioFlash.cpp
    KisStudioGlide.cpp
    KisStudioRowGlide.cpp
    KisUpdatePacer.cpp
    dialogs/KisKeysPage.cpp
    input/KisDragValueAction.cpp
    input/KisLayerHover.cpp
    opengl/KisOpenGLGlass.cpp
    tool/KisStrokeShape.cpp
    tool/KisSteadyLine.cpp
    tool/KisStrokeSmoother.cpp
    tool/KisStudioShapeEdit.cpp
    tool/strokes/KisCoarseFilterPreview.cpp
    widgets/KisBlendModePicker.cpp
    widgets/KisCurvePresetStrip.cpp
    widgets/KisScaleFilterPreview.cpp
    widgets/KisPopupCloser.cpp
    widgets/KisPresetStrokeThumbnails.cpp
    widgets/KisBrushListArranger.cpp
    KisStudioMaskEditor.cpp
    widgets/KisStudioChips.cpp
    widgets/KisStudioItemStrip.cpp
    widgets/KisStudioCurve.cpp
    widgets/KisStudioDabPictures.cpp
    widgets/KisStudioHistoryScrubber.cpp
    widgets/KisStudioGradientStrip.cpp
    KisStudioGradientDrag.cpp
    KisStudioItemDrop.cpp
    KisStudioCommandPreview.cpp
    KisStudioImageSize.cpp
    KisStudioKritaCheck.cpp
    KisStudioColorSpace.cpp
    KisStudioCanvasHandles.cpp
    KisStudioSelectionHandles.cpp
    KisStudioPatternDrag.cpp
    KisPatternTint.cpp
    KisSelectionGestures.cpp
    KisStudioLayerStyles.cpp
    KisStudioPeek.cpp
    KisStudioViewGlide.cpp
    KisStudioGridCard.cpp
    KisStudioUndoPlace.cpp
    KisStudioGiveWay.cpp
    KisStudioStepName.cpp
    KisStudioTints.cpp
    KisStudioKeyHints.cpp
    widgets/KisStudioInlineEdit.cpp
    widgets/KisStudioPicker.cpp
    widgets/KisStudioColorField.cpp
    widgets/KisStudioGradientBar.cpp
    widgets/KisStudioPopup.cpp
    widgets/KisStudioValueRow.cpp
)

# the version releases are made as and updates compare with
file(STRINGS ${CMAKE_SOURCE_DIR}/packaging/skissa-version.txt SKISSA_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/packaging/skissa-version.txt)
set_source_files_properties(KisSkissaUpdater.cpp PROPERTIES COMPILE_DEFINITIONS SKISSA_VERSION="${SKISSA_VERSION}")

kis_add_library(kritaui_skissa OBJECT ${skissa_ui_SRCS} PCH_FILE kis_image_pch.h)
# built as kritaui itself: its exports, defines, include paths and dependencies
target_compile_definitions(kritaui_skissa PRIVATE kritaui_EXPORTS $<TARGET_PROPERTY:kritaui,COMPILE_DEFINITIONS>)
target_include_directories(kritaui_skissa PRIVATE $<TARGET_PROPERTY:kritaui,INCLUDE_DIRECTORIES>)
# Qt's GL composing (KisUpdatePacer::composeWithoutWaiting), a widget painting into a picture (KisStudioRowGlide)
target_include_directories(kritaui_skissa SYSTEM PRIVATE ${Qt${QT_MAJOR_VERSION}Gui_PRIVATE_INCLUDE_DIRS} ${Qt${QT_MAJOR_VERSION}Widgets_PRIVATE_INCLUDE_DIRS})
target_compile_options(kritaui_skissa PRIVATE $<TARGET_PROPERTY:kritaui,COMPILE_OPTIONS>)
target_link_libraries(kritaui_skissa PRIVATE $<TARGET_PROPERTY:kritaui,LINK_LIBRARIES>)
target_sources(kritaui PRIVATE $<TARGET_OBJECTS:kritaui_skissa>)
# headers made from kritaui's own forms that these files include
add_custom_target(kritaui_skissa_forms DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/ui_KisWelcomePage.h ${CMAKE_CURRENT_BINARY_DIR}/ui_KisNewsPage.h)
add_dependencies(kritaui_skissa kritaui_skissa_forms)
