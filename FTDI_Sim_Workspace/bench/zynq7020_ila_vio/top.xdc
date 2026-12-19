create_clock -name cfgmclk -period 15.000 [get_pins u_startupe2/CFGMCLK]
set_property SEVERITY {Warning} [get_drc_checks UCIO-1]
set_property SEVERITY {Warning} [get_drc_checks NSTD-1]
