import ctypes
import ctypes.wintypes as wt
import struct
import time
import serial
import serial.tools.list_ports

FT_OK = 0

def ftdi_crc16(words):
    crc = 0xAAAA
    for w in words:
        crc ^= (w & 0xFFFF)
        crc = ((crc << 1) | (crc >> 15)) & 0xFFFF
    return crc

def test_eeprom_and_mpsse():
    ft = ctypes.windll.LoadLibrary("ftd2xx.dll")
    num = ctypes.c_ulong(0)
    assert ft.FT_CreateDeviceInfoList(ctypes.byref(num)) == FT_OK
    print(f"[FTDI] Found {num.value} D2XX devices")

    # Open Channel A (first device whose serial ends with 'A')
    handle = ctypes.c_void_p()
    sn_buf = ctypes.create_string_buffer(64)
    desc_buf = ctypes.create_string_buffer(64)
    dev_idx = None
    for i in range(num.value):
        flags = ctypes.c_ulong()
        dtype = ctypes.c_ulong()
        did = ctypes.c_ulong()
        loc = ctypes.c_ulong()
        h = ctypes.c_void_p()
        if ft.FT_GetDeviceInfoDetail(i, ctypes.byref(flags), ctypes.byref(dtype),
                                     ctypes.byref(did), ctypes.byref(loc),
                                     sn_buf, desc_buf, ctypes.byref(h)) == FT_OK:
            sn = sn_buf.value.decode("ascii", errors="ignore")
            desc = desc_buf.value.decode("ascii", errors="ignore")
            print(f"  [{i}] SN={sn!r} DESC={desc!r} ID=0x{did.value:08X}")
            if sn.endswith("A") and ("1549C1" in sn or dev_idx is None):
                dev_idx = i
                target_sn = sn

    assert dev_idx is not None, "No FTDI Channel A device found"
    assert ft.FT_Open(dev_idx, ctypes.byref(handle)) == FT_OK

    try:
        # 1. EEPROM 64-word (93C46) CRC16 & SN check
        words = []
        for addr in range(64):
            val = ctypes.c_ushort(0)
            rc = ft.FT_ReadEE(handle, ctypes.c_ulong(addr), ctypes.byref(val))
            assert rc == FT_OK, f"FT_ReadEE({addr}) failed rc={rc}"
            words.append(val.value)
        calc_crc = ftdi_crc16(words[:63])
        stored_crc = words[63]
        ee_sn = "".join(chr(w & 0xFF) for w in words[30:36])
        print(f"[EEPROM] Words[0..7]={[hex(w) for w in words[:8]]}")
        print(f"[EEPROM] SN={ee_sn!r} (USB={target_sn!r}), CalcCRC=0x{calc_crc:04X}, Stored[63]=0x{stored_crc:04X}")
        assert calc_crc == stored_crc, f"CRC mismatch: 0x{calc_crc:04X} != 0x{stored_crc:04X}"
        assert target_sn.startswith(ee_sn), f"EEPROM SN {ee_sn!r} mismatch USB SN {target_sn!r}"
        print("[PASS] EEPROM 64-word CRC16 & UID SN verified")

        # 2. MPSSE extra opcodes loopback test
        assert ft.FT_ResetDevice(handle) == FT_OK
        assert ft.FT_SetTimeouts(handle, 1000, 1000) == FT_OK
        assert ft.FT_SetLatencyTimer(handle, 2) == FT_OK
        assert ft.FT_SetBitMode(handle, 0x00, 0x00) == FT_OK
        assert ft.FT_SetBitMode(handle, 0x00, 0x02) == FT_OK
        assert ft.FT_Purge(handle, 3) == FT_OK

        def xfer(tx_bytes, expect_len):
            written = ctypes.c_ulong(0)
            assert ft.FT_Write(handle, tx_bytes, len(tx_bytes), ctypes.byref(written)) == FT_OK
            assert written.value == len(tx_bytes)
            if expect_len == 0:
                return b""
            rx = ctypes.create_string_buffer(expect_len)
            read = ctypes.c_ulong(0)
            assert ft.FT_Read(handle, rx, expect_len, ctypes.byref(read)) == FT_OK
            assert read.value == expect_len, f"Expected {expect_len}B, got {read.value}B: {rx.raw[:read.value].hex()}"
            return rx.raw[:read.value]

        # Bad command sync (0xAA -> 0xFA 0xAA)
        r = xfer(bytes([0xAA, 0x87]), 2)
        assert r == b"\xFA\xAA", f"Bad cmd echo mismatch: {r.hex()}"

        # Enable loopback (0x84), div5 off (0x8A), clock 6 MHz (0x86 0x04 0x00), ADBUS init (0x80 0x00 0x0B)
        xfer(bytes([0x8A, 0x86, 0x04, 0x00, 0x80, 0x00, 0x0B, 0x84]), 0)

        payload = bytes([0xA5, 0x5A, 0x3C, 0xC3, 0x01, 0x80, 0xFE, 0x7F])
        n_m1 = len(payload) - 1
        # Test byte R/W opcodes: 0x31 (MSB -VE/+VE), 0x34 (MSB +VE/-VE), 0x39 (LSB -VE/+VE), 0x3C (LSB +VE/-VE)
        for op in (0x31, 0x34, 0x39, 0x3C):
            cmd = bytes([op, n_m1 & 0xFF, (n_m1 >> 8) & 0xFF]) + payload + bytes([0x87])
            got = xfer(cmd, len(payload))
            assert got == payload, f"Opcode 0x{op:02X} loopback mismatch: got {got.hex()} != {payload.hex()}"

        # Test bit R/W opcodes: 0x33 (MSB -VE/+VE), 0x36 (MSB +VE/-VE), 0x3B (LSB -VE/+VE), 0x3E (LSB +VE/-VE)
        for op in (0x33, 0x36, 0x3B, 0x3E):
            # 8 bits (len=7) of 0xA5
            got = xfer(bytes([op, 0x07, 0xA5, 0x87]), 1)
            assert got == b"\xA5", f"Bit opcode 0x{op:02X} mismatch: got {got.hex()}"

        # Test write-only (0x10, 0x11), read-only (0x20, 0x24), clock-only (0x8E, 0x8F), GPIO read (0x81, 0x83)
        xfer(bytes([0x10, 0x01, 0x00, 0xAA, 0x55, 0x11, 0x01, 0x00, 0x55, 0xAA]), 0)
        r20 = xfer(bytes([0x20, 0x01, 0x00, 0x24, 0x01, 0x00, 0x87]), 4)
        assert len(r20) == 4
        xfer(bytes([0x8E, 0x07, 0x8F, 0x01, 0x00]), 0)
        gpio_r = xfer(bytes([0x80, 0x08, 0x0B, 0x81, 0x82, 0x55, 0x00, 0x83, 0x87]), 2)
        assert len(gpio_r) == 2

        # Disable loopback (0x85) and restore divide-by-5 (0x8B)
        xfer(bytes([0x85, 0x8B]), 0)
        print("[PASS] MPSSE extra opcodes (0x31/34/39/3C/33/36/3B/3E/10/11/20/24/80-85/8A/8B/8E/8F/AA) verified")
    finally:
        ft.FT_Close(handle)

