# Issue #15: 束8試験を繰返し、停止時はハンドルを保持したまま非haltで診断カウンタを採取する
param([string]$Port = $(if ($env:MGA_PORT) { $env:MGA_PORT } else { "COM19" }), [int]$Runs = 20, [int]$Seconds = 60, [string]$Log = "$PSScriptRoot\..\logs\repro_catch.log")
$o = "$env:USERPROFILE\.pico-sdk\openocd\0.12.0+dev"
$nm = "$env:USERPROFILE\.pico-sdk\toolchain\15_2_Rel1\bin\arm-none-eabi-nm.exe"
$s = @{}; & $nm $(if ($env:MGA_DIAG_ELF) { $env:MGA_DIAG_ELF } else { "$PSScriptRoot\..\..\build-diag\MSXPLAYer_CR.elf" }) | ForEach-Object { $p = $_ -split ' '; if ($p.Count -eq 3) { $s[$p[2]] = $p[0] } }
$names = 'mga_core0_stage', 'mga_core1_stage', 'mga_usb_loops', 'mga_rx_callbacks', 'count', 'mga_out_event_enter', 'mga_out_event_dequeued', 'lineLen'
$fmt = ($names | ForEach-Object { "$_=%d" }) -join ' '
$rd = ($names | ForEach-Object { "[read_memory 0x$($s[$_]) 32 1]" }) -join ' '
$peek = "echo [format {$fmt usbout=%08x} $rd [read_memory 0x50100094 32 1]]"
$ok = 0
for ($i = 1; $i -le $Runs; $i++) {
    $tmp = [System.IO.Path]::GetTempFileName()
    $pr = Start-Process -FilePath "$PSScriptRoot\..\host\bin\mga_stall_repro.exe" -ArgumentList $Port, 8, $Seconds, "--hold-stall" -RedirectStandardOutput $tmp -NoNewWindow -PassThru
    $stalled = $false
    while (-not $pr.HasExited) {
        Start-Sleep -Milliseconds 500
        if ((Get-Content $tmp -Raw -ErrorAction SilentlyContinue) -cmatch "RESULT: STALL") { $stalled = $true; break }
    }
    if ($stalled) {
        $c = @("-c", "adapter speed 5000", "-c", "init")
        for ($k = 0; $k -lt 3; $k++) { $c += @("-c", $peek, "-c", "sleep 500") }
        $c += @("-c", "exit")
        $diag = & "$o\openocd.exe" -s "$o\scripts" -f interface/cmsis-dap.cfg -f target/rp2350.cfg @c 2>&1 | Select-String "mga_core0" | ForEach-Object { $_.Line }
        $pr.WaitForExit()
    }
    $out = Get-Content $tmp
    Remove-Item $tmp
    "=== RUN $i ===" | Add-Content $Log; $out | Add-Content $Log
    $res = ($out | Where-Object { $_ -match "^RESULT" }) -join " "
    Write-Output "RUN $i : $res"
    if ($stalled) {
        $diag | Add-Content $Log; $diag | ForEach-Object { Write-Output "  DIAG $_" }
        # 復旧: 完全リセット
        & pwsh -NoProfile -File "$PSScriptRoot\..\scripts\flash_reset.ps1" | Select-String "RESET_" | ForEach-Object { Write-Output "  $($_.Line)" }
    } else { $ok++ }
    Start-Sleep 3
}
Write-Output "TOTAL $ok/$Runs no stall"
