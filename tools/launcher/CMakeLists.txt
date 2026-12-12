# Ringsmith launcher (ER-424). Its own build, apart from the game's: no generated code, no game data.
# Build: tools/launcher/build_launcher.bat (output C:\rs\recomp\launcher_build).
cmake_minimum_required(VERSION 3.20)
project(RingsmithLauncher LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# one exe each, no Visual C++ DLLs to install
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/W4 /WX /utf-8 /permissive- /MP4)
add_compile_definitions(UNICODE _UNICODE)

add_library(ringsmith_core STATIC src/core/ini.cpp src/core/settings.cpp src/core/gamefiles.cpp src/core/run.cpp)

add_executable(ringsmith_watch WIN32 src/watch/main.cpp)
target_link_libraries(ringsmith_watch PRIVATE ringsmith_core shell32 user32)

add_executable(fake_game tests/fake_game.cpp) # the stand-in for the game in the tests
add_executable(launcher_tests tests/tests.cpp)
target_link_libraries(launcher_tests PRIVATE ringsmith_core)
target_compile_definitions(fake_game PRIVATE _CRT_SECURE_NO_WARNINGS)
add_dependencies(launcher_tests fake_game ringsmith_watch)
