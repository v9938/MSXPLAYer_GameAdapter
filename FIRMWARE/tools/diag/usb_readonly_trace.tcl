# Issue #15 read-only tracing: never clear USB status or change endpoint controls.
proc mga_ro {a} { return [read_memory $a 32 1] }
proc mga_readonly_trace {count} {
 set t0 [clock milliseconds]
 for {set i 0} {$i < $count} {incr i} {
  set out [mga_ro 0x50100094]
  set bst [mga_ro 0x50110058]
  set ints [mga_ro 0x50110098]
  set en [mga_ro 0xe000e100]
  set pend [mga_ro 0xe000e200]
  set active [mga_ro 0xe000e300]
  set enter [mga_ro 0x20023610]
  set deq [mga_ro 0x2002360c]
  set st [read_memory 0x20022baa 8 1]
  echo [format "MGA_RO t=%d out=%08x bst=%08x ints=%08x nvic_en=%08x pend=%08x active=%08x dcd=%d enter=%d deq=%d" [expr {[clock milliseconds]-$t0}] $out $bst $ints $en $pend $active $st $enter $deq]
  sleep 100
 }
}
