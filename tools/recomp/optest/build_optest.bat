@echo off
rem ER-037: generate, assemble and link the opcode kernel ELF with the project's ee-as / ee-ld (2.9-ee-991111 r4).
rem   build_optest.bat [OUTDIR]     default OUTDIR = C:\rs\recomp\optest\build
setlocal
set HERE=%~dp0
set OUT=%~1
if "%OUT%"=="" set OUT=C:\rs\recomp\optest\build
set T=C:\rs\toolchain\ee-binutils-2.9-991111-r4
set PY=%HERE%..\..\..\..\Decomp\.venv\Scripts\python.exe
if not exist "%PY%" set PY=python
if not exist "%OUT%" mkdir "%OUT%"
"%PY%" -I "%HERE%gen_optest.py" "%OUT%" "%~2" || exit /b 1
"%T%\ee-as.exe" -mabi=eabi -o "%OUT%\optest.o" "%OUT%\optest.s" || exit /b 2
"%T%\ee-ld.exe" -T "%OUT%\optest.ld" -Map "%OUT%\optest.map" -o "%OUT%\optest.elf" "%OUT%\optest.o" || exit /b 3
"%PY%" -I "%HERE%check_elf.py" "%OUT%\optest.elf" "%OUT%\layout.json" || exit /b 4
echo OPTEST_BUILD_OK %OUT%\optest.elf
