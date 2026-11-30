@echo off
rem ER-277: configure game_build with the Hardware GS renderer (patch er277_gs_vulkan: Vulkan-Headers, volk and glslang
rem through FetchContent, pinned to vulkan-sdk-1.4.341.0) and build the given targets (default: the replay tool and the
rem fuzzer), 4 jobs. Same configure as build_game.bat. The three new sources are taken from C:\rs\recomp\work_er277\deps
rem when that folder holds them (clones of the pinned commits), else FetchContent clones them itself.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set CM=C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake
set PATH=%CM%\CMake\bin;%CM%\Ninja;%PATH%
set D=C:/rs/recomp/PS2Recomp/out/rel/_deps
set V=C:/rs/recomp/work_er277/deps
set VDEPS=
if exist "%V%/glslang-src/CMakeLists.txt" set VDEPS=-DFETCHCONTENT_SOURCE_DIR_GLSLANG=%V%/glslang-src -DFETCHCONTENT_SOURCE_DIR_VOLK=%V%/volk-src -DFETCHCONTENT_SOURCE_DIR_VULKAN_HEADERS=%V%/vulkan_headers-src
set TARGETS=%*
if "%TARGETS%"=="" set TARGETS=er142_gs_replay er276_gs_fuzz
cd /d C:\rs\recomp\game_build
cmake -S . -B out\game -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DPS2X_BUILD_STUDIO=OFF -DPS2X_BUILD_TEST=OFF -DPS2X_BUILD_ANALYZER=OFF -DPS2X_BUILD_RECOMP=OFF -DPS2X_ENABLE_AGRESSIVE_LOGS=OFF -DPS2X_RUNTIME_OB2=ON -DFETCHCONTENT_SOURCE_DIR_RAYLIB=%D%/raylib-src -DFETCHCONTENT_SOURCE_DIR_IMGUI=%D%/imgui-src -DFETCHCONTENT_SOURCE_DIR_RLIMGUI=%D%/rlimgui-src %VDEPS% || exit /b 2
cmake --build out\game -j 4 --target %TARGETS% -- -k 0 || exit /b 3
echo BUILD_OK %TARGETS%
