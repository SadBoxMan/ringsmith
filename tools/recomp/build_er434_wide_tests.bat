@echo off
rem ER-445: builds and runs the offline tests of the 16:9 view with a tree's own source and generated functions.
rem %1 = the tree (default: tree 1), %2 = the folder that holds er434_wide.h / .cpp (default: the tree's).
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
set T=%~1
if "%T%"=="" set T=C:\rs\recomp\game_build
set L=%T%\ps2xRuntime\src\lib
set N=%~2
if "%N%"=="" set N=%L%
set G=%T%\ps2xRuntime\src\runner
set OUT=C:\rs\recomp\work_er445\tests\bin
if not exist %OUT% mkdir %OUT%
cd /d %OUT% || exit /b 5
cl /nologo /EHsc /O2 /arch:AVX2 /std:c++20 /MD /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS /I %N% /I %L% /I %T%\ps2xRuntime\include /I %T%\ps2xIOP\include /I %L%\Kernel\Stubs /I %L%\Kernel /external:I C:\rs\recomp\PS2Recomp\out\rel\_deps\raylib-src\src /external:W0 "%~dp0er434_wide_tests.cpp" %N%\er434_wide.cpp %G%\func_001D7B18_0x1d7b18.cpp %G%\func_001BF260_0x1bf260.cpp %G%\func_0012C098_0x12c098.cpp %G%\func_00111620_0x111620.cpp %G%\func_001C9B38_0x1c9b38.cpp %G%\func_001C9B88_0x1c9b88.cpp %L%\Kernel\Stubs\VU.cpp /Fe:er434_wide_tests.exe || exit /b 2
.\er434_wide_tests.exe || exit /b 3
echo TESTS_OK
