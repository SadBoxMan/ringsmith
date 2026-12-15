# ER-347 (Fri 4 Dec 2026): the general live-run script, with the measured frame counter on by default.
# A copy of er324_run.ps1 (C:\rs\recomp\scripts; itself from er323 / er315 / er280 / er276_run.ps1) with the work
# folder as a parameter and PS2X_FPS_LOG=1 (patch 38) set unless -NoFps: the game prints one "[fps]" line a second
# to its stderr log (frames = game frames, DISPFB1 changes at guest VBlanks; vb = guest VBlanks; latch / pres = the
# presenter's new-frame latches and window iterations; game_ms / gs_ms = game / GS thread CPU ms in that second).
# The window's title bar shows "Eternal Ring | <renderer> | N FPS (VBlank M)" once a second unless -NoTitle
# (PS2X_FPS_TITLE=0; patch 38's default is on). After the run the [fps] lines are kept in <log dir>\<tag>_fps.txt and printed with a summary (tools/recomp/fps_summary.py).
# ER-358 (Sun 6 Dec 2026): with no -Renderer the game runs its default, Hardware, and with no -Arith Hardware's
# default arithmetic, hf (patch 40); -Renderer software runs Software, -Arith sf the soft-float tile raster.
# Switches as er324_run.ps1: -Renderer <software|hardware> (PS2X_GS_RENDERER), -Arith <hf|sf>, -Clut, -Submit, -Upload,
# -HfRaster, -CmdProfEvery, -ForceLost, -HostTime, -Stats (ER-272's counters, only in a counters build), -GsThread,
# -Mc0 / -Mc1 <card> (PS2X_MC*_IMPORT), -Pad keeps host pad input on, -Sound (PS2X_AUDIO=1), -Capture <folder> (F9).
# Muted, window forced onto the secondary monitor (x >= 1920), console hidden, no error dialogs, a screenshot of the
# game window every -Step s (PrintWindow, into <Work>\shots), killed by PID after -Seconds.
# Run it from PowerShell, never through Git Bash cmd.exe /c.
# ER-418 (Fri 11 Dec 2026): -Boot <folder> (default C:\rs\recomp\boot); the second build tree runs with
# -Exe C:\rs\recomp\game_build2\out\game\ps2xRuntime\ps2EntryRunner.exe -Boot C:\rs\recomp\boot2 (README.md, "Two build trees").
param([string]$Work = "C:\rs\recomp\work_er347", [string]$Tag = "r1", [int]$Seconds = 600, [int]$Step = 5,
      [string]$Exe = "C:\rs\recomp\game_build\out\game\ps2xRuntime\ps2EntryRunner.exe", [string]$Boot = "C:\rs\recomp\boot", [switch]$NoFps, [switch]$NoTitle,
      [switch]$Pad, [switch]$Sound, [string]$Capture = "", [string]$GsThread = "", [string]$Renderer = "",
      [string]$Arith = "", [string]$Clut = "", [string]$Submit = "", [int]$ForceLost = 0, [switch]$HostTime, [switch]$Stats,
      [int]$Frames = 1, [string]$Mc0 = "", [string]$Mc1 = "", [double]$CmdProfEvery = 0, [string]$Upload = "", [string]$HfRaster = "",
      [string]$Python = "C:\Users\lukea\Claude\Projects\Project Ringsmith\Decomp\.venv\Scripts\python.exe")
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class W {
  [DllImport("kernel32.dll")] public static extern uint SetErrorMode(uint m);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int cx, int cy, uint f);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint f);
  public struct RECT { public int L, T, R, B; }
}
"@
[W]::SetProcessDPIAware() | Out-Null
[W]::SetErrorMode(0x0001 -bor 0x0002 -bor 0x8000) | Out-Null
$logDir = Join-Path $Work "logs\live"
$shotDir = Join-Path $Work "shots"
New-Item -ItemType Directory -Force $logDir, $shotDir | Out-Null
if ($NoFps) { Remove-Item Env:PS2X_FPS_LOG -ErrorAction SilentlyContinue } else { $env:PS2X_FPS_LOG = "1" }
if ($NoTitle) { $env:PS2X_FPS_TITLE = "0" } else { Remove-Item Env:PS2X_FPS_TITLE -ErrorAction SilentlyContinue }
if ($Pad) { Remove-Item Env:PS2X_NO_PAD_INPUT -ErrorAction SilentlyContinue } else { $env:PS2X_NO_PAD_INPUT = "1" }
if ($Sound) { $env:PS2X_AUDIO = "1" } else { Remove-Item Env:PS2X_AUDIO -ErrorAction SilentlyContinue }
if ($Capture) { $env:PS2X_GS_CAPTURE = $Capture; $env:PS2X_GS_CAPTURE_FRAMES = "$Frames" } else { Remove-Item Env:PS2X_GS_CAPTURE -ErrorAction SilentlyContinue }
if ($GsThread) { $env:PS2X_GS_THREAD = $GsThread } else { Remove-Item Env:PS2X_GS_THREAD -ErrorAction SilentlyContinue }
if ($Renderer) { $env:PS2X_GS_RENDERER = $Renderer } else { Remove-Item Env:PS2X_GS_RENDERER -ErrorAction SilentlyContinue }
if ($Arith) { $env:PS2X_GS_HW_ARITH = $Arith } else { Remove-Item Env:PS2X_GS_HW_ARITH -ErrorAction SilentlyContinue }
if ($Clut) { $env:PS2X_GS_HW_CLUT = $Clut } else { Remove-Item Env:PS2X_GS_HW_CLUT -ErrorAction SilentlyContinue }
if ($Submit) { $env:PS2X_GS_HW_SUBMIT = $Submit } else { Remove-Item Env:PS2X_GS_HW_SUBMIT -ErrorAction SilentlyContinue }
if ($ForceLost -gt 0) { $env:PS2X_GS_HW_FORCE_LOST = "$ForceLost" } else { Remove-Item Env:PS2X_GS_HW_FORCE_LOST -ErrorAction SilentlyContinue }
if ($HostTime) { $env:PS2X_GS_HW_HOSTTIME = "1" } else { Remove-Item Env:PS2X_GS_HW_HOSTTIME -ErrorAction SilentlyContinue }
if ($Stats) { $env:PS2X_ER272_STATS = "1" } else { Remove-Item Env:PS2X_ER272_STATS -ErrorAction SilentlyContinue }
$env:PS2X_GS_HW_PIPECACHE = Join-Path $Work "pipecache.bin"
Remove-Item Env:PS2X_GS_HW_ZPAGES, Env:PS2X_GS_HW_RECSET, Env:PS2X_GS_HW_CMDPROF, Env:PS2X_GS_HW_BLOCKCAP -ErrorAction SilentlyContinue
Remove-Item Env:PS2X_GS_HW_CMDPROF_EVERY, Env:PS2X_GS_HW_UPLOAD, Env:PS2X_GS_HW_UPLOADLOG -ErrorAction SilentlyContinue
if ($CmdProfEvery -gt 0) { $env:PS2X_GS_HW_CMDPROF = "1"; $env:PS2X_GS_HW_CMDPROF_EVERY = "$CmdProfEvery" }
if ($Upload) { $env:PS2X_GS_HW_UPLOAD = $Upload }
Remove-Item Env:PS2X_GS_HW_HFRASTER, Env:PS2X_GS_HW_SPVDIR, Env:PS2X_GS_HW_SPVDIR_LATE -ErrorAction SilentlyContinue
if ($HfRaster) { $env:PS2X_GS_HW_HFRASTER = $HfRaster }
Remove-Item Env:PS2X_GS_HW_DRYRUN, Env:PS2X_GS_HW_TIMING, Env:PS2X_GS_HW_PASSLOG, Env:PS2X_GS_HW_FORCE_SELFTEST_FAIL, Env:PS2X_GS_HW_DRAW -ErrorAction SilentlyContinue
Remove-Item Env:PS2X_GS_RASTER, Env:PS2X_GS_PRESENT, Env:PS2X_VU1_RECOMP, Env:PS2X_VU1_CAPTURE, Env:PS2X_GS_CAPTURE_AT -ErrorAction SilentlyContinue
# ER-427: the place and size of always, and no settings file, whatever this shell has set
Remove-Item Env:PS2X_SETTINGS, Env:PS2X_WINDOW_MODE, Env:PS2X_WINDOW_SIZE, Env:PS2X_WINDOW_MONITOR -ErrorAction SilentlyContinue
# ER-428, ER-445: the picture of always
Remove-Item Env:PS2X_ASPECT, Env:PS2X_FILTER, Env:PS2X_VSYNC, Env:PS2X_WIDE, Env:PS2X_WIDE_TEST -ErrorAction SilentlyContinue
Remove-Item Env:PS2X_PICTURE_LOG, Env:PS2X_PICTURE_SHOT, Env:PS2X_PICTURE_KEYS -ErrorAction SilentlyContinue
if ($Mc0) { $env:PS2X_MC0_IMPORT = $Mc0 } else { Remove-Item Env:PS2X_MC0_IMPORT -ErrorAction SilentlyContinue }
if ($Mc1) { $env:PS2X_MC1_IMPORT = $Mc1 } else { Remove-Item Env:PS2X_MC1_IMPORT -ErrorAction SilentlyContinue }
$stderrLog = Join-Path $logDir "${Tag}_stderr.txt"
$p = Start-Process -FilePath $Exe -ArgumentList (Join-Path $Boot 'SLUS_200.15') -WorkingDirectory $Boot -WindowStyle Hidden `
  -RedirectStandardOutput (Join-Path $logDir "${Tag}_stdout.txt") -RedirectStandardError $stderrLog -PassThru
$t0 = Get-Date
"PID=$($p.Id) start=$($t0.ToString('HH:mm:ss')) fps_log=$(if ($NoFps) { 'off' } else { 'on' }) title=$(if ($NoTitle) { 'off' } else { 'on' })"
$moved = $false
for ($i = 1; $i -le [int]($Seconds / $Step); $i++) {
  Start-Sleep -Seconds $Step
  if ($p.HasExited) { "exited at $($i*$Step) s code=$($p.ExitCode) $(Get-Date -Format HH:mm:ss)"; break }
  $p.Refresh(); $h = $p.MainWindowHandle; $r = New-Object W+RECT
  if ($h -ne [IntPtr]::Zero -and [W]::GetWindowRect($h, [ref]$r)) {
    if ($r.L -lt 1920 -and -not $moved) {
      [W]::SetWindowPos($h, [IntPtr]::Zero, 2020, 100, 0, 0, 0x0001 -bor 0x0004 -bor 0x0010) | Out-Null
      "window at $($r.L),$($r.T): moved to 2020,100"; $moved = $true
      [W]::GetWindowRect($h, [ref]$r) | Out-Null
    }
    $w = $r.R - $r.L; $hh = $r.B - $r.T
    if ($w -gt 0 -and $hh -gt 0) {
      $bmp = New-Object System.Drawing.Bitmap $w, $hh
      $g = [System.Drawing.Graphics]::FromImage($bmp); $hdc = $g.GetHdc(); [W]::PrintWindow($h, $hdc, 2) | Out-Null; $g.ReleaseHdc($hdc)
      $f = Join-Path $shotDir ("{0}_{1:D3}s.png" -f $Tag, ($i * $Step)); $bmp.Save($f); $g.Dispose(); $bmp.Dispose()
    }
  }
}
if (-not $p.HasExited) {
  $p.Refresh(); "cpu=$([math]::Round($p.TotalProcessorTime.TotalSeconds,1))s ws=$([math]::Round($p.WorkingSet64/1MB))MB"
  Stop-Process -Id $p.Id -Force; "killed PID $($p.Id) at $(Get-Date -Format HH:mm:ss)"
}
if (-not $NoFps) {
  Start-Sleep -Milliseconds 500
  $fpsFile = Join-Path $logDir "${Tag}_fps.txt"
  Select-String -Path $stderrLog -Pattern '^\[fps\] ' | ForEach-Object { $_.Line } | Set-Content -Encoding ascii $fpsFile
  $summary = Join-Path $PSScriptRoot "fps_summary.py"
  if ((Test-Path $summary) -and (Test-Path $Python)) { & $Python -I $summary $fpsFile }
  else { "fps lines: $((Get-Content $fpsFile | Measure-Object -Line).Lines) in $fpsFile" }
}
