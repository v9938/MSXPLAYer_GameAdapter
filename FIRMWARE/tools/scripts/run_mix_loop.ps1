param([int]$Runs = 10, [int]$Seconds = 40, [int]$SeedBase = 100, [string]$Log = "$PSScriptRoot\..\logs\mix_loop.log")
$pass = 0
for ($i = 0; $i -lt $Runs; $i++) {
    $seed = $SeedBase + $i
    $out = python "$PSScriptRoot\..\python\night_mix.py" $Seconds 6 $seed 2>&1
    "=== seed $seed ===" | Add-Content $Log; $out | Add-Content $Log
    $r = ($out | Where-Object { $_ -match "^seed=|^RESULT" }) -join " "
    Write-Output $r
    if ($r -match "RESULT PASS") { $pass++ } else {
        ($out | Where-Object { $_ -match "ERR" } | Select-Object -First 4) | ForEach-Object { $s = "$_"; "   " + $s.Substring(0, [Math]::Min(700, $s.Length)) }
        pwsh -NoProfile -File "$PSScriptRoot\flash_reset.ps1" | Select-String "RESET_" | ForEach-Object { "   " + $_.Line }
    }
}
Write-Output "TOTAL $pass/$Runs PASS"
