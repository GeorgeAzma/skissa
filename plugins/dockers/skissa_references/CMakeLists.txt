#
# SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
#
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Skissa's references: pictures to look at beside the canvas, as a panel

kis_add_library(kritaskissareferences MODULE ReferencesDocker.cpp)
target_link_libraries(kritaskissareferences kritaui Qt${QT_MAJOR_VERSION}::Network)
install(TARGETS kritaskissareferences DESTINATION ${KRITA_PLUGIN_INSTALL_DIR})
