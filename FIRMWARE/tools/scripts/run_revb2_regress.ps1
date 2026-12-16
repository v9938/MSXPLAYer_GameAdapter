# REV_B2(COM33)向け: 束8回帰と混在負荷を交互に実行 (MGA_PORTをこのスクリプト内で設定し子プロセスへ確実に継承させる)
param([string]$Port = "COM33", [int]$Cycles = 3, [string]$Log = "$PSScriptRoot\..\logs\revb2_regress.log")
$env:MGA_PORT = $Port
$env:MGA_REV = "REV_B2"
"=== start $(Get-Date -Format s) port=$Port ===" | Tee-Object -FilePath $Log
for ($c = 1; $c -le $Cycles; $c++) {
    "### cycle $c" | Tee-Object -FilePath $Log -Append
    pwsh -NoProfile -File "$PSScriptRoot\run_repro10.ps1" -Port $Port -Runs 5 -Seconds 60 -Log "$PSScriptRoot\..\logs\revb2_repro.log" |
        Tee-Object -FilePath $Log -Append
    pwsh -NoProfile -File "$PSScriptRoot\run_mix_loop.ps1" -Runs 3 -Seconds 60 -SeedBase (5000 + $c * 10) -Log "$PSScriptRoot\..\logs\revb2_mix.log" |
        Tee-Object -FilePath $Log -Append
}
"=== end $(Get-Date -Format s) ===" | Tee-Object -FilePath $Log -Append
