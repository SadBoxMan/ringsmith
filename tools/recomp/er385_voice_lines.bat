@echo off
rem ER-385: builds er385_voice_lines.exe into %1 (a build folder of ps2xIOP with -DPS2X_IOP_BUILD_TESTS=ON, RelWithDebInfo) against the tree %2.
rem   er385_voice_lines.bat C:\rs\recomp\work_er385\iop_tests C:\rs\recomp\game_build2
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
cd /d %1 || exit /b 1
cl /nologo /std:c++20 /O2 /EHsc /MD /D_CRT_SECURE_NO_WARNINGS /I %2\ps2xIOP\include "%~dp0er385_voice_lines.cpp" /Fe:er385_voice_lines.exe /Fo:er385_voice_lines.obj /link ps2_iop.lib || exit /b 2
echo TOOL_OK
