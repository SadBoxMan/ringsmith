# ER-037: recompile the opcode kernel ELF with the patched generator and put the C++ into the harness's own
# PS2Recomp tree (never game_build). Then run build_runner.bat.
#   setup_runner.ps1 [-Elf C:\rs\recomp\optest\build\optest.elf] [-Tree C:\rs\recomp\optest\tree]
#                    [-Recomp C:\rs\recomp\game_build\out\recomp\ps2xRecomp\ps2_recomp.exe]
# The tree is a copy of game_build's sources (all local patches applied) without its out\ folder and without the
# game's generated files (robocopy /XD out ps2xRuntime\src\runner), made once by hand: see optest/README.md.
param(
  [string]$Elf = "C:\rs\recomp\optest\build\optest.elf",
  [string]$Tree = "C:\rs\recomp\optest\tree",
  [string]$Recomp = "C:\rs\recomp\game_build\out\recomp\ps2xRecomp\ps2_recomp.exe",
  [string]$Gen = "C:\rs\recomp\optest\gen"
)
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
New-Item -ItemType Directory -Force $Gen | Out-Null
$out = Join-Path $Gen "out"
if (Test-Path $out) { Remove-Item -Recurse -Force $out }
$toml = @"
# ER-037: PS2Recomp config for the opcode kernel ELF (our own code); function boundaries from the ELF's symbols.
[general]
input = "$($Elf -replace '\\','/')"
output = "$($out -replace '\\','/')/"
single_file_output = false
output_worker_threads = 4
patch_syscalls = false
patch_cop0 = true
patch_cache = true
stubs = []
"@
$cfg = Join-Path $Gen "optest.toml"
[IO.File]::WriteAllText($cfg, $toml.Replace("`r`n", "`n"))
& $Recomp $cfg *> (Join-Path $Gen "recomp_run.txt")
if ($LASTEXITCODE -ne 0) { throw "ps2_recomp failed ($LASTEXITCODE), see $Gen\recomp_run.txt" }
Select-String -Path (Join-Path $Gen "recomp_run.txt") -Pattern "Functions processed|Unhandled|decode failures" | ForEach-Object { $_.Line }
$runner = Join-Path $Tree "ps2xRuntime\src\runner"
$inc = Join-Path $Tree "ps2xRuntime\include"
if (Test-Path $runner) { Get-ChildItem $runner -File | Remove-Item -Force } else { New-Item -ItemType Directory $runner | Out-Null }
Get-ChildItem $out -Filter *.cpp | Copy-Item -Destination $runner
Copy-Item (Join-Path $out "ps2_recompiled_functions.h") $inc -Force
Copy-Item (Join-Path $out "ps2_recompiled_stubs.h") $inc -Force
Copy-Item (Join-Path $here "runner_main.cpp") (Join-Path $Tree "ps2xRuntime\src\main.cpp") -Force
"runner sources: $((Get-ChildItem $runner -File).Count) files in $runner; main.cpp = runner_main.cpp"
