connect
after 500
puts "=== JTAG TARGETS ==="
puts [jtag targets]
puts "=== TARGETS ==="
puts [targets]

jtag targets -set -filter {name =~ "*71CCCBA*"}

set bitfile "D:/MyProjects/1_MySpace/ZynqPractices/Vitis/ax7010_linux/hw/ax7010hardware_mini.bit"
set bitsize [file size $bitfile]

puts "\n=== [1] XC7Z010 FPGA Bitstream Download Sweep (size=$bitsize B) ==="
foreach freq {6000000 15000000 30000000} {
    jtag targets -set -filter {name =~ "*71CCCBA*"}
    jtag frequency $freq
    set actual [jtag frequency]
    targets -set -filter {jtag_cable_serial =~ "*71CCCBA*" && name =~ "xc7z010*"}
    set t0 [clock milliseconds]
    if {[catch {fpga -f $bitfile} err]} {
        puts "FPGA_DL req=$freq actual=$actual FAIL: $err"
    } else {
        set dt [expr {[clock milliseconds] - $t0}]
        if {$dt <= 0} { set dt 1 }
        set kbps [format "%.1f" [expr {$bitsize / 1024.0 / ($dt / 1000.0)}]]
        set st [fpga -state]
        puts "FPGA_DL req=$freq actual=$actual PASS dt=${dt}ms speed=${kbps} KiB/s | state: [string trim $st]"
    }
}

puts "\n=== [2] Zynq PS OCM 4 KiB Memory Read Benchmark (1024 words @ 0xFFFF0000) ==="
foreach freq {6000000 15000000 30000000} {
    jtag targets -set -filter {name =~ "*71CCCBA*"}
    jtag frequency $freq
    set actual [jtag frequency]
    targets -set -filter {jtag_cable_serial =~ "*71CCCBA*" && name =~ "APU*"}
    set t0 [clock milliseconds]
    if {[catch {set words [mrd -value 0xFFFF0000 1024]} err]} {
        puts "PS_MRD req=$freq actual=$actual FAIL: $err"
    } else {
        set dt [expr {[clock milliseconds] - $t0}]
        if {$dt <= 0} { set dt 1 }
        set kbps [format "%.1f" [expr {4096.0 / 1024.0 / ($dt / 1000.0)}]]
        puts "PS_MRD req=$freq actual=$actual PASS nwords=[llength $words] dt=${dt}ms speed=${kbps} KiB/s"
    }
}
exit
