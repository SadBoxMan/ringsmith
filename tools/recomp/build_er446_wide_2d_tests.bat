@echo off
rem ER-446: builds and runs the offline tests of the 2D in the 16:9 view with a tree's own source and generated functions.
rem %1 = the tree (default: tree 1), %2 = the folder that holds er434_wide.h / .cpp (default: the tree's).
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
set T=%~1
if "%T%"=="" set T=C:\rs\recomp\game_build
set L=%T%\ps2xRuntime\src\lib
set N=%~2
if "%N%"=="" set N=%L%
set G=%T%\ps2xRuntime\src\runner
set OUT=C:\rs\recomp\work_er446\tests\bin
if not exist %OUT% mkdir %OUT%
cd /d %OUT% || exit /b 5
cl /nologo /EHsc /O2 /arch:AVX2 /std:c++20 /MD /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS /I %N% /I %L% /I %T%\ps2xRuntime\include /I %T%\ps2xIOP\include /I %L%\Kernel\Stubs /I %L%\Kernel /external:I C:\rs\recomp\PS2Recomp\out\rel\_deps\raylib-src\src /external:W0 "%~dp0er446_wide_2d_tests.cpp" %N%\er434_wide.cpp %G%\func_00178700_0x178700.cpp %G%\func_0017B000_0x17b000.cpp %G%\func_0017B380_0x17b380.cpp %G%\func_0017ADC0_0x17adc0.cpp %L%\Kernel\Stubs\VU.cpp /Fe:er446_wide_2d_tests.exe || exit /b 2
.\er446_wide_2d_tests.exe || exit /b 3
echo TESTS_OK
