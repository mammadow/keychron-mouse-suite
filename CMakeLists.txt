cmake_minimum_required(VERSION 3.20)
project(keychron_mouse_suite VERSION 2.10.2 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT WIN32)
    message(FATAL_ERROR "keychron_mouse_suite targets Windows (Win32/HID APIs)")
endif()

add_compile_definitions(
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _WIN32_WINNT=0x0A00
    WINVER=0x0A00
    NTDDI_VERSION=0x0A000000
)

configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/assets/version.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/generated/version.h
    @ONLY
)
include_directories(${CMAKE_CURRENT_BINARY_DIR}/generated)
set_source_files_properties(
    assets/tray.rc
    PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h;${CMAKE_CURRENT_SOURCE_DIR}/assets/version_info.rc;${CMAKE_CURRENT_SOURCE_DIR}/assets/app.manifest;${CMAKE_CURRENT_SOURCE_DIR}/assets/app.ico"
)
set_source_files_properties(
    assets/cli.rc
    PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h;${CMAKE_CURRENT_SOURCE_DIR}/assets/version_info.rc;${CMAKE_CURRENT_SOURCE_DIR}/assets/cli.manifest;${CMAKE_CURRENT_SOURCE_DIR}/assets/app.ico"
)
set_source_files_properties(
    assets/gui.rc
    PROPERTIES OBJECT_DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/generated/version.h;${CMAKE_CURRENT_SOURCE_DIR}/assets/version_info.rc;${CMAKE_CURRENT_SOURCE_DIR}/assets/gui.manifest;${CMAKE_CURRENT_SOURCE_DIR}/assets/gui.ico;${CMAKE_CURRENT_SOURCE_DIR}/assets/m7_device.png"
)

