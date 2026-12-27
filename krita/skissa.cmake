# The program is skissa.exe (skissa.com in a console). krita.exe only starts it, for what still points there: pins,
# shortcuts, "Open with", and the update of a Skissa from before the rename, whose script starts bin\krita.exe.
if (WIN32)
    set_target_properties(krita_windows_stub_exe PROPERTIES OUTPUT_NAME "skissa")
    set_target_properties(krita_windows_stub_com PROPERTIES OUTPUT_NAME "skissa")

    # skissa.exe loads krita.dll itself, after it has something on screen
    get_target_property(skissa_exe_SRCS krita_windows_stub_exe SOURCES)
    list(REMOVE_ITEM skissa_exe_SRCS windows_stub_main.cpp)
    set_target_properties(krita_windows_stub_exe PROPERTIES SOURCES "${skissa_exe_SRCS};skissa_main.cpp;${CMAKE_SOURCE_DIR}/libs/ui/KisStartFrame.cpp" LINK_LIBRARIES "user32;gdi32")
    target_include_directories(krita_windows_stub_exe PRIVATE ${CMAKE_SOURCE_DIR}/libs/ui)
    add_dependencies(krita_windows_stub_exe krita)

    add_executable(skissa_krita_bridge WIN32
        skissa_bridge.cpp
        ${krita_windows_stub_ICONS_SRCS}
        ${CMAKE_CURRENT_BINARY_DIR}/versioninfo.rc
    )
    set_target_properties(skissa_krita_bridge PROPERTIES OUTPUT_NAME "krita")
    install(TARGETS skissa_krita_bridge ${INSTALL_TARGETS_DEFAULT_ARGS})
endif ()
