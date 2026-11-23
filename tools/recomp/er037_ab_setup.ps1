# ER-037 (ER-036 follow-up 2): a diagnostic game build that can bring back either of ER-036's two FPU bugs at run
# time, to find which fix mended the attack animations. Never in game_build: the tree is a copy (default
# C:\rs\recomp\work_er037\ab_tree, without out\ and .git). Diagnostic only, not a port option: nothing here goes
# into patches/.
#   PS2X_AB_SQRT_OLD=1  sqrt.s takes the root of $f0 again (the translator bug before ER-036, F1)
#   PS2X_AB_CVT_OLD=1   cvt.w.s rounds to nearest again ((int32_t)nearbyintf, before ER-036, F2)
# Without the variables the build behaves as game_build (the switch is read once per process).
# Steps: copy the tree, edit its runtime macro header (cvt) and its generated files (the 59 sqrt.s sites), then build
# with build_game.bat's options into <tree>\out\game (er037_ab_build.bat).
param(
  [string]$Src = "C:\rs\recomp\game_build",
  [string]$Tree = "C:\rs\recomp\work_er037\ab_tree"
)
$ErrorActionPreference = "Stop"
if (-not (Test-Path $Tree)) {
  New-Item -ItemType Directory -Force $Tree | Out-Null
  robocopy $Src $Tree /E /XD "$Src\out" "$Src\.git" /NFL /NDL /NJH /NJS /NP | Out-Null
  if ($LASTEXITCODE -ge 8) { throw "robocopy failed ($LASTEXITCODE)" }
  $global:LASTEXITCODE = 0
}
$hdr = Join-Path $Tree "ps2xRuntime\include\ps2_runtime_macros.h"
$t = [IO.File]::ReadAllText($hdr)
$old = '#define FPU_CVT_W_S(a) ps2_fcvt_w((float)(a))'
if ($t.Contains($old)) {
  $new = @'
// ER-037 A/B (diagnostic tree only): PS2X_AB_CVT_OLD=1 restores the pre-ER-036 cvt.w.s, PS2X_AB_SQRT_OLD=1 makes
// the sqrt.s sites read $f0 again (see the generated files: FPU_SQRT_S(PS2_AB_SQRT_ARG(ctx, ft))).
inline bool ps2_ab_flag(const char *name)
{
    const char *v = std::getenv(name);
    return v != nullptr && v[0] != 0 && v[0] != '0';
}
inline bool ps2_ab_cvt_old()
{
    static const bool on = ps2_ab_flag("PS2X_AB_CVT_OLD");
    return on;
}
inline bool ps2_ab_sqrt_old()
{
    static const bool on = ps2_ab_flag("PS2X_AB_SQRT_OLD");
    return on;
}
#define PS2_AB_SQRT_ARG(c, ft) (ps2_ab_sqrt_old() ? (c)->f[0] : (c)->f[ft])
#define FPU_CVT_W_S(a) (ps2_ab_cvt_old() ? (int32_t)nearbyintf((float)(a)) : ps2_fcvt_w((float)(a)))
'@
  $t = $t.Replace($old, $new.Replace("`r`n", "`n"))
  if (-not $t.Contains('#include <cstdlib>')) { $t = $t.Replace('#include <cmath>', "#include <cmath>`n#include <cstdlib>") }
  [IO.File]::WriteAllText($hdr, $t)
  "header: FPU_CVT_W_S switched"
} elseif ($t.Contains('ps2_ab_cvt_old')) { "header: already switched" } else { throw "FPU_CVT_W_S definition not found" }
$n = 0
Get-ChildItem (Join-Path $Tree "ps2xRuntime\src\runner") -Filter *.cpp | ForEach-Object {
  $c = [IO.File]::ReadAllText($_.FullName)
  $c2 = [regex]::Replace($c, 'FPU_SQRT_S\(ctx->f\[(\d+)\]\)', 'FPU_SQRT_S(PS2_AB_SQRT_ARG(ctx, $1))')
  if ($c2 -ne $c) {
    $n += ([regex]::Matches($c, 'FPU_SQRT_S\(ctx->f\[(\d+)\]\)')).Count
    [IO.File]::WriteAllText($_.FullName, $c2)
  }
}
$total = (Select-String -Path (Join-Path $Tree "ps2xRuntime\src\runner\*.cpp") -Pattern 'PS2_AB_SQRT_ARG' -AllMatches | ForEach-Object { $_.Matches.Count } | Measure-Object -Sum).Sum
"sqrt.s sites switched now: $n; total switched sites: $total (expected 59)"
