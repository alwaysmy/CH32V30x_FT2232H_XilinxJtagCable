set bitfile "D:/MyProjects/2_MyDesigns/MCU_JTAG_Simulator/FTDI_Sim_Workspace/bench/zynq7020_ila_vio/output/top.bit"
set ltxfile "D:/MyProjects/2_MyDesigns/MCU_JTAG_Simulator/FTDI_Sim_Workspace/bench/zynq7020_ila_vio/output/top.ltx"

open_hw_manager
connect_hw_server -url localhost:3121

set target ""
foreach t [get_hw_targets] {
    if {[string match "*1549C1*" $t]} {
        set target $t
        break
    }
}
if {$target eq ""} {
    puts "ERROR: XLink target *1549C1* not found! Available: [get_hw_targets]"
    exit 1
}
puts "=== SELECTED TARGET: $target ==="
current_hw_target $target
open_hw_target
set_property PARAM.FREQUENCY 30000000 $target
puts "=== PARAM.FREQUENCY set to [get_property PARAM.FREQUENCY $target] (MCU SPI1 = 36 MHz) ==="

set fpga [get_hw_devices xc7z020*]
current_hw_device $fpga
set_property PROGRAM.FILE $bitfile $fpga
set_property PROBES.FILE  $ltxfile $fpga
set_property FULL_PROBES.FILE $ltxfile $fpga

for {set r 1} {$r <= 3} {incr r} {
    set t0 [clock milliseconds]
    program_hw_devices $fpga
    set t1 [clock milliseconds]
    set dt [expr {$t1 - $t0}]
    set mbps [format "%.2f" [expr {4045665.0 * 8.0 / ($dt * 1000.0)}]]
    refresh_hw_device $fpga
    set cs [get_property REGISTER.CONFIG_STATUS $fpga]
    set done [get_property REGISTER.CONFIG_STATUS.BIT14_DONE_PIN $fpga]
    set crc [get_property REGISTER.CONFIG_STATUS.BIT00_CRC_ERROR $fpga]
    puts "  Run $r @36MHz: ${dt} ms (~${mbps} Mbps) | DONE=$done CRC_ERR=$crc | CS=$cs"
    if {$done != 1 || $crc != 0} {
        puts "ERROR: 36MHz program verification failed!"
        exit 1
    }
}

set vio [get_hw_vios]
if {$vio eq ""} {
    puts "ERROR: No hw_vio detected!"
    exit 1
}
set p_out [get_hw_probes -of_objects $vio vio_out]
set p_in_check [get_hw_probes -of_objects $vio vio_out_2]
set p_cnt [get_hw_probes -of_objects $vio cnt]
foreach val {a5 3c f0 5a} {
    set_property OUTPUT_VALUE $val $p_out
    commit_hw_vio $p_out
    after 30
    refresh_hw_vio $vio
    set rb [string tolower [get_property INPUT_VALUE $p_in_check]]
    set cnt_now [get_property INPUT_VALUE $p_cnt]
    puts "  VIO write=0x$val readback=0x$rb cnt=0x$cnt_now"
    if {$rb ne $val} {
        puts "ERROR: 36MHz VIO mismatch! expected $val got $rb"
        exit 1
    }
}
puts "  36MHz VIO loopback (a5/3c/f0/5a) PASSED!"

set ila [get_hw_ilas]
if {$ila eq ""} {
    puts "ERROR: No hw_ila detected!"
    exit 1
}
set_property OUTPUT_VALUE a5 $p_out
commit_hw_vio $p_out
run_hw_ila $ila -trigger_now
wait_on_hw_ila $ila
set data [upload_hw_ila_data $ila]
set csv_out "D:/MyProjects/2_MyDesigns/MCU_JTAG_Simulator/FTDI_Sim_Workspace/bench/zynq7020_ila_vio/output/ila_capture_concurrent.csv"
write_hw_ila_data -csv_file -force $csv_out $data
puts "  36MHz ILA trigger + upload PASSED! ([file size $csv_out] bytes)"

close_hw_target
disconnect_hw_server
close_hw_manager
puts "VIVADO CONCURRENT ILA+VIO BENCHMARK PASSED!"
exit 0
