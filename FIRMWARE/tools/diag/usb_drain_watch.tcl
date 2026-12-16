# Issue #15 diagnostic: watch whether a FULL OUT buffer is ever drained by firmware.
# Reads only; does not halt the CPU or change any register.
proc mga_rd {a} { return [read_memory $a 32 1] }
proc mga_drain_watch {n} {
    for {set i 0} {$i < $n} {incr i} {
        set out  [mga_rd 0x50100094]
        set bst  [mga_rd 0x50110058]
        set bcpu [mga_rd 0x5011005c]
        set ints [mga_rd 0x50110098]
        set enter [mga_rd 0x20023610]
        set deq  [mga_rd 0x2002360c]
        set st   [read_memory 0x20022baa 8 1]
        echo [format "MGA_DRAIN t=%d out=0x%08x full=%d avail=%d len=%d BUFF_STATUS=0x%08x CPU_HANDLE=0x%08x INTS=0x%08x dcd_state=%d enter=%d deq=%d" \
            $i $out [expr {($out>>15)&1}] [expr {($out>>10)&1}] [expr {$out&0x3ff}] $bst $bcpu $ints $st $enter $deq]
        sleep 400
    }
}
