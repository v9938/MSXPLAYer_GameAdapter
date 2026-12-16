# Issue #15 diagnostic: test whether the stalled CDC OUT endpoint has a DATA0/DATA1 mismatch.
# Reads EP2 OUT buffer control (DPRAM 0x50100094). If the buffer is armed (AVAILABLE=1) and
# empty (FULL=0), flips the DATA PID bit (bit 13) so the controller accepts the other PID.
proc mga_flip_out_pid {} {
    set addr 0x50100094
    set before [read_memory $addr 32 1]
    set avail [expr {($before >> 10) & 1}]
    set full  [expr {($before >> 15) & 1}]
    set pid   [expr {($before >> 13) & 1}]
    echo [format "MGA_OUT_BEFORE=0x%08x avail=%d full=%d pid=%d" $before $avail $full $pid]
    if {$avail == 1 && $full == 0} {
        set after [expr {$before ^ 0x2000}]
        write_memory $addr 32 $after
        set check [read_memory $addr 32 1]
        echo [format "MGA_OUT_AFTER=0x%08x" $check]
    } else {
        echo "MGA_OUT_SKIP: buffer not in armed-empty state"
    }
}
