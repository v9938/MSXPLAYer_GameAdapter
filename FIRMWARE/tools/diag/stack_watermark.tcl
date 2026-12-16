# Issue #15 diagnostic: measure stack depth by counting untouched marker words.
# The scan starts at each stack's lowest address and stops at the first changed word,
# so the result is the deepest point the stack has ever reached since painting.
proc mga_count_used {bottom words} {
    set untouched 0
    set values [read_memory $bottom 32 $words]
    foreach v $values {
        if {$v != 0xDEADBEEF} { break }
        incr untouched
    }
    return [expr {($words - $untouched) * 4}]
}

# Paint the lower 1792 bytes of each 2048-byte stack while both cores are halted at reset.
# The top 256 bytes are left alone because the boot code uses them immediately.
proc mga_paint {} {
    reset halt
    write_memory 0x20080800 32 [lrepeat 448 0xDEADBEEF]
    write_memory 0x20081800 32 [lrepeat 448 0xDEADBEEF]
    resume
}

proc mga_report {} {
    set c1 [mga_count_used 0x20080800 512]
    set c0 [mga_count_used 0x20081800 512]
    echo "MGA_STACK core1_used_bytes=$c1 core0_used_bytes=$c0 (of 2048 each)"
}
