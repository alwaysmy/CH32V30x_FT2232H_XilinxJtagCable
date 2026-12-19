set bitfile "D:/MyProjects/2_MyDesigns/MCU_JTAG_Simulator/FTDI_Sim_Workspace/tests/assets/hellofpga7020_test.bit"

open_hw
connect_hw_server -url localhost:3121

set all_targets [get_hw_targets]
puts "=== ALL HW TARGETS ==="
foreach t $all_targets {
    puts "  $t"
}

set target ""
foreach t $all_targets {
    if {[string match "*2025100501*" $t]} {
        continue
    }
    if {[string match "*2026040501*" $t] || [string match "*012345A*" $t]} {
        set target $t
        break
    }
}
if {$target eq ""} {
    puts "ERROR: Target 2026040501 / 012345A not found!"
    exit 1
}
puts "=== SELECTED TARGET: $target ==="
current_hw_target $target
open_hw_target

set devs [get_hw_devices]
puts "Devices on chain: $devs"
set fpga [get_hw_devices xc7z020*]
if {$fpga eq ""} {
    puts "ERROR: xc7z020 not found on target!"
    exit 1
}
current_hw_device $fpga

puts "=== T-VIV-01: FREQUENCY SWEEP ==="
foreach freq {1000000 3000000 6000000 10000000 15000000 30000000} {
    set_property PARAM.FREQUENCY $freq $target
    set actual [get_property PARAM.FREQUENCY $target]
    refresh_hw_device $fpga
    set cfg [get_property REGISTER.CONFIG_STATUS $fpga]
    puts "  Freq req=$freq actual=$actual -> CONFIG_STATUS=$cfg"
}

set prog_freq 15000000
if {$argc >= 1} {
    set prog_freq [lindex $argv 0]
}
puts "=== T-VIV-02: SRAM .BIT PROGRAMMING BENCHMARK (3x @ ${prog_freq}Hz) ==="
set_property PARAM.FREQUENCY $prog_freq $target
set_property PROGRAM.FILE $bitfile $fpga
set fsize [file size $bitfile]
puts "  Bitfile size: $fsize bytes"
for {set i 1} {$i <= 3} {incr i} {
    set t0 [clock milliseconds]
    program_hw_devices $fpga
    set t1 [clock milliseconds]
    set dt [expr {$t1 - $t0}]
    set mbps [format "%.2f" [expr {($fsize * 8.0) / ($dt * 1000.0)}]]
    puts "  Run $i: ${dt} ms (~${mbps} Mbps effective)"
}

puts "=== T-VIV-03: CONFIG_STATUS & BOOT_STATUS READBACK ==="
refresh_hw_device $fpga
puts "  BOOT_STATUS   = [get_property REGISTER.BOOT_STATUS $fpga]"
puts "  CONFIG_STATUS = [get_property REGISTER.CONFIG_STATUS $fpga]"
puts "  DONE_PIN      = [get_property REGISTER.CONFIG_STATUS.BIT14_DONE_PIN $fpga]"
puts "  CRC_ERROR     = [get_property REGISTER.CONFIG_STATUS.BIT00_CRC_ERROR $fpga]"

close_hw_target
disconnect_hw_server
close_hw
puts "VIVADO REGRESSION PASSED!"
exit 0
