# Issue #15 diagnostic: read USB OUT completion state without halting the CPU.
proc mga_rd {addr} { return [read_memory $addr 32 1] }
proc mga_usb_state {} {
    set out   [mga_rd 0x50100094]
    set bstat [mga_rd 0x50110058]
    set bcpu  [mga_rd 0x5011005c]
    set intr  [mga_rd 0x5011008c]
    set inte  [mga_rd 0x50110090]
    set ints  [mga_rd 0x50110098]
    set enter [mga_rd 0x20023610]
    set deq   [mga_rd 0x2002360c]
    set epst  [read_memory 0x20022baa 8 1]
    echo [format "MGA_USB out=0x%08x full=%d avail=%d len=%d BUFF_STATUS=0x%08x CPU_HANDLE=0x%08x INTR=0x%08x INTE=0x%08x INTS=0x%08x dcd_state=%d out_enter=%d out_dequeued=%d" \
        $out [expr {($out>>15)&1}] [expr {($out>>10)&1}] [expr {$out&0x3ff}] $bstat $bcpu $intr $inte $ints $epst $enter $deq]
}
