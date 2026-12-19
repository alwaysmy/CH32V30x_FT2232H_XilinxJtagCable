set bitfile "D:/MyProjects/2_MyDesigns/MCU_JTAG_Simulator/FTDI_Sim_Workspace/bench/zynq7020_ila_vio/output/top.bit"
set ltxfile "D:/MyProjects/2_MyDesigns/MCU_JTAG_Simulator/FTDI_Sim_Workspace/bench/zynq7020_ila_vio/output/top.ltx"

open_hw_manager
connect_hw_server -url localhost:3121

set target ""
foreach t [get_hw_targets] {
    if {[string match "*2025100501*" $t]} { continue }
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
set_property PARAM.FREQUENCY 15000000 $target

set fpga [get_hw_devices xc7z020*]
current_hw_device $fpga
set_property PROGRAM.FILE $bitfile $fpga
set_property PROBES.FILE  $ltxfile $fpga
set_property FULL_PROBES.FILE $ltxfile $fpga

puts "=== STEP 1: PROGRAM ILA+VIO BITSTREAM ==="
set t0 [clock milliseconds]
program_hw_devices $fpga
set t1 [clock milliseconds]
puts "  Programmed in [expr {$t1 - $t0}] ms"

refresh_hw_device $fpga

puts "=== STEP 2: VIO WRITE & READBACK TEST ==="
set vio [get_hw_vios]
puts "  Detected VIOs: $vio"
if {$vio eq ""} {
    puts "ERROR: No hw_vio detected!"
    exit 1
}
puts "  All VIO probes: [get_hw_probes -of_objects $vio]"
set p_out [get_hw_probes -of_objects $vio vio_out]
set p_in_check [get_hw_probes -of_objects $vio vio_out_2]
set p_cnt [get_hw_probes -of_objects $vio cnt]
puts "  p_out=$p_out | p_in_check=$p_in_check | p_cnt=$p_cnt"

refresh_hw_vio $vio
set cnt0 [get_property INPUT_VALUE $p_cnt]
puts "  Initial vio_out_2=0x[get_property INPUT_VALUE $p_in_check], cnt=0x$cnt0"

foreach val {a5 3c f0 5a} {
    set_property OUTPUT_VALUE $val $p_out
    commit_hw_vio $p_out
    after 50
    refresh_hw_vio $vio
    set rb [string tolower [get_property INPUT_VALUE $p_in_check]]
    set cnt_now [get_property INPUT_VALUE $p_cnt]
    puts "  Wrote VIO=0x$val -> Readback vio_out_2=0x$rb | cnt=0x$cnt_now"
    if {$rb ne $val} {
        puts "ERROR: VIO loopback mismatch! expected $val got $rb"
        exit 1
    }
}
puts "  VIO TEST PASSED!"

puts "=== STEP 3: ILA IMMEDIATE CAPTURE & UPLOAD TEST ==="
set ila [get_hw_ilas]
puts "  Detected ILAs: $ila"
if {$ila eq ""} {
    puts "ERROR: No hw_ila detected!"
    exit 1
}
set_property OUTPUT_VALUE a5 $p_out
commit_hw_vio $p_out
run_hw_ila $ila -trigger_now
wait_on_hw_ila $ila
set data [upload_hw_ila_data $ila]
set csv_out "D:/MyProjects/2_MyDesigns/MCU_JTAG_Simulator/FTDI_Sim_Workspace/bench/zynq7020_ila_vio/output/ila_capture.csv"
write_hw_ila_data -csv_file -force $csv_out $data
puts "  ILA uploaded and saved to $csv_out ([file size $csv_out] bytes)"
set f [open $csv_out r]
for {set i 0} {$i < 6 && [gets $f line] >= 0} {incr i} {
    puts "    CSV\[$i\]: $line"
}
close $f

close_hw_target
disconnect_hw_server
close_hw_manager
puts "VIVADO ILA+VIO REGRESSION PASSED!"
exit 0
