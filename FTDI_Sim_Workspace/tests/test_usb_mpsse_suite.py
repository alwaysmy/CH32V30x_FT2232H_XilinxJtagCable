import ctypes
import sys
import time
import random

TARGET_SN = b"2026040501"

ftd2xx = ctypes.WinDLL("ftd2xx.dll")

class FT_DEVICE_LIST_INFO_NODE(ctypes.Structure):
    _fields_ = [
        ("Flags", ctypes.c_uint32),
        ("Type", ctypes.c_uint32),
        ("ID", ctypes.c_uint32),
        ("LocId", ctypes.c_uint32),
        ("SerialNumber", ctypes.c_char * 16),
        ("Description", ctypes.c_char * 64),
        ("ftHandle", ctypes.c_void_p),
    ]

def open_target():
    num = ctypes.c_uint32(0)
    assert ftd2xx.FT_CreateDeviceInfoList(ctypes.byref(num)) == 0
    nodes = (FT_DEVICE_LIST_INFO_NODE * num.value)()
    assert ftd2xx.FT_GetDeviceInfoList(nodes, ctypes.byref(num)) == 0
    target_idx = None
    print(f"[T-USB-01] Enumerated {num.value} FTDI devices:")
    for i in range(num.value):
        sn = nodes[i].SerialNumber
        desc = nodes[i].Description
        print(f"  [{i}] SN={sn!r} Loc=0x{nodes[i].LocId:x} ID=0x{nodes[i].ID:08x} Desc={desc!r}")
        if sn in (TARGET_SN, TARGET_SN + b"A", b"012345A") or (
            nodes[i].ID == 0x04036010 and sn.endswith(b"A") and desc.startswith(b"rev1a_22")
        ):
            target_idx = i
    assert target_idx is not None, f"Target SN {TARGET_SN!r} not found!"
    handle = ctypes.c_void_p()
    st = ftd2xx.FT_Open(target_idx, ctypes.byref(handle))
    assert st == 0, f"FT_Open({target_idx}) failed: {st}"
    assert ftd2xx.FT_ResetDevice(handle) == 0
    assert ftd2xx.FT_SetTimeouts(handle, 2000, 2000) == 0
    assert ftd2xx.FT_SetLatencyTimer(handle, ctypes.c_ubyte(2)) == 0
    assert ftd2xx.FT_SetBitMode(handle, ctypes.c_ubyte(0x00), ctypes.c_ubyte(0x00)) == 0
    assert ftd2xx.FT_SetBitMode(handle, ctypes.c_ubyte(0x00), ctypes.c_ubyte(0x02)) == 0
    assert ftd2xx.FT_Purge(handle, ctypes.c_uint32(3)) == 0
    return handle

def ft_write(h, data: bytes):
    written = ctypes.c_uint32(0)
    st = ftd2xx.FT_Write(h, data, len(data), ctypes.byref(written))
    assert st == 0 and written.value == len(data), f"FT_Write failed: st={st} {written.value}/{len(data)}"

def ft_read(h, n: int) -> bytes:
    buf = ctypes.create_string_buffer(n)
    read = ctypes.c_uint32(0)
    st = ftd2xx.FT_Read(h, buf, n, ctypes.byref(read))
    assert st == 0, f"FT_Read failed: st={st}"
    return buf.raw[:read.value]

def test_bad_cmds(h):
    for cmd in (0xAA, 0xAB, 0x00):
        ft_write(h, bytes([cmd, 0x87]))
        resp = ft_read(h, 2)
        assert resp == bytes([0xFA, cmd]), f"Bad cmd 0x{cmd:02X} expected FA {cmd:02X}, got {resp.hex()}"
    print("[PASS] T-USB-05: Bad command sync (0xAA, 0xAB, 0x00)")

def test_exact_512_boundary(h):
    for total in (512, 1024, 2048):
        # Fill with (total - 3) NOP-like 0x85 (loopback disable), then 0xAA, 0x87
        pkt = bytes([0x85] * (total - 2) + [0xAA, 0x87])
        assert len(pkt) == total
        ft_write(h, pkt)
        resp = ft_read(h, 2)
        assert resp == b"\xfa\xaa", f"Exact {total}B packet failed: got {resp.hex()}"
    print("[PASS] T-USB-02: Exact 512B/1024B/2048B OUT packet + 0x87 boundary")

def test_loopback(h):
    # Enable loopback (0x84), set div=0 (30MHz mode via 0x8A + 0x86 0 0)
    ft_write(h, bytes([0x8A, 0x86, 0x00, 0x00, 0x84]))
    rng = random.Random(20260405)
    for opcode, name in ((0x39, "LSB_RW"), (0x31, "MSB_RW")):
        for length in (1, 64, 510, 512, 1024, 4096):
            payload = bytes(rng.getrandbits(8) for _ in range(length))
            n = length - 1
            cmd = bytes([opcode, n & 0xFF, (n >> 8) & 0xFF]) + payload + bytes([0x87])
            ft_write(h, cmd)
            resp = ft_read(h, length)
            assert resp == payload, f"Loopback {name} len={length} mismatch: got {len(resp)}B"
    # Bit-level loopback (LSB 0x3B, 5 bits: 0b00010101 -> returned in top 5 bits shifted right? Wait: 5 bits LSB shifted into bit7 -> bits [7:3])
    ft_write(h, bytes([0x3B, 4, 0x15, 0x87]))
    resp = ft_read(h, 1)
    assert (resp[0] >> 3) == 0x15, f"Bit loopback 0x3B mismatch: got 0x{resp[0]:02x}"
    # Disable loopback (0x85)
    ft_write(h, bytes([0x85]))
    print("[PASS] T-USB-06: Internal loopback 0x84/0x85 (LSB/MSB 1B..4096B + bit-level)")

