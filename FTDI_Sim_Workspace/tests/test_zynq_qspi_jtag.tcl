# Zynq-7020 QSPI Flash JTAG End-to-End Regression Test (30 MHz / SPI1 36 MHz)
# Tests: JEDEC ID -> 4 KiB Backup -> Sector Erase + Blank Check -> 4 KiB Page Program + Full Verify -> Restore

set BASE_ADDR 0x00FFF000
set SECT_WORDS 1024
set CFG_IDLE  0x8000C4D1
set CFG_CSLOW 0x8000C0D1
set CFG_START 0x8001C0D1

proc qspi_drain_rx {} {
    for {set i 0} {$i < 64} {incr i} {
        set st [lindex [mrd -value -force 0xE000D004] 0]
        if {($st & 0x10) == 0} { break }
        mrd -value -force 0xE000D020
    }
}

proc qspi_xfer1 {b0} {
    global CFG_IDLE CFG_CSLOW CFG_START
    qspi_drain_rx
    mwr -force 0xE000D000 $CFG_CSLOW
    mwr -force 0xE000D080 [expr {$b0 & 0xFF}]
    mwr -force 0xE000D000 $CFG_START
    set rx [lindex [mrd -value -force 0xE000D020] 0]
    mwr -force 0xE000D000 $CFG_IDLE
    return $rx
}

proc qspi_xfer2 {b0 b1} {
    global CFG_IDLE CFG_CSLOW CFG_START
    qspi_drain_rx
    mwr -force 0xE000D000 $CFG_CSLOW
    mwr -force 0xE000D084 [expr {($b0 & 0xFF) | (($b1 & 0xFF) << 8)}]
    mwr -force 0xE000D000 $CFG_START
    set rx [lindex [mrd -value -force 0xE000D020] 0]
    mwr -force 0xE000D000 $CFG_IDLE
    return $rx
}

proc qspi_xfer4 {w0} {
    global CFG_IDLE CFG_CSLOW CFG_START
    qspi_drain_rx
    mwr -force 0xE000D000 $CFG_CSLOW
    mwr -force 0xE000D01C $w0
    mwr -force 0xE000D000 $CFG_START
    set rx [lindex [mrd -value -force 0xE000D020] 0]
    mwr -force 0xE000D000 $CFG_IDLE
    return $rx
}

proc qspi_wait_wip {} {
    for {set t 0} {$t < 200} {incr t} {
        set r [qspi_xfer2 0x05 0x00]
        set sr [expr {($r >> 24) & 0xFF}]
        if {($sr & 0x01) == 0} { return 0 }
        after 5
    }
    error "QSPI WIP timeout! last SR=0x[format %02X $sr]"
}

proc qspi_wren {} {
    qspi_xfer1 0x06
}

proc qspi_cmd_addr {cmd addr} {
    set b0 [expr {$cmd & 0xFF}]
    set b1 [expr {($addr >> 16) & 0xFF}]
    set b2 [expr {($addr >> 8) & 0xFF}]
    set b3 [expr {$addr & 0xFF}]
    return [expr {$b0 | ($b1 << 8) | ($b2 << 16) | ($b3 << 24)}]
}

proc qspi_erase_4k {addr} {
    qspi_wren
    qspi_xfer4 [qspi_cmd_addr 0x20 $addr]
    qspi_wait_wip
}

proc qspi_read_page {addr} {
    global CFG_IDLE CFG_CSLOW CFG_START
    qspi_drain_rx
    mwr -force 0xE000D000 $CFG_CSLOW
    mwr -force 0xE000D01C [qspi_cmd_addr 0x03 $addr]
    # Read 64 words (256 B) in 4 chunks of 16 words (FIFO depth is 63 words)
    set out {}
    for {set c 0} {$c < 4} {incr c} {
        set n 16
        for {set i 0} {$i < $n} {incr i} {
            mwr -force 0xE000D01C 0x00000000
        }
        mwr -force 0xE000D000 $CFG_START
        if {$c == 0} {
            # Discard 1st word (cmd+addr response)
            mrd -value -force 0xE000D020
        }
        for {set i 0} {$i < $n} {incr i} {
            lappend out [lindex [mrd -value -force 0xE000D020] 0]
        }
    }
    mwr -force 0xE000D000 $CFG_IDLE
    return $out
}

proc qspi_prog_page {addr words64} {
    global CFG_IDLE CFG_CSLOW CFG_START
    qspi_wren
    qspi_drain_rx
    mwr -force 0xE000D000 $CFG_CSLOW
    mwr -force 0xE000D01C [qspi_cmd_addr 0x02 $addr]
    for {set c 0} {$c < 4} {incr c} {
        for {set i 0} {$i < 16} {incr i} {
            set idx [expr {$c * 16 + $i}]
            mwr -force 0xE000D01C [lindex $words64 $idx]
        }
        mwr -force 0xE000D000 $CFG_START
        set drain_cnt [expr {$c == 0 ? 17 : 16}]
        for {set i 0} {$i < $drain_cnt} {incr i} {
            mrd -value -force 0xE000D020
        }
    }
    mwr -force 0xE000D000 $CFG_IDLE
    qspi_wait_wip
}

