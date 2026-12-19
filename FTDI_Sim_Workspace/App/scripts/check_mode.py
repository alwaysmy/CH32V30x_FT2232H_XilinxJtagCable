import usb.core, sys

wch = usb.core.find(idVendor=0x4348, idProduct=0x55E0)
ftdi = usb.core.find(idVendor=0x0403, idProduct=0x6014)

if ftdi:
    sys.exit(0)   # app mode
elif wch:
    sys.exit(1)   # bootloader mode
else:
    sys.exit(2)   # no device
