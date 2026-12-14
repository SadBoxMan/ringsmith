@echo off
rem ER-428: builds and runs the tests of the picture options with a tree's own source and its raylib.
rem %1 = the tree (default: tree 1), %2 = nothing (numbers only), --gpu, --cost or --vsync (the graphics card, a hidden window: take the slot first).
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
set T=%~1
if "%T%"=="" set T=C:\rs\recomp\game_build
set L=%T%\ps2xRuntime\src\lib
set RAY=C:\rs\recomp\PS2Recomp\out\rel\_deps\raylib-src\src
set OUT=C:\rs\recomp\work_er428\tests\bin
if not exist %OUT% mkdir %OUT%
cd /d %OUT% || exit /b 5
cl /nologo /EHsc /O2 /std:c++20 /MD /W4 /WX /wd4996 /utf-8 /D_CRT_SECURE_NO_WARNINGS /I %L% /external:I %RAY% /external:W0 "%~dp0er345_picture_tests.cpp" %L%\er345_picture.cpp %L%\er345_settings.cpp %L%\ringsmith\ini.cpp %L%\ringsmith\setting_values.cpp /Fe:er345_picture_tests.exe /link %T%\out\game\_deps\raylib-build\raylib\raylib.lib opengl32.lib winmm.lib gdi32.lib user32.lib shell32.lib || exit /b 2
.\er345_picture_tests.exe %2 %3 %4 %5 %6 || exit /b 3
echo TESTS_OK
