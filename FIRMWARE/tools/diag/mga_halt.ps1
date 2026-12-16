# 停止中の両コアを一時haltし、PC/LR/xPSR/PRIMASK等を取得して再開する
$o = "$env:USERPROFILE\.pico-sdk\openocd\0.12.0+dev"
$c = @("-c", "adapter speed 5000", "-c", "init")
foreach ($t in "rp2350.cm0", "rp2350.cm1") {
    $c += @("-c", "targets $t", "-c", "halt", "-c", "echo [concat $t pc= [reg pc] lr= [reg lr] sp= [reg sp] xpsr= [reg xpsr] primask= [reg primask] r0= [reg r0] r1= [reg r1] r2= [reg r2] r3= [reg r3]]")
}
$c += @("-c", "echo [concat stack0= [read_memory [lindex [reg sp] 0] 32 16]]")
foreach ($t in "rp2350.cm0", "rp2350.cm1") { $c += @("-c", "targets $t", "-c", "resume") }
$c += @("-c", "exit")
& "$o\openocd.exe" -s "$o\scripts" -f interface/cmsis-dap.cfg -f target/rp2350.cfg @c 2>&1 | Select-String "pc=|stack0" | ForEach-Object { $_.Line }
