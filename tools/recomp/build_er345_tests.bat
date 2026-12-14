@echo off
rem ER-427: builds and runs the offline tests of the settings reader and the window's placing with a tree's own sources.
rem %1 = the tree's ps2xRuntime folder (default: tree 1's). Also checks that the game's parser is the launcher's, byte for byte.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
set S=%~1
if "%S%"=="" set S=C:\rs\recomp\game_build\ps2xRuntime
set L=%S%\src\lib
set CORE=%~dp0..\launcher\src\core
for %%f in (ini.h ini.cpp setting_values.h setting_values.cpp) do (
    fc /b "%CORE%\%%f" "%L%\ringsmith\%%f" >nul || (echo DIFFERENT FROM THE LAUNCHER: %%f & exit /b 6)
)
set OUT=C:\rs\recomp\work_er427\tests\bin
if not exist %OUT% mkdir %OUT%
cd /d %OUT% || exit /b 5
cl /nologo /EHsc /O2 /std:c++20 /MD /W4 /WX /utf-8 /D_CRT_SECURE_NO_WARNINGS /I %L% "%~dp0er345_tests.cpp" %L%\er345_settings.cpp %L%\ringsmith\ini.cpp %L%\ringsmith\setting_values.cpp /Fe:er345_tests.exe || exit /b 2
.\er345_tests.exe || exit /b 3
echo TESTS_OK
