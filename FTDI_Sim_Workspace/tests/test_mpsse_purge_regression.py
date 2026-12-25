import ctypes
import sys
import time
import random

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

def open_target(target_sn: bytes | None = None):
    num = ctypes.c_uint32(0)
    assert ftd2xx.FT_CreateDeviceInfoList(ctypes.byref(num)) == 0
    nodes = (FT_DEVICE_LIST_INFO_NODE * num.value)()
    assert ftd2xx.FT_GetDeviceInfoList(nodes, ctypes.byref(num)) == 0
    target_idx = None
    for i in range(num.value):
        sn = nodes[i].SerialNumber
        desc = nodes[i].Description
        if target_sn:
            if sn == target_sn:
                target_idx = i
                break
        elif nodes[i].ID == 0x04036010 and sn.endswith(b"A") and (desc.startswith(b"rev1a_22") or b"XLink" in desc):
            target_idx = i
            break
    assert target_idx is not None, "Target XLink Channel A not found!"
    print(f"Opened [{target_idx}] SN={nodes[target_idx].SerialNumber.decode()} Desc={nodes[target_idx].Description.decode()}")
    h = ctypes.c_void_p()
    assert ftd2xx.FT_Open(target_idx, ctypes.byref(h)) == 0
    assert ftd2xx.FT_ResetDevice(h) == 0
    assert ftd2xx.FT_SetTimeouts(h, 2000, 2000) == 0
    assert ftd2xx.FT_SetLatencyTimer(h, ctypes.c_ubyte(2)) == 0
    assert ftd2xx.FT_SetBitMode(h, ctypes.c_ubyte(0x00), ctypes.c_ubyte(0x00)) == 0
    assert ftd2xx.FT_SetBitMode(h, ctypes.c_ubyte(0x00), ctypes.c_ubyte(0x02)) == 0
    assert ftd2xx.FT_Purge(h, ctypes.c_uint32(3)) == 0
    return h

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

def sync_aa(h):
    ft_write(h, b"\xAA\x87")
    resp = ft_read(h, 2)
    assert resp == b"\xFA\xAA", f"Sync 0xAA failed: got {resp.hex()}"

def measure_0x19_mbps(h, total_bytes: int, chunk_bytes: int = 4096) -> float:
    payload = bytes([0x19, (chunk_bytes - 1) & 0xFF, ((chunk_bytes - 1) >> 8) & 0xFF]) + (b"\x5A" * chunk_bytes)
    n_chunks = total_bytes // chunk_bytes
    t0 = time.perf_counter()
    for _ in range(n_chunks):
        ft_write(h, payload)
    sync_aa(h)
    dt = time.perf_counter() - t0
    return (n_chunks * chunk_bytes * 8.0) / dt / 1e6

