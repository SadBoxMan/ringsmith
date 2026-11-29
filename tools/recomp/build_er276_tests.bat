@echo off
rem ER-276: build the soft-float tests (er276_softfloat_tests.exe) into C:\rs\recomp\work_er276\bin, with the runtime's
rem compiler and float flags (MSVC x64, /O2, /fp:precise default, SSE2 baseline). The header comes from game_build.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist C:\rs\recomp\work_er276\bin mkdir C:\rs\recomp\work_er276\bin
cd /d C:\rs\recomp\work_er276\bin
cl /nologo /EHsc /O2 /std:c++20 /MD /W3 /I C:\rs\recomp\game_build\ps2xRuntime\src\lib\gs\gpu "%~dp0er276_softfloat_tests.cpp" /Fe:er276_softfloat_tests.exe || exit /b 2
echo BUILD_OK C:\rs\recomp\work_er276\bin\er276_softfloat_tests.exe