def test_uart_framing(port="COM14"):
    modes = [
        ("8N1", 115200, 8, serial.PARITY_NONE, serial.STOPBITS_ONE),
        ("8E1", 115200, 8, serial.PARITY_EVEN, serial.STOPBITS_ONE),
        ("8O1", 115200, 8, serial.PARITY_ODD,  serial.STOPBITS_ONE),
        ("8N2", 115200, 8, serial.PARITY_NONE, serial.STOPBITS_TWO),
        ("8N1@6M", 6000000, 8, serial.PARITY_NONE, serial.STOPBITS_ONE),
    ]
    payload = bytes(range(256)) * 4
    for name, baud, bits, par, stop in modes:
        with serial.Serial(port, baudrate=baud, bytesize=bits, parity=par, stopbits=stop, timeout=1.0) as ser:
            ser.reset_input_buffer()
            ser.reset_output_buffer()
            ser.write(payload)
            ser.flush()
            rx = ser.read(len(payload))
            assert rx == payload, f"UART {name} mismatch: rx_len={len(rx)}/{len(payload)}"
        print(f"  [UART] {name} ({baud} bps): {len(payload)}B loopback OK")
    print("[PASS] UART framing (8N1/8E1/8O1/8N2 + 6Mbps) verified")

def test_dap_winusb():
    # Minimal WinUSB raw test via SetupAPI + winusb.dll for CMSIS-DAP v2 GUID {CDB3B5AD-293B-4663-AA36-1AAE46463776}
    class GUID(ctypes.Structure):
        _fields_ = [("Data1", wt.DWORD), ("Data2", wt.WORD), ("Data3", wt.WORD), ("Data4", ctypes.c_ubyte * 8)]

    class SP_DEVICE_INTERFACE_DATA(ctypes.Structure):
        _fields_ = [("cbSize", wt.DWORD), ("InterfaceClassGuid", GUID), ("Flags", wt.DWORD), ("Reserved", ctypes.c_void_p)]

    dap_guid = GUID(0xCDB3B5AD, 0x293B, 0x4663, (ctypes.c_ubyte * 8)(0xAA, 0x36, 0x1A, 0xAE, 0x46, 0x46, 0x37, 0x76))
    setupapi = ctypes.windll.setupapi
    kernel32 = ctypes.windll.kernel32
    winusb = ctypes.windll.winusb

    setupapi.SetupDiGetClassDevsW.restype = ctypes.c_void_p
    setupapi.SetupDiGetClassDevsW.argtypes = [ctypes.POINTER(GUID), wt.LPCWSTR, wt.HWND, wt.DWORD]
    setupapi.SetupDiEnumDeviceInterfaces.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.POINTER(GUID), wt.DWORD, ctypes.POINTER(SP_DEVICE_INTERFACE_DATA)]
    setupapi.SetupDiGetDeviceInterfaceDetailW.argtypes = [ctypes.c_void_p, ctypes.POINTER(SP_DEVICE_INTERFACE_DATA), ctypes.c_void_p, wt.DWORD, ctypes.POINTER(wt.DWORD), ctypes.c_void_p]
    setupapi.SetupDiDestroyDeviceInfoList.argtypes = [ctypes.c_void_p]
    kernel32.CreateFileW.restype = ctypes.c_void_p
    kernel32.CreateFileW.argtypes = [wt.LPCWSTR, wt.DWORD, wt.DWORD, ctypes.c_void_p, wt.DWORD, wt.DWORD, ctypes.c_void_p]
    kernel32.CloseHandle.argtypes = [ctypes.c_void_p]
    winusb.WinUsb_Initialize.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)]
    winusb.WinUsb_Free.argtypes = [ctypes.c_void_p]
    winusb.WinUsb_WritePipe.argtypes = [ctypes.c_void_p, ctypes.c_ubyte, ctypes.c_void_p, wt.ULONG, ctypes.POINTER(wt.ULONG), ctypes.c_void_p]
    winusb.WinUsb_ReadPipe.argtypes = [ctypes.c_void_p, ctypes.c_ubyte, ctypes.c_void_p, wt.ULONG, ctypes.POINTER(wt.ULONG), ctypes.c_void_p]
    winusb.WinUsb_SetPipePolicy.argtypes = [ctypes.c_void_p, ctypes.c_ubyte, wt.ULONG, wt.ULONG, ctypes.c_void_p]

    DIGCF_PRESENT = 0x02
    DIGCF_DEVICEINTERFACE = 0x10
    hdev = setupapi.SetupDiGetClassDevsW(ctypes.byref(dap_guid), None, None, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE)
    assert hdev and hdev != ctypes.c_void_p(-1).value, "SetupDiGetClassDevsW failed"

    dev_path = None
    try:
        idx = 0
        while True:
            did = SP_DEVICE_INTERFACE_DATA()
            did.cbSize = ctypes.sizeof(did)
            if not setupapi.SetupDiEnumDeviceInterfaces(hdev, None, ctypes.byref(dap_guid), idx, ctypes.byref(did)):
                break
            req_size = wt.DWORD(0)
            setupapi.SetupDiGetDeviceInterfaceDetailW(hdev, ctypes.byref(did), None, 0, ctypes.byref(req_size), None)
            buf = ctypes.create_string_buffer(req_size.value)
            # cbSize = 8 on 64-bit Windows
            struct.pack_into("<I", buf, 0, 8 if ctypes.sizeof(ctypes.c_void_p) == 8 else 6)
            assert setupapi.SetupDiGetDeviceInterfaceDetailW(hdev, ctypes.byref(did), buf, req_size.value, None, None)
            path = ctypes.wstring_at(ctypes.addressof(buf) + 4)
            print(f"[DAP] Found WinUSB path: {path}")
            if "vid_0403&pid_6010" in path.lower():
                dev_path = path
                break
            idx += 1
    finally:
        setupapi.SetupDiDestroyDeviceInfoList(hdev)

    assert dev_path is not None, "XLink CMSIS-DAP v2 WinUSB interface not found"

    GENERIC_RW = 0x80000000 | 0x40000000
    FILE_SHARE_RW = 0x01 | 0x02
    OPEN_EXISTING = 3
    FILE_FLAG_OVERLAPPED = 0x40000000
    fh = kernel32.CreateFileW(dev_path, GENERIC_RW, FILE_SHARE_RW, None, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, None)
    assert fh and fh != ctypes.c_void_p(-1).value, "CreateFileW failed"

    wh = ctypes.c_void_p()
    assert winusb.WinUsb_Initialize(fh, ctypes.byref(wh)), "WinUsb_Initialize failed"
    try:
        timeout = wt.ULONG(1000)
        PIPE_TRANSFER_TIMEOUT = 0x03
        winusb.WinUsb_SetPipePolicy(wh, 0x05, PIPE_TRANSFER_TIMEOUT, 4, ctypes.byref(timeout))
        winusb.WinUsb_SetPipePolicy(wh, 0x85, PIPE_TRANSFER_TIMEOUT, 4, ctypes.byref(timeout))

        def dap_cmd(req):
            w = wt.ULONG(0)
            assert winusb.WinUsb_WritePipe(wh, 0x05, req, len(req), ctypes.byref(w), None), "WinUsb_WritePipe failed"
            rx = ctypes.create_string_buffer(512)
            r = wt.ULONG(0)
            assert winusb.WinUsb_ReadPipe(wh, 0x85, rx, 512, ctypes.byref(r), None), "WinUsb_ReadPipe failed"
            return rx.raw[:r.value]

        for info_id, label in [(0x01, "Vendor"), (0x02, "Product"), (0x03, "Serial"), (0x04, "FWVer")]:
            resp = dap_cmd(bytes([0x00, info_id]))
            assert resp[0] == 0x00 and resp[1] > 0
            val = resp[2:2 + resp[1]].rstrip(b"\x00").decode("ascii")
            print(f"  [DAP_Info] {label}: {val!r}")

        caps = dap_cmd(bytes([0x00, 0xF0]))
        pcnt = dap_cmd(bytes([0x00, 0xFE]))
        psiz = dap_cmd(bytes([0x00, 0xFF]))
        pkt_sz = struct.unpack_from("<H", psiz, 2)[0]
        print(f"  [DAP_Info] Caps=0x{caps[2]:02X}, PacketCount={pcnt[2]}, PacketSize={pkt_sz}")
        assert caps[2] == 0x01 and pcnt[2] == 8 and pkt_sz == 512

        # DAP_HostStatus (0x01)
        r = dap_cmd(bytes([0x01, 0x00, 0x01]))
        assert r[:2] == b"\x01\x00"
        r = dap_cmd(bytes([0x01, 0x00, 0x00]))
        assert r[:2] == b"\x01\x00"

        # DAP_Delay (0x09): 5000 us
        t0 = time.perf_counter()
        r = dap_cmd(b"\x09" + struct.pack("<H", 5000))
        dt_ms = (time.perf_counter() - t0) * 1000.0
        assert r[:2] == b"\x09\x00" and dt_ms >= 4.0, f"DAP_Delay failed: r={r.hex()} dt={dt_ms:.2f}ms"
        print(f"  [DAP_Delay] 5000us -> {dt_ms:.2f}ms OK")

        # DAP_SWJ_Pins (0x10): read-only (sel=0)
        r = dap_cmd(b"\x10\x00\x00\x00\x00\x00\x00")
        assert r[0] == 0x10
        print(f"  [DAP_SWJ_Pins] read=0x{r[1]:02X} OK")

        # DAP_ExecuteCommands (0x7F): batch 3 commands (DAP_Info(0x04) + DAP_Delay(1000us) + DAP_HostStatus(0,0))
        batch = bytes([0x7F, 0x03, 0x00, 0x04, 0x09, 0xE8, 0x03, 0x01, 0x00, 0x00])
        r = dap_cmd(batch)
        assert r[0] == 0x7F and r[1] == 3, f"DAP_ExecuteCommands mismatch: {r.hex()}"
        print(f"  [DAP_ExecuteCommands] 3 cmds batched -> resp={r.hex()} OK")

        # Unknown command -> 0xFF
        r = dap_cmd(bytes([0xFE]))
        assert r[:1] == b"\xFF"
        print("[PASS] CMSIS-DAP v2 raw WinUSB commands verified")
    finally:
        winusb.WinUsb_Free(wh)
        kernel32.CloseHandle(fh)

def find_ftdi_com_port():
    ports = [p for p in serial.tools.list_ports.comports() if p.vid == 0x0403 and p.pid == 0x6010]
    for p in ports:
        if p.serial_number and "1549C1" in p.serial_number:
            print(f"[UART] Auto-detected PMODMaster FTDI port: {p.device} ({p.description}, SN={p.serial_number})")
            return p.device
    if ports:
        p = ports[0]
        print(f"[UART] Auto-detected FTDI port: {p.device} ({p.description}, SN={p.serial_number})")
        return p.device
    raise RuntimeError("No FTDI 0403:6010 COM port found")

if __name__ == "__main__":
    test_eeprom_and_mpsse()
    test_uart_framing(find_ftdi_com_port())
    test_dap_winusb()
    print("=== ALL MID-PRIORITY HARDWARE TESTS PASSED ===")
