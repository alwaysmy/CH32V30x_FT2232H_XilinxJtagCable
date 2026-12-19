connect
puts "=== ALL XSDB TARGETS ==="
puts [targets]
puts "=== SELECTING ZYNQ PS ARM #0 ON 012345A ==="
targets -set -filter {name =~ "*ARM*#0*" && jtag_cable_serial =~ "*012345A*"}
puts [targets]
puts "=== READING ZYNQ SLCR IDCODE (0xF8000530) VIA ARM DAP ==="
targets -set -filter {name =~ "*APU*" && jtag_cable_serial =~ "*012345A*"}
puts "SLCR PSS_IDCODE = [mrd 0xF8000530]"
puts "SLCR BOOT_MODE  = [mrd 0xF800025C]"
disconnect
puts "XSDB PS/DAP TEST PASSED!"
