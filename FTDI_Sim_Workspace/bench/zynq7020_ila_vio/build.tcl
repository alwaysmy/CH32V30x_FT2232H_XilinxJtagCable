set script_dir [file dirname [file normalize [info script]]]
set proj_dir   [file join $script_dir "p"]
set out_dir    [file join $script_dir "output"]
file mkdir $out_dir

create_project -force b $proj_dir -part xc7z020clg484-2

add_files -norecurse [file join $script_dir "top.v"]
add_files -fileset constrs_1 -norecurse [file join $script_dir "top.xdc"]
set_property top top [current_fileset]

create_ip -name vio -vendor xilinx.com -library ip -version 3.0 -module_name vio_0
set_property -dict [list \
    CONFIG.C_NUM_PROBE_IN {1} \
    CONFIG.C_PROBE_IN0_WIDTH {32} \
    CONFIG.C_NUM_PROBE_OUT {1} \
    CONFIG.C_PROBE_OUT0_WIDTH {8} \
    CONFIG.C_PROBE_OUT0_INIT_VAL {0x5A} \
] [get_ips vio_0]

create_ip -name ila -vendor xilinx.com -library ip -version 6.2 -module_name ila_0
set_property -dict [list \
    CONFIG.C_NUM_OF_PROBES {2} \
    CONFIG.C_DATA_DEPTH {1024} \
    CONFIG.C_PROBE0_WIDTH {32} \
    CONFIG.C_PROBE1_WIDTH {8} \
    CONFIG.ALL_PROBE_SAME_MU_CNT {2} \
    CONFIG.C_EN_STRG_QUAL {0} \
] [get_ips ila_0]

generate_target all [get_ips]
synth_ip [get_ips]

launch_runs synth_1 -jobs 8
wait_on_run synth_1
if {[get_property PROGRESS [get_runs synth_1]] != "100%"} {
    puts "ERROR: Synthesis failed!"
    exit 1
}

launch_runs impl_1 -to_step write_bitstream -jobs 8
wait_on_run impl_1
if {[get_property PROGRESS [get_runs impl_1]] != "100%"} {
    puts "ERROR: Implementation/Bitstream failed!"
    exit 1
}

open_run impl_1
set bit_out [file join $out_dir "top.bit"]
set ltx_out [file join $out_dir "top.ltx"]
file copy -force [file join $proj_dir "b.runs/impl_1/top.bit"] $bit_out
write_debug_probes -force $ltx_out

puts "=== BENCH BUILD COMPLETE ==="
puts "  BIT: $bit_out ([file size $bit_out] bytes)"
puts "  LTX: $ltx_out ([file size $ltx_out] bytes)"
exit 0
