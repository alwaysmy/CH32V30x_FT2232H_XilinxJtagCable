# Vivado Hardware Manager Regression on GD32F350_FT2232H_DAP (71CCCBA -> xc7z010)
# Tests: open_hw_target @ 30 MHz -> program_hw_devices -> CONFIG_STATUS -> boot_hw_device (Boot from Configuration Memory Device)

set bitfile "D:/MyProjects/1_MySpace/ZynqPractices/Vitis/ax7010_linux/hw/ax7010hardware_mini.bit"

open_hw_manager
connect_hw_server -url localhost:3121

set target ""
foreach t [get_hw_targets] {
    if {[string match "*71CCCBA*" $t]} {
        set target $t
        break
    }
}
if {$target eq ""} {
    puts "ERROR: Target 71CCCBA not found! Available: [get_hw_targets]"
    exit 1
}
puts "=== SELECTED TARGET: $target ==="
current_hw_target $target
open_hw_target

set_property PARAM.FREQUENCY 30000000 $target
puts "=== PARAM.FREQUENCY = [get_property PARAM.FREQUENCY $target] ==="

set fpga [get_hw_devices xc7z010*]
if {$fpga eq ""} {
    puts "ERROR: xc7z010 not found! Devices: [get_hw_devices]"
    exit 1
}
current_hw_device $fpga

puts "=== [1] Vivado program_hw_devices @ 30 MHz ==="
set_property PROGRAM.FILE $bitfile $fpga
set t0 [clock milliseconds]
program_hw_devices $fpga
set dt [expr {[clock milliseconds] - $t0}]
refresh_hw_device $fpga
puts "  program_hw_devices PASS dt=${dt}ms"
puts "  CONFIG_STATUS = [get_property REGISTER.CONFIG_STATUS $fpga]"
puts "  DONE_PIN      = [get_property REGISTER.CONFIG_STATUS.BIT14_DONE_PIN $fpga]"
puts "  CRC_ERROR     = [get_property REGISTER.CONFIG_STATUS.BIT00_CRC_ERROR $fpga]"

puts "=== [2] Vivado boot_hw_device (Boot from Configuration Memory Device) ==="
set t0 [clock milliseconds]
if {[catch {boot_hw_device $fpga} berr]} {
    puts "  boot_hw_device ERROR: $berr"
    exit 1
}
set dt [expr {[clock milliseconds] - $t0}]
after 500
refresh_hw_device $fpga
puts "  boot_hw_device DONE dt=${dt}ms"
puts "  BOOT_STATUS   = [get_property REGISTER.BOOT_STATUS $fpga]"
puts "  CONFIG_STATUS = [get_property REGISTER.CONFIG_STATUS $fpga]"
puts "  DONE_PIN      = [get_property REGISTER.CONFIG_STATUS.BIT14_DONE_PIN $fpga]"
puts "  CRC_ERROR     = [get_property REGISTER.CONFIG_STATUS.BIT00_CRC_ERROR $fpga]"

close_hw_target
disconnect_hw_server
close_hw_manager
puts "VIVADO BOOT_HW_DEVICE TEST PASSED!"
exit 0
