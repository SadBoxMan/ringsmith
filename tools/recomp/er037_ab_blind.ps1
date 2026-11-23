# ER-037 A/B, blind: runs er037_ab_run.ps1 for label A-D with the variant from a shuffled mapping file, without
# printing the variant (LuciDin reports what he sees first; the mapping is revealed afterwards).
#   er037_ab_blind.ps1 -Label A [-Seconds 300]      mapping: C:\rs\recomp\work_er037\runs\ab_mapping_sealed.json
param([ValidateSet("A", "B", "C", "D")][string]$Label, [int]$Seconds = 300,
      [string]$Mapping = "C:\rs\recomp\work_er037\runs\ab_mapping_sealed.json",
      [string]$Card = "C:\Users\lukea\Games\Emulated\Playstation 2\memcards\p.ps2")
$m = Get-Content $Mapping -Raw | ConvertFrom-Json
$ab = $m.$Label
$run = Join-Path (Split-Path -Parent $MyInvocation.MyCommand.Path) "er037_ab_run.ps1"
& $run -Tag "ab_$Label" -Ab $ab -Seconds $Seconds -Pad -Mc1 $Card | Out-Null
$log = "C:\rs\recomp\work_er037\runs\ab_${Label}_script.txt"
Get-Content $log | Where-Object { $_ -notmatch 'ab=' } | Select-Object -Last 3
