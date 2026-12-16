# 非haltでFW診断カウンタ・TX状態・USB EP2 BUFCTRLを読む
param([int]$Samples = 3)
$o = "$env:USERPROFILE\.pico-sdk\openocd\0.12.0+dev"
$nm = "$env:USERPROFILE\.pico-sdk\toolchain\15_2_Rel1\bin\arm-none-eabi-nm.exe"
$s = @{}; & $nm $(if ($env:MGA_DIAG_ELF) { $env:MGA_DIAG_ELF } else { "$PSScriptRoot\..\..\build-diag\MSXPLAYer_CR.elf" }) | ForEach-Object { $p = $_ -split ' '; if ($p.Count -eq 3) { $s[$p[2]] = $p[0] } }
$tx = [Convert]::ToInt64($s['cdc_tx'], 16)
$q = 16 * 1032
$e = "echo [format {s0=%d s1=%d loops=%d rxcb=%d count=%d tx_w=%d tx_r=%d tx_count=%d tx_active=%d tx_len=%d tx_off=%d ep2in=%08x ep2out=%08x evdrop=%d assert=%d} " +
     "[read_memory 0x$($s['mga_core0_stage']) 32 1] [read_memory 0x$($s['mga_core1_stage']) 32 1] [read_memory 0x$($s['mga_usb_loops']) 32 1] " +
     "[read_memory 0x$($s['mga_rx_callbacks']) 32 1] [read_memory 0x$($s['count']) 32 1] " +
     "[read_memory $($tx+$q) 32 1] [read_memory $($tx+$q+4) 32 1] [read_memory $($tx+$q+8) 32 1] [read_memory $($tx+$q+12) 8 1] [read_memory $($tx+$q+16) 32 1] [read_memory $($tx+$q+20) 32 1] " +
     "[read_memory 0x50100090 32 1] [read_memory 0x50100094 32 1] [read_memory 0x$($s['mga_event_drop_count']) 32 1] [read_memory 0x$($s['mga_assert_count']) 32 1]]"
$om = $s['cdc_output_mutex']; $pm = $s['cdc_producer_mutex']; $cm = $s['cmdcount_mutex']
$e2 = "echo {out_mutex=} [read_memory 0x$om 32 2] {prod_mutex=} [read_memory 0x$pm 32 2] {cmd_mutex=} [read_memory 0x$cm 32 2] {swlocks=} [read_memory 0x$($s['_sw_spin_locks']) 8 32]"
$e2 = "echo [concat out_mutex= [read_memory 0x$om 32 2] prod_mutex= [read_memory 0x$pm 32 2] cmd_mutex= [read_memory 0x$cm 32 2] swlocks= [read_memory 0x$($s['_sw_spin_locks']) 8 32]]"
$c = @("-c", "adapter speed 5000", "-c", "init", "-c", $e2)
for ($i = 0; $i -lt $Samples; $i++) { $c += @("-c", $e, "-c", "sleep 300") }
$c += @("-c", "exit")
& "$o\openocd.exe" -s "$o\scripts" -f interface/cmsis-dap.cfg -f target/rp2350.cfg @c 2>&1 | Select-String "s0=|out_mutex" | ForEach-Object { $_.Line }
