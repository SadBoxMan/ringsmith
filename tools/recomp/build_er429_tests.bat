@echo off
rem ER-429: the offline tests (kbm_map + er_free_look), with the runtime's compiler. %1 = folder holding
rem include\runtime\*.h and src\lib\*.cpp (a tree's ps2xRuntime; default: tree 3's). The test exe takes a PS2X_KBM_RECORD file to replay.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set S=%~1
if "%S%"=="" set S=C:\rs\recomp\game_build3\ps2xRuntime
if not exist C:\rs\recomp\work_er429\bin mkdir C:\rs\recomp\work_er429\bin
cd /d C:\rs\recomp\work_er429\bin || exit /b 5
cl /nologo /EHsc /O2 /std:c++20 /MD /W4 /D_CRT_SECURE_NO_WARNINGS /I %S%\include "%~dp0er429_kbm_tests.cpp" %S%\src\lib\kbm_map.cpp %S%\src\lib\er_free_look.cpp /Fe:er429_kbm_tests.exe || exit /b 2
cl /nologo /EHsc /O2 /std:c++20 /MD /W4 /c /D_CRT_SECURE_NO_WARNINGS /I %S%\include %S%\src\lib\ps2_host_kbm.cpp || exit /b 3
echo BUILD_OK
