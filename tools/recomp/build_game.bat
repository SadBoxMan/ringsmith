@echo off
rem ER-008: compile the recompiled game C++ into ps2EntryRunner (RelWithDebInfo, no LTCG), 4 jobs; ER-104: /Ob2 for the runtime library (PS2X_RUNTIME_OB2, patch er104_speed)
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set CM=C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake
set PATH=%CM%\CMake\bin;%CM%\Ninja;%PATH%
set D=C:/rs/recomp/PS2Recomp/out/rel/_deps
rem ER-259: regenerate the translated VU1 programs (game-derived C++, outside git) into ps2xRuntime\src\runner_vu1
rem from the ELF with tools\recomp\vu1recomp (the decomp's venv); they are used only with PS2X_VU1_RECOMP=1 / check.
set RS=%~dp0..\..\..
"%RS%\Decomp\.venv\Scripts\python.exe" -I "%~dp0vu1recomp" "%RS%\Decomp\disc\extract\SLUS_200.15" C:\rs\recomp\game_build\ps2xRuntime\src\runner_vu1 || exit /b 4
rem ER-435: the look limit option needs two loads of the generated func_00119FE0 changed (nothing without patch 57)
"%RS%\Decomp\.venv\Scripts\python.exe" -I "%~dp0er435_look_limit.py" C:\rs\recomp\game_build || exit /b 6
cd /d C:\rs\recomp\game_build
cmake -S . -B out\game -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DPS2X_BUILD_STUDIO=OFF -DPS2X_BUILD_TEST=OFF -DPS2X_BUILD_ANALYZER=OFF -DPS2X_BUILD_RECOMP=OFF -DPS2X_ENABLE_AGRESSIVE_LOGS=OFF -DPS2X_RUNTIME_OB2=ON -DFETCHCONTENT_SOURCE_DIR_RAYLIB=%D%/raylib-src -DFETCHCONTENT_SOURCE_DIR_IMGUI=%D%/imgui-src -DFETCHCONTENT_SOURCE_DIR_RLIMGUI=%D%/rlimgui-src || exit /b 2
cmake --build out\game -j 4 --target ps2EntryRunner -- -k 0 || exit /b 3
echo BUILD_OK
