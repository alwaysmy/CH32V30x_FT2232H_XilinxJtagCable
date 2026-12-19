init
halt
echo "Before flash 0x08000000:"
echo [mdw 0x08000000 4]
flash write_image erase Bootloader/build/CH32V30x_IAP.hex
flash write_image erase App/build/CH32V30x_JtagCable.hex
verify_image Bootloader/build/CH32V30x_IAP.hex
verify_image App/build/CH32V30x_JtagCable.hex
reset run
exit