connect
jtag targets -set -filter {name =~ "*1549C1*"}
jtag frequency 30000000
puts "=== JTAG target 1549C1A @ [jtag frequency] Hz ==="

targets -set -filter {name =~ "*ARM*#0*"}
catch {stop}

# Unlock SLCR & init QSPI clocks + MIO1..6
mwr -force 0xF8000008 0xDF0D
set aper [lindex [mrd -value -force 0xF800012C] 0]
mwr -force 0xF800012C [expr {$aper | (1 << 23)}]
mwr -force 0xF800014C 0x00000801
mwr -force 0xF8000704 0x00001602
for {set p 2} {$p <= 6} {incr p} {
    mwr -force [expr {0xF8000700 + $p * 4}] 0x00000602
}
mwr -force 0xE000D0A0 0x00000000
mwr -force 0xE000D000 $CFG_IDLE
mwr -force 0xE000D014 0x00000001

# 1. Read JEDEC ID (0x9F)
set id_raw [qspi_xfer4 0x0000009F]
set mfg  [expr {($id_raw >> 8) & 0xFF}]
set type [expr {($id_raw >> 16) & 0xFF}]
set cap  [expr {($id_raw >> 24) & 0xFF}]
puts [format "JEDEC_ID: raw=0x%08X (MFG=0x%02X TYPE=0x%02X CAP=0x%02X)" $id_raw $mfg $type $cap]
if {$mfg == 0x00 || $mfg == 0xFF} {
    error "Invalid QSPI JEDEC ID!"
}

# 2. Backup 4 KiB sector at BASE_ADDR
set t0 [clock milliseconds]
set backup {}
for {set pg 0} {$pg < 16} {incr pg} {
    set backup [concat $backup [qspi_read_page [expr {$BASE_ADDR + $pg * 256}]]]
}
set t1 [clock milliseconds]
puts "BACKUP 4KiB @ 0x[format %06X $BASE_ADDR]: OK ([expr {$t1 - $t0}] ms)"

# 3. Erase 4 KiB sector & Blank Check
set t0 [clock milliseconds]
qspi_erase_4k $BASE_ADDR
set t1 [clock milliseconds]
set blank_err 0
for {set pg 0} {$pg < 16} {incr pg} {
    set rd [qspi_read_page [expr {$BASE_ADDR + $pg * 256}]]
    foreach w $rd {
        if {($w & 0xFFFFFFFF) != 0xFFFFFFFF} { incr blank_err }
    }
}
if {$blank_err == 0} {
    puts "ERASE + BLANK_CHECK 4KiB: PASS (erase [expr {$t1 - $t0}] ms)"
} else {
    puts "ERASE + BLANK_CHECK 4KiB: FAIL ($blank_err words)"
    error "Blank check failed!"
}

# 4. Program 4 KiB test pattern & Full Readback Verify
set pattern {}
for {set i 0} {$i < $SECT_WORDS} {incr i} {
    set v [expr {(0xA5000000 | (($i * 0x1357) & 0x00FFFFFF)) & 0xFFFFFFFF}]
    lappend pattern $v
}
set t0 [clock milliseconds]
for {set pg 0} {$pg < 16} {incr pg} {
    set slice [lrange $pattern [expr {$pg * 64}] [expr {$pg * 64 + 63}]]
    qspi_prog_page [expr {$BASE_ADDR + $pg * 256}] $slice
}
set t1 [clock milliseconds]
set readback {}
for {set pg 0} {$pg < 16} {incr pg} {
    set readback [concat $readback [qspi_read_page [expr {$BASE_ADDR + $pg * 256}]]]
}
set t2 [clock milliseconds]
set mis 0
for {set i 0} {$i < $SECT_WORDS} {incr i} {
    if {([lindex $readback $i] & 0xFFFFFFFF) != ([lindex $pattern $i] & 0xFFFFFFFF)} { incr mis }
}
if {$mis == 0} {
    puts "PROGRAM + VERIFY 4KiB: PASS (prog [expr {$t1 - $t0}] ms, read [expr {$t2 - $t1}] ms)"
} else {
    puts "PROGRAM + VERIFY 4KiB: FAIL ($mis words)"
    error "Program verify mismatch: $mis words!"
}

# 5. Restore original sector
set all_ff 1
foreach w $backup {
    if {($w & 0xFFFFFFFF) != 0xFFFFFFFF} { set all_ff 0; break }
}
qspi_erase_4k $BASE_ADDR
if {!$all_ff} {
    for {set pg 0} {$pg < 16} {incr pg} {
        set slice [lrange $backup [expr {$pg * 64}] [expr {$pg * 64 + 63}]]
        qspi_prog_page [expr {$BASE_ADDR + $pg * 256}] $slice
    }
}
puts "RESTORE 4KiB: DONE (was_blank=$all_ff)"
puts "ZYNQ QSPI JTAG FLASH READ/ERASE/WRITE/VERIFY PASSED!"
disconnect
exit 0
