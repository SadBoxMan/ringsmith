@echo off
rem ER-258: build the VU1 test runner er139_vu1_tests (needs patch er139_vu1_recomp_rt), 4 jobs.
rem Runs the differential tests of the shared exact helpers, the recompiler runtime tests and upstream's VU1 tests.
rem No arguments: the game's own configure (out\game, as build_game.bat), so it links the very ps2_runtime objects the game uses.
rem Arguments LTCG AVX2 (each ON or OFF, e.g. "build_vu1_tests.bat ON OFF"): a separate tree out\vu1_ltcg<ON|OFF>_avx2<ON|OFF>
rem with PS2X_RUNTIME_LTCG / PS2X_RUNTIME_AVX2 (ER-145) set, so the game's tree and its CMake cache stay as they are.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set CM=C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake
set PATH=%CM%\CMake\bin;%CM%\Ninja;%PATH%
set D=C:/rs/recomp/PS2Recomp/out/rel/_deps
set B=out\game
set X=
if "%~1"=="" goto configure
if "%~2"=="" (echo usage: build_vu1_tests.bat [LTCG AVX2], each ON or OFF & exit /b 4)
set B=out\vu1_ltcg%~1_avx2%~2
set X=-DPS2X_RUNTIME_LTCG=%~1 -DPS2X_RUNTIME_AVX2=%~2
:configure
cd /d C:\rs\recomp\game_build
cmake -S . -B %B% -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DPS2X_BUILD_STUDIO=OFF -DPS2X_BUILD_TEST=OFF -DPS2X_BUILD_ANALYZER=OFF -DPS2X_BUILD_RECOMP=OFF -DPS2X_ENABLE_AGRESSIVE_LOGS=OFF -DPS2X_RUNTIME_OB2=ON %X% -DFETCHCONTENT_SOURCE_DIR_RAYLIB=%D%/raylib-src -DFETCHCONTENT_SOURCE_DIR_IMGUI=%D%/imgui-src -DFETCHCONTENT_SOURCE_DIR_RLIMGUI=%D%/rlimgui-src || exit /b 2
cmake --build %B% -j 4 --target er139_vu1_tests -- -k 0 || exit /b 3
echo BUILD_OK %B%\ps2xRuntime\er139_vu1_tests.exe