def main():
    sn = sys.argv[1].encode() if len(sys.argv) > 1 else None
    h = open_target(sn)
    try:
        # 1. 0x8A + 0x86 0x00 0x00 (30 MHz) -> sync -> FT_Purge(3) -> 0x19 should stay ~33.7 Mbps
        ft_write(h, bytes([0x8A, 0x86, 0x00, 0x00, 0x85]))
        sync_aa(h)
        assert ftd2xx.FT_Purge(h, ctypes.c_uint32(3)) == 0
        mbps_30 = measure_0x19_mbps(h, 512 * 1024, 4096)
        print(f"[T1] 30MHz after FT_Purge(3): {mbps_30:.2f} Mbps (expect > 20 Mbps, ~33.7 Mbps)")
        assert mbps_30 > 20.0, f"T1 FAIL: 30MHz dropped to {mbps_30:.2f} Mbps after FT_Purge(3)!"

        # 2. 0x8A + 0x86 0x1D 0x00 (1 MHz) -> sync -> FT_Purge(3) -> 0x19 should stay ~1.12 Mbps
        ft_write(h, bytes([0x8A, 0x86, 0x1D, 0x00, 0x85]))
        sync_aa(h)
        assert ftd2xx.FT_Purge(h, ctypes.c_uint32(3)) == 0
        mbps_1 = measure_0x19_mbps(h, 32 * 1024, 4096)
        print(f"[T2]  1MHz after FT_Purge(3): {mbps_1:.2f} Mbps (expect 0.90..1.35 Mbps, ~1.12 Mbps)")
        assert 0.90 <= mbps_1 <= 1.35, f"T2 FAIL: 1MHz unexpected {mbps_1:.2f} Mbps after FT_Purge(3)!"

        # 3. 0x80 0x58 0xFB / 0x82 0xA5 0xFF -> sync -> FT_Purge(3) -> 0x81 / 0x83 keeps 0x5x / 0xA5
        ft_write(h, bytes([0x80, 0x58, 0xFB, 0x82, 0xA5, 0xFF]))
        sync_aa(h)
        assert ftd2xx.FT_Purge(h, ctypes.c_uint32(3)) == 0
        ft_write(h, bytes([0x81, 0x83, 0x87]))
        gpio_rd = ft_read(h, 2)
        assert len(gpio_rd) == 2, f"T3 FAIL: short read {gpio_rd.hex()}"
        adbus, acbus = gpio_rd[0], gpio_rd[1]
        print(f"[T3] GPIO after FT_Purge(3): ADBUS=0x{adbus:02X} (expect 0x5x), ACBUS=0x{acbus:02X} (expect 0xA5)")
        assert (adbus & 0xF0) == 0x50 and (adbus & 0x0B) == 0x08, f"T3 FAIL: ADBUS=0x{adbus:02X}"
        assert acbus == 0xA5, f"T3 FAIL: ACBUS=0x{acbus:02X}"

        # 4. 0x84 loopback -> sync -> FT_Purge(3) -> 0x39 still loops back
        ft_write(h, bytes([0x8A, 0x86, 0x00, 0x00, 0x84]))
        sync_aa(h)
        assert ftd2xx.FT_Purge(h, ctypes.c_uint32(3)) == 0
        rng = random.Random(20261226)
        tx = bytes(rng.getrandbits(8) for _ in range(256))
        ft_write(h, bytes([0x39, 0xFF, 0x00]) + tx + b"\x87")
        rx = ft_read(h, 256)
        assert rx == tx, f"T4 FAIL: loopback mismatch after FT_Purge(3) ({len(rx)}B)"
        print("[T4] Loopback 0x84 + 0x39 (256B) after FT_Purge(3): PASS")

        # 5. FT_ResetDevice (SIO_RESET wValue=0) still fully resets clock/GPIO/loopback
        assert ftd2xx.FT_ResetDevice(h) == 0
        sync_aa(h)
        ft_write(h, bytes([0x81, 0x83, 0x87]))
        gpio_rst = ft_read(h, 2)
        assert len(gpio_rst) == 2
        mbps_rst = measure_0x19_mbps(h, 128 * 1024, 4096)
        # Also verify loopback is disabled: send alternating pattern (0xAA/0x55) via 0x39;
        # without loopback, TDO is idle (all 0xFF or all 0x00), never matching random pattern
        ft_write(h, bytes([0x39, 0x1F, 0x00]) + tx[:32] + b"\x87")
        rx_rst = ft_read(h, 32)
        print(f"[T5] After FT_ResetDevice: ADBUS=0x{gpio_rst[0]:02X}, ACBUS=0x{gpio_rst[1]:02X}, speed={mbps_rst:.2f} Mbps, lb_match={rx_rst == tx[:32]}")
        assert (gpio_rst[0] & 0xF0) != 0x50 and gpio_rst[1] == 0xFF, f"T5 FAIL: GPIO not reset ({gpio_rst.hex()})"
        assert 6.0 <= mbps_rst <= 11.0, f"T5 FAIL: clock not reset to default (~8.85 Mbps), got {mbps_rst:.2f} Mbps"
        assert rx_rst != tx[:32], "T5 FAIL: loopback still enabled after FT_ResetDevice!"

        # 6. Rapid back-to-back FT_Purge(TX) immediately followed by 0xAA 0x87 (zero delay)
        for _ in range(20):
            assert ftd2xx.FT_Purge(h, ctypes.c_uint32(2)) == 0
            sync_aa(h)
        print("[T6] Rapid 20x FT_Purge(TX) + immediate 0xAA 0x87: PASS")

        # 7. ADBUS0..3 set to input (0x80 0x00 0x00) -> FT_ResetDevice -> verify physical direction restored
        ft_write(h, bytes([0x80, 0x00, 0x00]))
        sync_aa(h)
        assert ftd2xx.FT_ResetDevice(h) == 0
        sync_aa(h)
        ft_write(h, bytes([0x81, 0x87]))
        adbus_after = ft_read(h, 1)[0]
        print(f"[T7] After 0x80(0,0) + FT_ResetDevice: ADBUS=0x{adbus_after:02X} (expect low nibble bit3/1/0 high = 0x0B)")
        assert (adbus_after & 0x0B) == 0x0B, f"T7 FAIL: ADBUS0..3 not restored: 0x{adbus_after:02X}"

        # 8. Ultra-low-frequency delay u32 check: 0x8B + 0x86 0x0C 0x42 (~355 Hz, old u16 truncated 65536 -> 0)
        ft_write(h, bytes([0x8B, 0x86, 0x0C, 0x42]))
        sync_aa(h)
        t0 = time.perf_counter()
        ft_write(h, bytes([0x19, 0x03, 0x00, 0x55, 0xAA, 0x55, 0xAA, 0xAA, 0x87]))  # 4 bytes = 32 bits @ ~355 Hz -> ~90 ms
        resp = ft_read(h, 2)
        dt_ms = (time.perf_counter() - t0) * 1000.0
        assert resp == b"\xFA\xAA", f"T8 FAIL: sync failed {resp.hex()}"
        print(f"[T8] Ultra-low-freq (~355 Hz) 32-bit 0x19 took {dt_ms:.1f} ms (expect > 40 ms, no u16 wrap)")
        assert dt_ms > 40.0, f"T8 FAIL: u16 wraparound suspected, took only {dt_ms:.1f} ms!"

        # 9. Rapid 10x FT_ResetDevice + immediate 0xAA 0x87 (verifies safe RESET_SIO without dropping post-Reset OUT)
        for _ in range(10):
            assert ftd2xx.FT_ResetDevice(h) == 0
            sync_aa(h)
        print("[T9] Rapid 10x FT_ResetDevice + immediate 0xAA 0x87: PASS")

        # 10. Speed regression matrix (0x19 write-only & 0x39 loopback RW)
        ft_write(h, bytes([0x8A, 0x86, 0x00, 0x00, 0x85]))
        sync_aa(h)
        spd_30_19 = measure_0x19_mbps(h, 1024 * 1024, 4096)

        ft_write(h, bytes([0x8A, 0x86, 0x01, 0x00, 0x85]))  # 15 MHz
        sync_aa(h)
        spd_15_19 = measure_0x19_mbps(h, 512 * 1024, 4096)

        ft_write(h, bytes([0x8A, 0x86, 0x04, 0x00, 0x85]))  # 6 MHz
        sync_aa(h)
        spd_6_19 = measure_0x19_mbps(h, 256 * 1024, 4096)

        # 0x39 normal hardware SPI1 full-duplex RW throughput at 30 MHz (512 KB in 4KB chunks)
        ft_write(h, bytes([0x8A, 0x86, 0x00, 0x00, 0x85]))
        sync_aa(h)
        blk = bytes((i & 0xFF) for i in range(4096))
        cmd39 = bytes([0x39, 0xFF, 0x0F]) + blk + b"\x87"
        t0 = time.perf_counter()
        for _ in range(128):
            ft_write(h, cmd39)
            r = ft_read(h, 4096)
            assert len(r) == 4096, f"T10 FAIL: 0x39 short read {len(r)}B"
        dt_39 = time.perf_counter() - t0
        spd_30_39 = (128 * 4096 * 8.0) / dt_39 / 1e6

        print(f"[T10] Speed Regression: 30MHz 0x19={spd_30_19:.2f} Mbps | 15MHz 0x19={spd_15_19:.2f} Mbps | 6MHz 0x19={spd_6_19:.2f} Mbps | 30MHz 0x39(SPI)={spd_30_39:.2f} Mbps")
        assert spd_30_19 > 28.0, f"T10 FAIL: 30MHz 0x19 regressed ({spd_30_19:.2f} Mbps)"
        assert spd_15_19 > 14.0, f"T10 FAIL: 15MHz 0x19 regressed ({spd_15_19:.2f} Mbps)"
        assert spd_6_19  > 7.0,  f"T10 FAIL: 6MHz 0x19 regressed ({spd_6_19:.2f} Mbps)"
        assert spd_30_39 > 15.0, f"T10 FAIL: 30MHz 0x39(SPI) regressed ({spd_30_39:.2f} Mbps)"

        print("=== ALL 10 PURGE + AUDIT + SPEED REGRESSION TESTS PASSED ===")
    finally:
        ftd2xx.FT_Close(h)

if __name__ == "__main__":
    main()
