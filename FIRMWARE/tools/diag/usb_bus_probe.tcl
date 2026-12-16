# Issue #15 diagnostic: determine whether OUT packets reach the device during a stall.
# All reads/writes are done without halting the CPU. Sticky bits are cleared by
# writing 1 (SIE_STATUS / EP_STATUS_STALL_NAK are write-1-to-clear).
proc mga_rd {a} { return [read_memory $a 32 1] }
proc mga_wr {a v} { write_memory $a 32 $v }

set SIE    0x50110050
set EPNAK  0x50110070
set OUTCTL 0x50100014
set INCTL  0x50100010
set SOF    0x50110048

proc mga_bus_probe {} {
    global SIE EPNAK OUTCTL INCTL SOF
    set out0 [mga_rd $OUTCTL]
    set in0  [mga_rd $INCTL]
    # Enable per-endpoint NAK reporting on EP2 IN/OUT (diagnostic only).
    mga_wr $OUTCTL [expr {$out0 | 0x00010000}]
    mga_wr $INCTL  [expr {$in0  | 0x00010000}]
    # Clear sticky status so only new bus activity is recorded.
    mga_wr $SIE   0xFFFFFFFF
    mga_wr $EPNAK 0xFFFFFFFF
    set f0 [expr {[mga_rd $SOF] & 0x7ff}]
    sleep 2000
    set f1 [expr {[mga_rd $SOF] & 0x7ff}]
    set sie [mga_rd $SIE]
    set nak [mga_rd $EPNAK]
    set out [mga_rd 0x50100094]
    # Restore original endpoint control.
    mga_wr $OUTCTL $out0
    mga_wr $INCTL  $in0
    echo [format "MGA_BUS frame %d->%d (advancing=%s)" $f0 $f1 [expr {$f0 != $f1 ? "yes" : "NO"}]]
    echo [format "MGA_BUS SIE_STATUS=0x%08x DATA_SEQ=%d ACK_REC=%d NAK_REC=%d RX_TIMEOUT=%d RX_OVERFLOW=%d BIT_STUFF=%d CRC=%d TRANS_COMPLETE=%d" \
        $sie [expr {($sie>>31)&1}] [expr {($sie>>30)&1}] [expr {($sie>>28)&1}] [expr {($sie>>27)&1}] \
        [expr {($sie>>26)&1}] [expr {($sie>>25)&1}] [expr {($sie>>24)&1}] [expr {($sie>>18)&1}]]
    echo [format "MGA_BUS EP_STATUS_STALL_NAK=0x%08x EP2_OUT_NAK=%d EP2_IN_NAK=%d" $nak [expr {($nak>>5)&1}] [expr {($nak>>4)&1}]]
    echo [format "MGA_BUS EP2_OUT_BUF=0x%08x avail=%d full=%d" $out [expr {($out>>10)&1}] [expr {($out>>15)&1}]]
}
