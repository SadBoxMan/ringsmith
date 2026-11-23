@echo off
rem ER-037: build the recomp runner (ps2EntryRunner with runner_main.cpp) in the harness's own tree, 4 jobs.
rem Same options as tools/recomp/build_game.bat (RelWithDebInfo, /Ob2 runtime, no aggressive logs).
rem   build_runner.bat [TREE]     default TREE = C:\rs\recomp\optest\tree
setlocal
set TREE=%~1
if "%TREE%"=="" set TREE=C:\rs\recomp\optest\tree
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set CM=C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake
set PATH=%CM%\CMake\bin;%CM%\Ninja;%PATH%
set D=C:/rs/recomp/PS2Recomp/out/rel/_deps
cd /d %TREE%
cmake -S . -B out\runner -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DPS2X_BUILD_STUDIO=OFF -DPS2X_BUILD_TEST=OFF -DPS2X_BUILD_ANALYZER=OFF -DPS2X_BUILD_RECOMP=OFF -DPS2X_ENABLE_AGRESSIVE_LOGS=OFF -DPS2X_RUNTIME_OB2=ON -DFETCHCONTENT_SOURCE_DIR_RAYLIB=%D%/raylib-src -DFETCHCONTENT_SOURCE_DIR_IMGUI=%D%/imgui-src -DFETCHCONTENT_SOURCE_DIR_RLIMGUI=%D%/rlimgui-src || exit /b 2
cmake --build out\runner -j 4 --target ps2EntryRunner -- -k 0 || exit /b 3
echo RUNNER_BUILD_OK %TREE%\out\runner\ps2xRuntime\ps2EntryRunner.exe
