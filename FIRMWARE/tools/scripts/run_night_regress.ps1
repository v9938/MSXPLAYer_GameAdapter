# 束8回帰と混在負荷を交互に実行
param([int]$Cycles = 6)
for ($c = 1; $c -le $Cycles; $c++) {
    Write-Output "### cycle $c"
    pwsh -NoProfile -File "$PSScriptRoot\run_repro10.ps1" -Runs 5 -Seconds 60 -Log "$PSScriptRoot\..\logs\regress_repro.log" | Select-String "TOTAL|STALL"
    pwsh -NoProfile -File "$PSScriptRoot\run_mix_loop.ps1" -Runs 3 -Seconds 60 -SeedBase (3000 + $c * 10) -Log "$PSScriptRoot\..\logs\regress_mix.log" | Select-String "TOTAL|FAIL"
}
