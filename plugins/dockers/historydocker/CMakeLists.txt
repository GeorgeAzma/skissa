set(kritahistorydocker_SOURCES
    History.h
    History.cpp
    HistoryDock.h
    HistoryDock.cpp
    # in place of Krita's KisUndoView and KisUndoModel
    KisStudioHistoryList.cpp
    KisStudioHistoryList.h
    KisStudioHistoryModel.cpp
    KisStudioHistoryModel.h
)

kis_add_library(kritahistorydocker MODULE ${kritahistorydocker_SOURCES})
target_link_libraries(kritahistorydocker kritaimage kritaui)
install(TARGETS kritahistorydocker  DESTINATION ${KRITA_PLUGIN_INSTALL_DIR})
