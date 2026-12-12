@echo off
rem ER-424: builds the launcher (tools\launcher) into C:\rs\recomp\launcher_build and runs its offline tests.
rem It reads nothing from the game's build trees and starts no GPU work. Run it from PowerShell.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
set CM=C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\IDE\CommonExtensions\Microsoft\CMake
set PATH=%CM%\CMake\bin;%CM%\Ninja;%PATH%
set OUT=C:\rs\recomp\launcher_build
cmake -S "%~dp0." -B %OUT% -G Ninja -DCMAKE_BUILD_TYPE=Release || exit /b 2
cmake --build %OUT% -j 4 || exit /b 3
%OUT%\launcher_tests.exe %* || exit /b 4
echo BUILD_OK
