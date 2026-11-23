@echo off
rem ER-037 A/B: build the diagnostic game exe in its own tree (er037_ab_setup.ps1 first), same options as build_game.bat, 4 jobs.
rem   er037_ab_build.bat [TREE]     default TREE = C:\rs\recomp\work_er037\ab_tree
setlocal
set TREE=%~1
if "%TREE%"=="" set TREE=C:\rs\recomp\work_er037\ab_tree
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set CM=C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake
set PATH=%CM%\CMake\bin;%CM%\Ninja;%PATH%
set D=C:/rs/recomp/PS2Recomp/out/rel/_deps
cd /d %TREE%
cmake -S . -B out\game -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DPS2X_BUILD_STUDIO=OFF -DPS2X_BUILD_TEST=OFF -DPS2X_BUILD_ANALYZER=OFF -DPS2X_BUILD_RECOMP=OFF -DPS2X_ENABLE_AGRESSIVE_LOGS=OFF -DPS2X_RUNTIME_OB2=ON -DFETCHCONTENT_SOURCE_DIR_RAYLIB=%D%/raylib-src -DFETCHCONTENT_SOURCE_DIR_IMGUI=%D%/imgui-src -DFETCHCONTENT_SOURCE_DIR_RLIMGUI=%D%/rlimgui-src || exit /b 2
cmake --build out\game -j 4 --target ps2EntryRunner -- -k 0 || exit /b 3
echo AB_BUILD_OK %TREE%\out\game\ps2xRuntime\ps2EntryRunner.exe
