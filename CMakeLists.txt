cmake_minimum_required(VERSION 3.25)

file(STRINGS VERSION WINDOW_PILOT_VERSION LIMIT_COUNT 1)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS VERSION)
project(window-pilot VERSION ${WINDOW_PILOT_VERSION} LANGUAGES CXX RC)

if(NOT MSVC)
    message(FATAL_ERROR "Window Pilot needs the Microsoft C++ compiler. build.bat sets it up.")
endif()

if(NOT MSVC_CXX_ARCHITECTURE_ID STREQUAL "x64")
    message(FATAL_ERROR "Window Pilot is built for x64, but this compiler targets ${MSVC_CXX_ARCHITECTURE_ID}. Use build.bat or an x64 developer prompt.")
endif()

# A static runtime keeps the program a single file that runs without an installer.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

configure_file(cmake/version.rc.in version.rc @ONLY)

add_executable(window-pilot
    src/main.cpp
    src/capture/capture.cpp
    src/capture/image.cpp
    src/capture/overlay.cpp
    src/cli/command_table.cpp
    src/cli/options.cpp
    src/commands/capture_commands.cpp
    src/commands/element_commands.cpp
    src/commands/input_commands.cpp
    src/commands/system_commands.cpp
    src/commands/test_window.cpp
    src/commands/unattended_commands.cpp
    src/commands/window_commands.cpp
    src/core/files.cpp
    src/core/json.cpp
    src/core/output.cpp
    src/core/process.cpp
    src/core/text.cpp
    src/input/keys.cpp
    src/input/post_input.cpp
    src/input/real_input.cpp
    src/input/target_point.cpp
    src/input/virtual_cursor.cpp
    src/uia/uia.cpp
    src/windows/foreground.cpp
    src/windows/responsiveness.cpp
    src/windows/selector.cpp
    src/windows/window_info.cpp
    ${CMAKE_CURRENT_BINARY_DIR}/version.rc)

target_include_directories(window-pilot PRIVATE src)
target_compile_features(window-pilot PRIVATE cxx_std_20)
target_compile_definitions(window-pilot PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
    WINDOW_PILOT_VERSION="${WINDOW_PILOT_VERSION}")
target_compile_options(window-pilot PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4 /permissive- /utf-8>)
target_link_libraries(window-pilot PRIVATE
    advapi32 dwmapi gdi32 ole32 oleaut32 shell32 uiautomationcore user32 windowscodecs wtsapi32)
set_target_properties(window-pilot PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)
