# ER-037: one recomp run of the opcode kernel ELF (docs/recomp_opcodes.md 4.2 A, 4.4 item 3).
# Console hidden (output redirected), game window on the secondary monitor (the runtime's ER-008 local patch puts it
# at x = 2020; moved there if not), muted (the runtime opens no audio device unless PS2X_AUDIO=1), killed by PID if
# it outlives the timeout.
#   recomp_run.ps1 -Tag r1 [-Exe ...] [-Elf ...] [-Out C:\rs\recomp\optest\runs] [-Timeout 30]
param(
  [string]$Tag = "r1",
  [string]$Exe = "C:\rs\recomp\optest\tree\out\runner\ps2xRuntime\ps2EntryRunner.exe",
  [string]$Elf = "C:\rs\recomp\optest\build\optest.elf",
  [string]$Out = "C:\rs\recomp\optest\runs",
  [int]$Timeout = 30
)
$ErrorActionPreference = "Stop"
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class RW {
  [DllImport("kernel32.dll")] public static extern uint SetErrorMode(uint m);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int cx, int cy, uint f);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  public struct RECT { public int L, T, R, B; }
}
"@
[RW]::SetProcessDPIAware() | Out-Null
[RW]::SetErrorMode(0x0001 -bor 0x0002 -bor 0x8000) | Out-Null
New-Item -ItemType Directory -Force $Out | Out-Null
$env:PS2X_NO_PAD_INPUT = "1"
Remove-Item Env:PS2X_AUDIO -ErrorAction SilentlyContinue
$dump = Join-Path $Out "recomp_$Tag.bin"
if (Test-Path $dump) { Remove-Item $dump -Force }
$log = Join-Path $Out "recomp_$Tag.txt"
"ER-037 recomp run $Tag start=$(Get-Date -Format 'ddd dd MMM yyyy HH:mm:ss') exe=$Exe elf=$Elf" | Set-Content $log -Encoding utf8
$p = Start-Process -FilePath $Exe -ArgumentList @("`"$Elf`"", "`"$dump`"", $Timeout) -WorkingDirectory (Split-Path $Elf) `
  -WindowStyle Hidden -RedirectStandardOutput (Join-Path $Out "recomp_${Tag}_stdout.txt") `
  -RedirectStandardError (Join-Path $Out "recomp_${Tag}_stderr.txt") -PassThru
"PID=$($p.Id)" | Tee-Object -FilePath $log -Append
$t0 = Get-Date; $moved = $false
while (-not $p.HasExited -and ((Get-Date) - $t0).TotalSeconds -lt ($Timeout + 15)) {
  Start-Sleep -Milliseconds 200
  if (-not $moved) {
    $p.Refresh(); if ($p.HasExited) { break }; $h = $p.MainWindowHandle; $r = New-Object RW+RECT
    if ($h -and $h -ne [IntPtr]::Zero -and [RW]::GetWindowRect($h, [ref]$r)) {
      if ($r.L -lt 1920) { [RW]::SetWindowPos($h, [IntPtr]::Zero, 2020, 100, 0, 0, 0x0001 -bor 0x0004 -bor 0x0010) | Out-Null
        "window at $($r.L),$($r.T): moved to 2020,100" | Tee-Object -FilePath $log -Append }
      $moved = $true
    }
  }
}
if (-not $p.HasExited) { Stop-Process -Id $p.Id -Force; "killed PID $($p.Id)" | Tee-Object -FilePath $log -Append }
else { "exit code $($p.ExitCode) after $([math]::Round(((Get-Date) - $t0).TotalSeconds, 1)) s" | Tee-Object -FilePath $log -Append }
Get-Content (Join-Path $Out "recomp_${Tag}_stdout.txt") | Select-String '^\[optest\]' | ForEach-Object { $_.Line } | Tee-Object -FilePath $log -Append
