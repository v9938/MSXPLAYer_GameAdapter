# FW書込み(任意)後、USB含む完全リセット(PSM_WDSEL全選択+watchdog)を行いCOM再列挙を待つ
param([switch]$Program, [string]$Elf = "", [string]$Port = $(if ($env:MGA_PORT) { $env:MGA_PORT } else { "COM19" }))
$o = "$env:USERPROFILE\.pico-sdk\openocd\0.12.0+dev"
# 既定のELF: FIRMWARE\build-rel → FIRMWARE\build の順で探す
if (-not $Elf) { foreach ($b in "build-rel", "build") { $cand = "$PSScriptRoot\..\..\$b\MSXPLAYer_CR.elf"; if (Test-Path $cand) { $Elf = $cand; break } } }
if ($Program -and -not (Test-Path $Elf)) { Write-Error "ELF not found. Build first or pass -Elf <path>"; exit 1 }
$c = @("-c", "adapter speed 5000")
if ($Program) { $c += @("-c", "program {$($Elf -replace '\\','/')} verify") } else { $c += @("-c", "init") }
$c += @("-c", "halt", "-c", "mww 0x40018008 0x01fffff3", "-c", "mww 0x400d801c 0", "-c", "mww 0x400d8000 0x80000000", "-c", "sleep 100", "-c", "shutdown")
& "$o\openocd.exe" -s "$o\scripts" -f interface/cmsis-dap.cfg -f target/rp2350.cfg @c 2>&1 | Select-String "Verified|Error" | ForEach-Object { $_.Line }
for ($i = 0; $i -lt 40; $i++) {
    Start-Sleep -Milliseconds 500
    if ([System.IO.Ports.SerialPort]::GetPortNames() -contains $Port) { Start-Sleep 2; break }
}
$p = New-Object System.IO.Ports.SerialPort $Port, 115200
$p.ReadTimeout = 2000; $p.WriteTimeout = 2000; $p.DtrEnable = $true
$p.Open(); Start-Sleep -Milliseconds 300; $p.DiscardInBuffer(); $p.Write("HVER`r`n"); Start-Sleep -Milliseconds 600
$r = $p.ReadExisting(); $p.Close()
$r
if ($r -match "FIRMWARE VER") { "RESET_OK" } else { "RESET_NG" }
