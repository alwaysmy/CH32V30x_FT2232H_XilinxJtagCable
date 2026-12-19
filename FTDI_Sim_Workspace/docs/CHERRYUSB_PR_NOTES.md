# CherryUSB Fork PR Notes — CH32V30x USBHS `usbd_ep_clear_stall()` Fix

## Problem Summary
On CH32V305/CH32V307 (`USBHS`, `port/ch32/ch32hs/usb_dc_usbhs.c`), when a host sends `CLEAR_FEATURE(ENDPOINT_HALT)` to a Bulk IN or Bulk OUT endpoint (standard behavior in FTDI D2XX / VCP drivers during `FT_ResetDevice()`, `FT_Purge()`, and Vivado `hw_server` session open/re-open):

1. **IN endpoint DATA0/DATA1 toggle desync**: `usbd_ep_clear_stall()` cleared the hardware toggle bit (`USBHS_EP_T_TOG_DATA0`) in `UEPx_TX_CTRL`, but **did not reset the software toggle mirror `epx_tx_data_toggle[ep_idx - 1] = false`**. On the next `usbd_ep_start_write()`, the driver re-applied the stale `epx_tx_data_toggle` value (e.g., `DATA1`) while the host expected `DATA0`, causing the host xHCI controller to silently drop the first IN packet (observed in Vivado `hw_server` as `FT_Read returned 0, expected 134`).
2. **OUT endpoint `AUTOTOG` cleared**: `usbd_ep_clear_stall()` overwrote `UEPx_RX_CTRL` without preserving `USBHS_EP_R_AUTOTOG`, breaking automatic DATA0/DATA1 toggling on subsequent Bulk OUT transfers.

## Fix (`port/ch32/ch32hs/usb_dc_usbhs.c`)
In `usbd_ep_clear_stall(uint8_t busid, const uint8_t ep)`:
- For IN endpoints (`ep_idx > 0`): set `epx_tx_data_toggle[ep_idx - 1] = false;` alongside resetting `UEPx_TX_CTRL` to `DATA0 | T_RES_NAK`.
- For OUT endpoints (`ep_idx > 0`): preserve `USBHS_EP_R_AUTOTOG` when resetting `UEPx_RX_CTRL` to `DATA0 | R_RES_NAK`.

## Verification
- Hardware: `CH32V307RCT6` (`PMODMaster_CH32V30x_20260405`), USB 2.0 High-Speed (`480 Mbps`), Windows 11 xHCI + FTDI D2XX / VCP (`FT232H` & `FT2232H`).
- Tests passed:
  - Repeated `FT_ResetDevice` + `FT_Purge` + `FT_SetBitMode` cycles (`T-USB-03`) with 0 dropped packets.
  - Xilinx Vivado 2018.3 `hw_server` frequency sweep (`1..30 MHz`) and repeated 4.05 MB `.bit` programming (`XC7Z020`) at ~14.9 Mbps effective throughput.
  - FT2232H Channel B VCP UART loopback (`9600..3000000 bps`, `1 B..64 KB`) with 0 dropped bytes.
