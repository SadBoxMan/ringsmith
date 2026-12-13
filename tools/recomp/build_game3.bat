@echo off
rem ER-429: build_game2.bat for the third build tree C:\rs\recomp\game_build3 (same sources, patches and options as
rem game_build). It never touches game_build. A first configure of a fresh tree also needs the ER-277 sources (Vulkan
rem headers, volk, glslang) from C:\rs\recomp\work_er277\deps, which game_build has in its cache from build_er277.bat;
rem the targets default to the game (ps2EntryRunner); pass others as arguments (e.g. er142_gs_replay er276_gs_fuzz).
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set CM=C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake
set PATH=%CM%\CMake\bin;%CM%\Ninja;%PATH%
set D=C:/rs/recomp/PS2Recomp/out/rel/_deps
set V=C:/rs/recomp/work_er277/deps
set T=C:\rs\recomp\game_build3
set TARGETS=%*
if "%TARGETS%"=="" set TARGETS=ps2EntryRunner
rem the translated VU1 programs (game-derived C++, outside git), regenerated into this tree as build_game.bat does
set RS=%~dp0..\..\..
"%RS%\Decomp\.venv\Scripts\python.exe" -I "%~dp0vu1recomp" "%RS%\Decomp\disc\extract\SLUS_200.15" %T%\ps2xRuntime\src\runner_vu1 || exit /b 4
rem ER-435: the look limit option needs two loads of the generated func_00119FE0 changed (nothing without patch 57)
"%RS%\Decomp\.venv\Scripts\python.exe" -I "%~dp0er435_look_limit.py" %T% || exit /b 6
cd /d %T% || exit /b 5
cmake -S . -B out\game -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DPS2X_BUILD_STUDIO=OFF -DPS2X_BUILD_TEST=OFF -DPS2X_BUILD_ANALYZER=OFF -DPS2X_BUILD_RECOMP=OFF -DPS2X_ENABLE_AGRESSIVE_LOGS=OFF -DPS2X_RUNTIME_OB2=ON -DFETCHCONTENT_SOURCE_DIR_RAYLIB=%D%/raylib-src -DFETCHCONTENT_SOURCE_DIR_IMGUI=%D%/imgui-src -DFETCHCONTENT_SOURCE_DIR_RLIMGUI=%D%/rlimgui-src -DFETCHCONTENT_SOURCE_DIR_GLSLANG=%V%/glslang-src -DFETCHCONTENT_SOURCE_DIR_VOLK=%V%/volk-src -DFETCHCONTENT_SOURCE_DIR_VULKAN_HEADERS=%V%/vulkan_headers-src || exit /b 2
cmake --build out\game -j 4 --target %TARGETS% -- -k 0 || exit /b 3
echo BUILD_OK %TARGETS%
