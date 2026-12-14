# Ringsmith launcher (ER-424). Its own build, apart from the game's: no generated code, no game data.
# Build: tools/launcher/build_launcher.bat (output C:\rs\recomp\launcher_build).
cmake_minimum_required(VERSION 3.20)
project(RingsmithLauncher LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# one exe each, no Visual C++ DLLs to install
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# raylib (zlib licence), Dear ImGui (MIT) and rlImGui (zlib): the versions the game uses, from its sources on disk
set(DEPS "C:/rs/recomp/PS2Recomp/out/rel/_deps" CACHE PATH "folder with raylib-src, imgui-src and rlimgui-src (read only)")
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(${DEPS}/raylib-src raylib EXCLUDE_FROM_ALL)
add_library(imgui STATIC EXCLUDE_FROM_ALL ${DEPS}/imgui-src/imgui.cpp ${DEPS}/imgui-src/imgui_draw.cpp
    ${DEPS}/imgui-src/imgui_tables.cpp ${DEPS}/imgui-src/imgui_widgets.cpp ${DEPS}/rlimgui-src/rlImGui.cpp)
target_include_directories(imgui SYSTEM PUBLIC ${DEPS}/imgui-src ${DEPS}/rlimgui-src)
target_compile_definitions(imgui PUBLIC NO_FONT_AWESOME IMGUI_DISABLE_DEMO_WINDOWS IMGUI_DISABLE_DEBUG_TOOLS)
target_link_libraries(imgui PUBLIC raylib)

add_compile_options(/W4 /WX /utf-8 /permissive- /MP4)
add_compile_definitions(UNICODE _UNICODE)

add_library(ringsmith_core STATIC src/core/ini.cpp src/core/setting_values.cpp src/core/settings.cpp src/core/gamefiles.cpp src/core/run.cpp
    src/core/theme.cpp src/core/view.cpp src/core/extract.cpp)

add_executable(ringsmith_watch WIN32 src/watch/main.cpp)
target_link_libraries(ringsmith_watch PRIVATE ringsmith_core shell32 user32)

add_executable(ringsmith_launcher WIN32 src/ui/main.cpp src/ui/platform_win.cpp)
target_link_libraries(ringsmith_launcher PRIVATE ringsmith_core imgui) # Windows' own libraries come last by themselves: user32 and raylib share two names
target_link_options(ringsmith_launcher PRIVATE /ENTRY:wmainCRTStartup)
# beside the program: the theme folder, and the licences that must go with it
set(BESIDE $<TARGET_FILE_DIR:ringsmith_launcher>)
add_custom_command(TARGET ringsmith_launcher POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_CURRENT_SOURCE_DIR}/theme ${BESIDE}/theme
    COMMAND ${CMAKE_COMMAND} -E make_directory ${BESIDE}/licences
    COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/../../LICENSE ${BESIDE}/licences/Ringsmith.txt
    COMMAND ${CMAKE_COMMAND} -E copy ${DEPS}/raylib-src/LICENSE ${BESIDE}/licences/raylib.txt
    COMMAND ${CMAKE_COMMAND} -E copy ${DEPS}/imgui-src/LICENSE.txt ${BESIDE}/licences/Dear_ImGui.txt
    COMMAND ${CMAKE_COMMAND} -E copy ${DEPS}/rlimgui-src/LICENSE ${BESIDE}/licences/rlImGui.txt)

add_executable(fake_game tests/fake_game.cpp) # the stand-in for the game in the tests
add_executable(launcher_tests tests/tests.cpp)
target_link_libraries(launcher_tests PRIVATE ringsmith_core)
target_compile_definitions(fake_game PRIVATE _CRT_SECURE_NO_WARNINGS)
add_dependencies(launcher_tests fake_game ringsmith_watch ringsmith_launcher)
