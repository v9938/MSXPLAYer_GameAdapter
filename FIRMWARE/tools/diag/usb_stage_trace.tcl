# Issue #15 diagnostic. Addresses match build-issue15 FW with main progress counters.
# Read-only SWD: do not halt, acquire locks, or write peripheral status.
proc mga_rd {a} {return [read_memory $a 32 1]}
proc mga_stage_trace {count} {
 set t0 [clock milliseconds]
 for {set i 0} {$i<$count} {incr i} {
  set s0 [mga_rd 0x20023600]
  set s1 [mga_rd 0x20023604]
  set loops [mga_rd 0x20023620]
  set rx [mga_rd 0x2002361c]
  set ent [mga_rd 0x20023618]
  set deq [mga_rd 0x20023614]
  set out [mga_rd 0x50100094]
  set op [read_memory 0x20002450 8 1]
  set prod [read_memory 0x20002448 8 1]
  echo [format "MGA_STAGE t=%d core0=%d core1=%d loops=%d rx=%d enter=%d deq=%d out=%08x output_owner=%d producer_owner=%d" [expr {[clock milliseconds]-$t0}] $s0 $s1 $loops $rx $ent $deq $out $op $prod]
  sleep 100
 }
}
