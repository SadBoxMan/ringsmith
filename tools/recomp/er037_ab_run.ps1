# ER-037 A/B run (ER-036 follow-up 2): the diagnostic exe from er037_ab_setup.ps1 / er037_ab_build.bat with one of
# ER-036's two FPU fixes undone at run time. Same handling as C:\rs\recomp\scripts\er036_run.ps1: console hidden
# (output redirected), muted unless -Sound, window forced onto the secondary monitor (x >= 1920), no error dialogs,
# a screenshot of the game window every -Step s (PrintWindow), killed by PID after -Seconds unless closed first.
#   er037_ab_run.ps1 -Tag ab1 -Ab none|sqrt_old|cvt_old|both_old [-Seconds 300] [-Pad] [-Mc1 <card>] [-Sound]
param([string]$Tag = "ab1", [ValidateSet("none", "sqrt_old", "cvt_old", "both_old")][string]$Ab = "none",
      [int]$Seconds = 300, [int]$Step = 5, [switch]$Pad, [switch]$Sound, [string]$Mc0 = "", [string]$Mc1 = "",
      [string]$Exe = "C:\rs\recomp\work_er037\ab_tree\out\game\ps2xRuntime\ps2EntryRunner.exe",
      [string]$Boot = "C:\rs\recomp\boot", [string]$Out = "C:\rs\recomp\work_er037\runs")
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class AW {
  [DllImport("kernel32.dll")] public static extern uint SetErrorMode(uint m);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int cx, int cy, uint f);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint f);
  public struct RECT { public int L, T, R, B; }
}
"@
[AW]::SetProcessDPIAware() | Out-Null
[AW]::SetErrorMode(0x0001 -bor 0x0002 -bor 0x8000) | Out-Null
New-Item -ItemType Directory -Force $Out | Out-Null
if ($Pad) { Remove-Item Env:PS2X_NO_PAD_INPUT -ErrorAction SilentlyContinue } else { $env:PS2X_NO_PAD_INPUT = "1" }
if ($Sound) { $env:PS2X_AUDIO = "1" } else { Remove-Item Env:PS2X_AUDIO -ErrorAction SilentlyContinue }
if ($Mc0) { $env:PS2X_MC0_IMPORT = $Mc0 } else { Remove-Item Env:PS2X_MC0_IMPORT -ErrorAction SilentlyContinue }
if ($Mc1) { $env:PS2X_MC1_IMPORT = $Mc1 } else { Remove-Item Env:PS2X_MC1_IMPORT -ErrorAction SilentlyContinue }
Remove-Item Env:PS2X_AB_SQRT_OLD, Env:PS2X_AB_CVT_OLD -ErrorAction SilentlyContinue
if ($Ab -eq "sqrt_old" -or $Ab -eq "both_old") { $env:PS2X_AB_SQRT_OLD = "1" }
if ($Ab -eq "cvt_old" -or $Ab -eq "both_old") { $env:PS2X_AB_CVT_OLD = "1" }
$log = Join-Path $Out "${Tag}_script.txt"
"ER-037 A/B run $Tag ab=$Ab start=$(Get-Date -Format 'ddd dd MMM yyyy HH:mm:ss') pad=$Pad sound=$Sound mc1=$Mc1" | Set-Content $log -Encoding utf8
$p = Start-Process -FilePath $Exe -ArgumentList "`"$Boot\SLUS_200.15`"" -WorkingDirectory $Boot -WindowStyle Hidden `
  -RedirectStandardOutput (Join-Path $Out "${Tag}_stdout.txt") -RedirectStandardError (Join-Path $Out "${Tag}_stderr.txt") -PassThru
"PID=$($p.Id) start=$(Get-Date -Format HH:mm:ss)" | Tee-Object -FilePath $log -Append
$moved = $false
for ($i = 1; $i -le [int]($Seconds / $Step); $i++) {
  Start-Sleep -Seconds $Step
  if ($p.HasExited) { "exited at $($i*$Step) s" | Tee-Object -FilePath $log -Append; break }
  $p.Refresh(); $h = $p.MainWindowHandle; $r = New-Object AW+RECT
  if ($h -and $h -ne [IntPtr]::Zero -and [AW]::GetWindowRect($h, [ref]$r)) {
    if ($r.L -lt 1920 -and -not $moved) {
      [AW]::SetWindowPos($h, [IntPtr]::Zero, 2020, 100, 0, 0, 0x0001 -bor 0x0004 -bor 0x0010) | Out-Null
      "window at $($r.L),$($r.T): moved to 2020,100" | Tee-Object -FilePath $log -Append; $moved = $true
      [AW]::GetWindowRect($h, [ref]$r) | Out-Null
    }
    $w = $r.R - $r.L; $hh = $r.B - $r.T
    if ($w -gt 0 -and $hh -gt 0) {
      $bmp = New-Object System.Drawing.Bitmap $w, $hh
      $g = [System.Drawing.Graphics]::FromImage($bmp); $hdc = $g.GetHdc(); [AW]::PrintWindow($h, $hdc, 2) | Out-Null; $g.ReleaseHdc($hdc)
      $f = Join-Path $Out ("{0}_{1:D3}s.png" -f $Tag, ($i * $Step)); $bmp.Save($f); $g.Dispose(); $bmp.Dispose()
    }
  }
}
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force; "killed PID $($p.Id) at $(Get-Date -Format HH:mm:ss)" | Tee-Object -FilePath $log -Append }
else { "ended at $(Get-Date -Format HH:mm:ss)" | Tee-Object -FilePath $log -Append }
