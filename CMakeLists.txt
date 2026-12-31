cmake_minimum_required(VERSION 3.20)
project(TS3VoiceOverlay VERSION 1.3.0 LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "TS3VoiceOverlay is a Windows-only TeamSpeak 3 Client Plugin.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Link the MSVC runtime statically so the plugin DLL needs no separate VC++ Redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(TS3VO_BUILD_TESTS "Build unit tests for core, settings, and game detection modules" ON)

set(TS3_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/teamspeak-plugin-sdk" CACHE PATH
    "Path to the official TeamSpeak 3 Client Plugin SDK")
set(NLOHMANN_JSON_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/json" CACHE PATH
    "Path to vendored nlohmann/json include root")

# Fallback to pinned official SDK commit if cloned without --recurse-submodules (e.g. ZIP archive).
if(NOT EXISTS "${TS3_SDK_DIR}/include/ts3_functions.h")
    message(STATUS "TeamSpeak 3 Plugin SDK submodule not initialized; fetching pinned official commit...")
    include(FetchContent)
    FetchContent_Declare(
        ts3client_pluginsdk
        GIT_REPOSITORY https://github.com/teamspeak/ts3client-pluginsdk.git
        GIT_TAG        4aa90a53aa150cbf81e13bc97e68c0431b26499f
    )
    FetchContent_MakeAvailable(ts3client_pluginsdk)
    set(TS3_SDK_DIR "${ts3client_pluginsdk_SOURCE_DIR}")
endif()

if(NOT EXISTS "${TS3_SDK_DIR}/include/ts3_functions.h")
    message(FATAL_ERROR "TeamSpeak 3 Client Plugin SDK headers not found at ${TS3_SDK_DIR}/include")
endif()

if(NOT EXISTS "${NLOHMANN_JSON_DIR}/nlohmann/json.hpp")
    message(FATAL_ERROR "nlohmann/json header not found at ${NLOHMANN_JSON_DIR}/nlohmann/json.hpp")
endif()

function(ts3vo_configure_warnings target_name)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 /utf-8 /permissive- /Zc:__cplusplus /EHsc)
        target_compile_definitions(${target_name} PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
            UNICODE
            _UNICODE
            _CRT_SECURE_NO_WARNINGS
            TS3VO_VERSION_STRING="${PROJECT_VERSION}"
            TS3VO_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
            TS3VO_VERSION_MINOR=${PROJECT_VERSION_MINOR}
            TS3VO_VERSION_PATCH=${PROJECT_VERSION_PATCH}
        )
    endif()
endfunction()

# Shared pure logic library (also linked directly by unit tests)
add_library(ts3vo_logic STATIC
    src/common/Utf8.cpp
    src/common/Logger.cpp
    src/common/Win32Helpers.cpp
    src/settings/Settings.cpp
    src/settings/SettingsStore.cpp
    src/core/UserState.cpp
    src/core/ConnectionStateManager.cpp
    src/core/ChannelMemberManager.cpp
    src/core/StateStore.cpp
    src/game_detection/GameDetectionPolicy.cpp
    src/game_detection/ProcessMonitor.cpp
    src/overlay/OverlayLayout.cpp
)
target_include_directories(ts3vo_logic PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${NLOHMANN_JSON_DIR}"
)
target_link_libraries(ts3vo_logic PUBLIC
    user32
    gdi32
    shell32
    shlwapi
    advapi32
)
ts3vo_configure_warnings(ts3vo_logic)

# Single native TeamSpeak 3 plugin DLL (no companion process)
add_library(ts3_voice_overlay SHARED
    src/plugin/PluginExports.cpp
    src/plugin/PluginLifecycle.cpp
    src/teamspeak/TeamSpeakApiAdapter.cpp
    src/teamspeak/ConnectionEvents.cpp
    src/teamspeak/ClientEvents.cpp
    src/teamspeak/TalkEvents.cpp
    src/teamspeak/AvatarProvider.cpp
    src/overlay/OverlayRenderer.cpp
    src/overlay/OverlayInput.cpp
    src/overlay/OverlayWindow.cpp
    src/overlay/SettingsWindow.cpp
    src/overlay/OverlayThread.cpp
    resources/ts3_voice_overlay.rc
)
target_include_directories(ts3_voice_overlay PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${TS3_SDK_DIR}/include"
    "${TS3_SDK_DIR}/src"
    "${NLOHMANN_JSON_DIR}"
)
target_link_libraries(ts3_voice_overlay PRIVATE
    ts3vo_logic
    d2d1
    dwrite
    windowscodecs
    ole32
    comctl32
    comdlg32
    dwmapi
    user32
    gdi32
    shell32
    advapi32
)
ts3vo_configure_warnings(ts3_voice_overlay)

set_target_properties(ts3_voice_overlay PROPERTIES
    OUTPUT_NAME "ts3_voice_overlay"
    PREFIX ""
)

if(TS3VO_BUILD_TESTS)
    enable_testing()

    add_executable(ts3vo_state_tests tests/StateModelTests.cpp)
    target_link_libraries(ts3vo_state_tests PRIVATE ts3vo_logic)
    ts3vo_configure_warnings(ts3vo_state_tests)
    add_test(NAME StateModelTests COMMAND ts3vo_state_tests)

    add_executable(ts3vo_settings_tests tests/SettingsTests.cpp)
    target_link_libraries(ts3vo_settings_tests PRIVATE ts3vo_logic)
    ts3vo_configure_warnings(ts3vo_settings_tests)
    add_test(NAME SettingsTests COMMAND ts3vo_settings_tests)

    add_executable(ts3vo_game_detection_tests tests/GameDetectionTests.cpp)
    target_link_libraries(ts3vo_game_detection_tests PRIVATE ts3vo_logic)
    ts3vo_configure_warnings(ts3vo_game_detection_tests)
    add_test(NAME GameDetectionTests COMMAND ts3vo_game_detection_tests)

    add_executable(ts3vo_teamspeak_events_tests
        tests/TeamSpeakEventsTests.cpp
        src/teamspeak/TeamSpeakApiAdapter.cpp
        src/teamspeak/ConnectionEvents.cpp
        src/teamspeak/ClientEvents.cpp
        src/teamspeak/TalkEvents.cpp
        src/teamspeak/AvatarProvider.cpp
    )
    target_include_directories(ts3vo_teamspeak_events_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${TS3_SDK_DIR}/include"
        "${TS3_SDK_DIR}/src"
        "${NLOHMANN_JSON_DIR}"
    )
    target_link_libraries(ts3vo_teamspeak_events_tests PRIVATE ts3vo_logic)
    ts3vo_configure_warnings(ts3vo_teamspeak_events_tests)
    add_test(NAME TeamSpeakEventsTests COMMAND ts3vo_teamspeak_events_tests)

    add_executable(ts3vo_overlay_ui_tests
        tests/OverlayUiAndRenderTests.cpp
        src/overlay/OverlayRenderer.cpp
        src/overlay/OverlayInput.cpp
        src/overlay/OverlayWindow.cpp
        src/overlay/SettingsWindow.cpp
    )
    target_include_directories(ts3vo_overlay_ui_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${NLOHMANN_JSON_DIR}"
    )
    target_link_libraries(ts3vo_overlay_ui_tests PRIVATE
        ts3vo_logic
        d2d1
        dwrite
        windowscodecs
        ole32
        comctl32
        comdlg32
        dwmapi
        user32
        gdi32
        shell32
        advapi32
    )
    ts3vo_configure_warnings(ts3vo_overlay_ui_tests)
    add_test(NAME OverlayUiAndRenderTests COMMAND ts3vo_overlay_ui_tests)
endif()
