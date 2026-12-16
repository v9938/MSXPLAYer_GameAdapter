param([string]$Port = $(if ($env:MGA_PORT) { $env:MGA_PORT } else { "COM19" }), [int]$Runs = 10, [int]$Seconds = 60, [string]$Log = "")
$ok = 0
for ($i = 1; $i -le $Runs; $i++) {
    $out = & "$PSScriptRoot\..\host\bin\mga_stall_repro.exe" $Port 8 $Seconds 2>&1
    if ($Log) { "=== RUN $i ===" | Add-Content $Log; $out | Add-Content $Log }
    $res = ($out | Where-Object { $_ -match "^RESULT" }) -join " "
    if ($res -match "no stall") { $ok++ }
    Write-Output "RUN $i : $res"
    Start-Sleep 3
}
Write-Output "TOTAL $ok/$Runs no stall"