if(MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
    set(KC_WARN_FLAGS /W4 /WX /utf-8)
    set(KC_OPT_FLAGS
        $<$<CONFIG:Release>:/O2>
        /GS
        /sdl
        /guard:cf
    )
    set(KC_LINK_OPT_FLAGS
        /DYNAMICBASE
        /NXCOMPAT
        /HIGHENTROPYVA
        /GUARD:CF
        /TSAWARE
        /DEPENDENTLOADFLAG:0x800
        $<$<CONFIG:Release>:/OPT:REF>
        $<$<CONFIG:Release>:/OPT:ICF>
    )
else()
    set(KC_WARN_FLAGS
        -Wall -Wextra -Wpedantic -Wshadow -Wundef $<$<COMPILE_LANGUAGE:C>:-Wstrict-prototypes>
        -Wformat -Wformat-security -Wnull-dereference -Winit-self
        $<$<COMPILE_LANGUAGE:C>:-Wold-style-definition> -Wvla -Werror
    )
    set(KC_OPT_FLAGS
        $<$<CONFIG:Release>:-Os>
        $<$<CONFIG:Release>:-D_FORTIFY_SOURCE=2>
        $<$<CONFIG:Release>:-ffunction-sections>
        $<$<CONFIG:Release>:-fdata-sections>
        -fstack-protector-strong
        -ftrivial-auto-var-init=zero
    )
    set(KC_LINK_OPT_FLAGS
        -Wl,--nxcompat
        -Wl,--dynamicbase
        -Wl,--high-entropy-va
        -Wl,--tsaware
        -Wl,-Bstatic -lssp -Wl,-Bdynamic
        $<$<CONFIG:Release>:-Wl,--gc-sections>
        $<$<CONFIG:Release>:-s>
    )
endif()

add_library(keychron_pure STATIC
    src/gui_drafts.c
    src/macro_edit.c
    src/key_board.c
    src/gui_trial.c
    src/protocol.c
    src/m7_protocol.c
    src/glyph_blit.c
    src/aim_calib.c
    src/cross_proto.c
)
target_include_directories(keychron_pure PUBLIC src)
target_compile_options(keychron_pure PRIVATE ${KC_WARN_FLAGS} ${KC_OPT_FLAGS})
if(NOT MSVC)
    target_link_libraries(keychron_pure PUBLIC m)
endif()

add_library(keychron_win STATIC
    src/hid_win.c
    src/m7_hid_win.c
    src/aim_rawaccel_win.c
    src/icon_render.c
    src/settings_win.c
    src/updater_win.c
)
target_include_directories(keychron_win PUBLIC src)
target_compile_options(keychron_win PRIVATE ${KC_WARN_FLAGS} ${KC_OPT_FLAGS})
target_link_libraries(keychron_win PUBLIC keychron_pure hid cfgmgr32 gdi32 user32 advapi32)

# Palette, dialogs, menus and message boxes shared by the configurator and the tray.
add_library(keychron_ui STATIC
    src/theme_core.c
    src/popup_win.c
)
target_include_directories(keychron_ui PUBLIC src)
target_compile_options(keychron_ui PRIVATE ${KC_WARN_FLAGS} ${KC_OPT_FLAGS})
target_link_libraries(keychron_ui PUBLIC gdi32 user32 advapi32)

add_executable(keychron-battery-tray WIN32
    src/tray_main.c
    src/osd_win.c
    assets/tray.rc
)
target_compile_options(keychron-battery-tray PRIVATE ${KC_WARN_FLAGS} ${KC_OPT_FLAGS})
if(MSVC)
    target_link_options(keychron-battery-tray PRIVATE /MANIFEST:NO /ENTRY:wWinMainCRTStartup ${KC_LINK_OPT_FLAGS})
else()
    target_link_options(keychron-battery-tray PRIVATE -municode -mwindows ${KC_LINK_OPT_FLAGS})
endif()
target_link_libraries(keychron-battery-tray PRIVATE keychron_win keychron_ui shell32 user32 gdi32 advapi32 hid)

add_executable(keychron-battery
    src/cli_main.c
    assets/cli.rc
)
target_compile_options(keychron-battery PRIVATE ${KC_WARN_FLAGS} ${KC_OPT_FLAGS})
if(MSVC)
    target_link_options(keychron-battery PRIVATE /MANIFEST:NO /ENTRY:wmainCRTStartup ${KC_LINK_OPT_FLAGS})
else()
    target_link_options(keychron-battery PRIVATE -municode ${KC_LINK_OPT_FLAGS})
endif()
target_link_libraries(keychron-battery PRIVATE keychron_win hid)

add_executable(keychron-mouse-gui WIN32
    src/gui_main.c
    src/gui_sidebar.c
    src/gui_studio.c
    src/gui_dialogs.c
    src/gui_render_win.cpp
    src/gui_theme.c
    src/gui_tab_perf.c
    src/gui_tab_keys.c
    src/gui_tab_macros.c
    src/gui_macro_timeline.c
    src/gui_macro_dialogs.c
    src/gui_key_picker.c
    src/gui_tab_aim.c
    src/gui_aim_history.c
    src/gui_tab_assist.c
    src/gui_tab_cross.c
    src/gui_screen_map.c
    src/gui_tab_tools.c
    src/gui_dyn_dpi.c
    src/cross_win.c
    src/gui_hz_tester.c
    src/gui_batt_history.c
    src/gui_storage_win.c
    assets/gui.rc
)
target_compile_options(keychron-mouse-gui PRIVATE ${KC_WARN_FLAGS} ${KC_OPT_FLAGS})
if(MSVC)
    target_link_options(keychron-mouse-gui PRIVATE /MANIFEST:NO /ENTRY:wWinMainCRTStartup ${KC_LINK_OPT_FLAGS})
else()
    target_link_options(keychron-mouse-gui PRIVATE -municode -mwindows ${KC_LINK_OPT_FLAGS})
endif()
target_link_libraries(keychron-mouse-gui PRIVATE keychron_win keychron_ui d2d1 dwrite dxguid comctl32 comdlg32 shell32 user32 gdi32 advapi32 hid ws2_32 winmm ole32)

install(TARGETS keychron-battery-tray keychron-battery keychron-mouse-gui RUNTIME DESTINATION bin)

enable_testing()
add_executable(keychron_tests
    tests/test_core.c
)
target_compile_options(keychron_tests PRIVATE ${KC_WARN_FLAGS})
target_link_libraries(keychron_tests PRIVATE keychron_pure)
add_test(NAME core_tests COMMAND keychron_tests)

add_executable(keychron_win_tests
    tests/test_win.c
    src/gui_storage_win.c
    src/osd_win.c
)
target_compile_options(keychron_win_tests PRIVATE ${KC_WARN_FLAGS})
target_compile_definitions(keychron_win_tests PRIVATE
    KC_TEST_CLI_EXE="$<TARGET_FILE:keychron-battery>"
    KC_TEST_GUI_EXE="$<TARGET_FILE:keychron-mouse-gui>"
)
target_link_libraries(keychron_win_tests PRIVATE keychron_win keychron_ui comdlg32)
add_dependencies(keychron_win_tests keychron-battery keychron-mouse-gui)
add_test(NAME win_icon_tests COMMAND keychron_win_tests)

# Two copies of the real Cross-Screen engine in one process, over the loopback address.
add_executable(keychron_cross_tests
    tests/test_cross.c
)
target_compile_options(keychron_cross_tests PRIVATE ${KC_WARN_FLAGS})
target_link_libraries(keychron_cross_tests PRIVATE keychron_win ws2_32 shell32)
add_test(NAME cross_tests COMMAND keychron_cross_tests)

# The real tray program with a simulated mouse, without its icon, banner and hooks.
add_executable(keychron_tray_tests
    tests/test_tray.c
    src/osd_win.c
)
target_compile_options(keychron_tray_tests PRIVATE ${KC_WARN_FLAGS})
target_link_libraries(keychron_tray_tests PRIVATE keychron_win keychron_ui shell32 user32 gdi32 advapi32 hid)
add_test(NAME tray_tests COMMAND keychron_tray_tests)
