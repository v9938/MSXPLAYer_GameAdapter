# Issue #15 diagnostic: continuously trace device-side USB bus activity without halting the CPU.
# Enables NAK reporting on EP2 IN/OUT (TinyUSB preserves EP control bits on re-arm),
# then every period samples and clears the sticky SIE / NAK status.
proc mga_rd {a} { return [read_memory $a 32 1] }
proc mga_wr {a v} { write_memory $a 32 $v }

proc mga_bus_trace {count period_ms} {
    set OUTCTL 0x50100014
    set INCTL  0x50100010
    mga_wr $OUTCTL [expr {[mga_rd $OUTCTL] | 0x00010000}]
    mga_wr $INCTL  [expr {[mga_rd $INCTL]  | 0x00010000}]
    mga_wr 0x50110050 0xFFFFFFFF
    mga_wr 0x50110070 0xFFFFFFFF
    set t0 [clock milliseconds]
    for {set i 0} {$i < $count} {incr i} {
        sleep $period_ms
        set sie   [mga_rd 0x50110050]
        set nak   [mga_rd 0x50110070]
        set out   [mga_rd 0x50100094]
        set abort [mga_rd 0x50110060]
        set adone [mga_rd 0x50110064]
        set stall [mga_rd 0x50110068]
        set enter [mga_rd 0x20023610]
        mga_wr 0x50110050 0xFFFFFFFF
        mga_wr 0x50110070 0xFFFFFFFF
        set t [expr {[clock milliseconds] - $t0}]
        echo [format "MGA_T %6d enter=%d out=0x%04x av=%d full=%d len=%d SIE=0x%08x seq=%d crc=%d bs=%d rxto=%d ovf=%d OUTNAK=%d INNAK=%d ABORT=0x%x ADONE=0x%x STALLARM=0x%x" \
            $t $enter [expr {$out & 0xffff}] [expr {($out>>10)&1}] [expr {($out>>15)&1}] [expr {$out&0x3ff}] \
            $sie [expr {($sie>>31)&1}] [expr {($sie>>24)&1}] [expr {($sie>>25)&1}] [expr {($sie>>27)&1}] [expr {($sie>>26)&1}] \
            [expr {($nak>>5)&1}] [expr {($nak>>4)&1}] $abort $adone $stall]
    }
}
