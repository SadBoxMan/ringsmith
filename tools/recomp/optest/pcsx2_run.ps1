# ER-037: one PCSX2 run of the opcode kernel ELF (docs/recomp_opcodes.md 4.2 A, 4.4 item 2). Ask LuciDin first.
# PCSX2.ini is backed up, PINE switched on and the volume set to 0 (Mode int: EE and VU0 recompilers off, i.e. the
# interpreters), then restored in all cases. The window goes to the secondary monitor (x >= 1920); killed by PID.
#   pcsx2_run.ps1 -Tag p1 -Mode rec|int [-Elf ...] [-Out C:\rs\recomp\optest\runs] [-Timeout 90]
param(
  [string]$Tag = "p1",
  [ValidateSet("rec", "int")][string]$Mode = "rec",
  [string]$Elf = "C:\rs\recomp\optest\build\optest.elf",
  [string]$Out = "C:\rs\recomp\optest\runs",
  [int]$Timeout = 90,
  [string]$Pcsx2Dir = "C:\Users\lukea\Games\Emulated\Playstation 2"
)
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class OW {
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int cx, int cy, uint f);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  public struct RECT { public int L, T, R, B; }
}
"@
[OW]::SetProcessDPIAware() | Out-Null
New-Item -ItemType Directory -Force $Out | Out-Null
$py = Join-Path $here "..\..\..\..\Decomp\.venv\Scripts\python.exe"
if (-not (Test-Path $py)) { $py = "python" }
$ini = Join-Path $Pcsx2Dir "inis\PCSX2.ini"
$bak = Join-Path $Out "PCSX2.ini.$Tag.bak"
Copy-Item $ini $bak -Force
$log = Join-Path $Out "pcsx2_$Tag.txt"
"ER-037 PCSX2 run $Tag mode=$Mode start=$(Get-Date -Format 'ddd dd MMM yyyy HH:mm:ss') elf=$Elf" | Set-Content $log -Encoding utf8
$p = $null
try {
  $t = [IO.File]::ReadAllText($ini)
  $t = $t -replace 'EnablePINE = false', 'EnablePINE = true' -replace '(?m)^FinalVolume = \d+', 'FinalVolume = 0'
  if ($Mode -eq "int") { $t = $t -replace '(?m)^EnableEE = true', 'EnableEE = false' -replace '(?m)^EnableVU0 = true', 'EnableVU0 = false' }
  [IO.File]::WriteAllText($ini, $t)
  # record the CPU settings this run used
  Select-String -Path $ini -Pattern '^(FPU\.|VU0\.|EnableEE|EnableVU0|EnableEECache|vu0|fpu|EnablePINE|FinalVolume|EnableFastBoot)' |
    ForEach-Object { "ini: $($_.Line)" } | Add-Content $log -Encoding utf8
  $p = Start-Process -FilePath (Join-Path $Pcsx2Dir "pcsx2-qt.exe") -ArgumentList @('-batch', '-fastboot', '--', "`"$Elf`"") `
    -WorkingDirectory $Pcsx2Dir -PassThru
  "PID=$($p.Id) start=$(Get-Date -Format HH:mm:ss)" | Tee-Object -FilePath $log -Append
  $dump = Join-Path $Out "pcsx2_$Tag.bin"
  $probe = Start-Process -FilePath $py -ArgumentList @('-I', "`"$(Join-Path $here 'pine_dump.py')`"", "`"$dump`"", $Timeout) `
    -PassThru -NoNewWindow -RedirectStandardOutput (Join-Path $Out "pine_$Tag.txt")
  $moved = $false
  while (-not $probe.HasExited) {
    Start-Sleep -Milliseconds 300
    if (-not $moved -and -not $p.HasExited) {
      $p.Refresh(); $h = $p.MainWindowHandle; $r = New-Object OW+RECT
      if ($h -and $h -ne [IntPtr]::Zero -and [OW]::GetWindowRect($h, [ref]$r)) {
        if ($r.L -lt 1920) { [OW]::SetWindowPos($h, [IntPtr]::Zero, 2020, 100, 0, 0, 0x0001 -bor 0x0004 -bor 0x0010) | Out-Null
          "window at $($r.L),$($r.T): moved to 2020,100" | Tee-Object -FilePath $log -Append }
        else { "window at $($r.L),$($r.T)" | Tee-Object -FilePath $log -Append }
        $moved = $true
      }
    }
  }
  $bmp = New-Object System.Drawing.Bitmap 1920, 1080
  $g = [System.Drawing.Graphics]::FromImage($bmp); $g.CopyFromScreen(1920, 0, 0, 0, $bmp.Size)
  $bmp.Save((Join-Path $Out "pcsx2_$Tag.png")); $g.Dispose(); $bmp.Dispose()
  Get-Content (Join-Path $Out "pine_$Tag.txt") | Add-Content $log -Encoding utf8
  "pine exit $($probe.ExitCode)" | Tee-Object -FilePath $log -Append
} finally {
  if ($p -and -not $p.HasExited) { Stop-Process -Id $p.Id -Force; "killed PID $($p.Id) at $(Get-Date -Format HH:mm:ss)" | Tee-Object -FilePath $log -Append }
  Start-Sleep -Seconds 1
  Copy-Item $bak $ini -Force
  "ini restored" | Tee-Object -FilePath $log -Append
}
