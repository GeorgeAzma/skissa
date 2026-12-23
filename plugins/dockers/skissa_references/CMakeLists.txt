#
# SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
#
# SPDX-License-Identifier: GPL-2.0-or-later
#
# Skissa's references: pictures and pages to look at beside the canvas, as a panel

kis_add_library(kritaskissareferences MODULE ReferencesDocker.cpp WebReference.cpp)
target_link_libraries(kritaskissareferences kritaui Qt${QT_MAJOR_VERSION}::Network)
install(TARGETS kritaskissareferences DESTINATION ${KRITA_PLUGIN_INSTALL_DIR})

# Pages run in Windows' own web view. Only a small loader ships (Microsoft.Web.WebView2 from nuget.org, unpacked; BSD
# license); it is loaded with the first page, so without it everything else works
if (WIN32)
    set(WEBVIEW2_SDK "${CMAKE_SOURCE_DIR}/../krita-deps/webview2-sdk" CACHE PATH "Microsoft.Web.WebView2, unpacked")
    if (EXISTS "${WEBVIEW2_SDK}/build/native/include/WebView2.h" AND CMAKE_SIZEOF_VOID_P EQUAL 8)
        target_compile_definitions(kritaskissareferences PRIVATE HAVE_WEBVIEW2)
        target_include_directories(kritaskissareferences SYSTEM PRIVATE "${WEBVIEW2_SDK}/build/native/include")
        install(FILES "${WEBVIEW2_SDK}/build/native/x64/WebView2Loader.dll" DESTINATION ${KDE_INSTALL_BINDIR})
        install(FILES "${WEBVIEW2_SDK}/LICENSE.txt" "${WEBVIEW2_SDK}/NOTICE.txt" DESTINATION ${KDE_INSTALL_DATADIR}/licenses/webview2)
    endif()
endif()