def test_gpio_shadow(h):
    # Reset low byte to standard JTAG (TCK=0,TDI=0,TDO=in,TMS=1, high nibble input dir=0x0B)
    ft_write(h, bytes([0x80, 0x08, 0x0B, 0x81, 0x87]))
    r = ft_read(h, 1)[0]
    assert (r & 0xF0) == 0xD0, f"Default ADBUS compat mask expected 0xD0, got 0x{r:02x}"
    # Drive ADBUS[7:4] = 0x50 with dir = 0xFB -> should read back 0x50 on high nibble
    ft_write(h, bytes([0x80, 0x58, 0xFB, 0x81, 0x87]))
    r = ft_read(h, 1)[0]
    assert (r & 0xF0) == 0x50, f"ADBUS output shadow expected 0x50, got 0x{r:02x}"
    # Restore ADBUS high nibble to input (dir=0x0B) -> back to 0xD0
    ft_write(h, bytes([0x80, 0x08, 0x0B, 0x81, 0x87]))
    r = ft_read(h, 1)[0]
    assert (r & 0xF0) == 0xD0, f"ADBUS restored input expected 0xD0, got 0x{r:02x}"
    # Test ACBUS (0x82/0x83): default 0xFF, drive 0xA5 with dir=0xFF -> read 0xA5, restore dir=0x00 -> 0xFF
    ft_write(h, bytes([0x83, 0x87]))
    assert ft_read(h, 1)[0] == 0xFF
    ft_write(h, bytes([0x82, 0xA5, 0xFF, 0x83, 0x87]))
    r = ft_read(h, 1)[0]
    assert r == 0xA5, f"ACBUS output shadow expected 0xA5, got 0x{r:02x}"
    ft_write(h, bytes([0x82, 0x00, 0x00, 0x83, 0x87]))
    assert ft_read(h, 1)[0] == 0xFF
    print("[PASS] T-USB-07: GPIO 0x80-0x83 shadow registers & Vivado 0xD0/0xFF compat mask")

def test_latency_timer_no_0x87(h):
    # Efinity-style: send 0xAA WITHOUT 0x87; must still return via Latency Timer!
    t0 = time.perf_counter()
    ft_write(h, bytes([0xAA]))
    resp = ft_read(h, 2)
    dt_ms = (time.perf_counter() - t0) * 1000.0
    assert resp == b"\xfa\xaa", f"Latency timer without 0x87 failed: got {resp.hex()}"
    print(f"[PASS] T-USB-08: Latency timer flush without 0x87 ({dt_ms:.1f} ms)")

def test_clock_and_param_cmds(h):
    # Test 0x8E (1 param), 0x8F (2 params), 0x9C (2 params), 0x9D (2 params), 0x9E (2 params) + 0xAA 0x87
    seq = bytes([
        0x8E, 0x07,
        0x8F, 0x01, 0x00,
        0x9C, 0x01, 0x00,
        0x9D, 0x01, 0x00,
        0x9E, 0x00, 0x00,
        0xAA, 0x87
    ])
    ft_write(h, seq)
    resp = ft_read(h, 2)
    assert resp == b"\xfa\xaa", f"Clock/param cmds desynced: got {resp.hex()}"
    print("[PASS] T-USB-09: 0x8E/0x8F/0x9C/0x9D/0x9E parameter consumption & sync")

def test_reset_recovery(h):
    for _ in range(3):
        assert ftd2xx.FT_ResetDevice(h) == 0
        assert ftd2xx.FT_Purge(h, ctypes.c_uint32(3)) == 0
        assert ftd2xx.FT_SetBitMode(h, ctypes.c_ubyte(0x00), ctypes.c_ubyte(0x00)) == 0
        assert ftd2xx.FT_SetBitMode(h, ctypes.c_ubyte(0x00), ctypes.c_ubyte(0x02)) == 0
        ft_write(h, bytes([0xAA, 0x87]))
        resp = ft_read(h, 2)
        assert resp == b"\xfa\xaa", f"Post-reset sync failed: {resp.hex()}"
    print("[PASS] T-USB-03: Repeated SIO_RESET / Purge / BitMode recovery")

def main():
    h = open_target()
    try:
        test_bad_cmds(h)
        test_exact_512_boundary(h)
        test_loopback(h)
        test_gpio_shadow(h)
        test_latency_timer_no_0x87(h)
        test_clock_and_param_cmds(h)
        test_reset_recovery(h)
        print("ALL USB/MPSSE TESTS PASSED!")
    finally:
        ftd2xx.FT_Close(h)

if __name__ == "__main__":
    main()
