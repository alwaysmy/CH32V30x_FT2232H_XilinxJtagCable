"""Live hardware verification for GD32F350_FT2232H_DAP:
1) D2XX MPSSE (71CCCBA) -> Zynq XC7Z010 JTAG IDCODE sweep (1..15 MHz)
2) Concurrent D2XX JTAG (71CCCBA) + WinUSB CMSIS-DAP v2 SWD (GD71CCCBW -> STM32G031)
"""
import ctypes
import struct
import threading
import time
from pyocd.core.helpers import ConnectHelper

ft = ctypes.windll.LoadLibrary("ftd2xx.dll")
FT_OPEN_BY_SERIAL_NUMBER = 1


def open_d2xx_mpsse(serial: bytes):
    h = ctypes.c_void_p()
    st = ft.FT_OpenEx(serial, FT_OPEN_BY_SERIAL_NUMBER, ctypes.byref(h))
    if st != 0:
        raise RuntimeError(f"FT_OpenEx({serial!r}) failed: st={st}")
    ft.FT_ResetDevice(h)
    ft.FT_SetTimeouts(h, 1000, 1000)
    ft.FT_SetLatencyTimer(h, ctypes.c_ubyte(2))
    ft.FT_SetBitMode(h, ctypes.c_ubyte(0x00), ctypes.c_ubyte(0x00))
    time.sleep(0.01)
    ft.FT_SetBitMode(h, ctypes.c_ubyte(0x00), ctypes.c_ubyte(0x02))
    time.sleep(0.01)
    ft.FT_Purge(h, 3)
    return h


def d2xx_write(h, data: bytes):
    written = ctypes.c_ulong(0)
    st = ft.FT_Write(h, data, len(data), ctypes.byref(written))
    if st != 0 or written.value != len(data):
        raise RuntimeError(f"FT_Write failed: st={st}, written={written.value}/{len(data)}")


def d2xx_read(h, count: int) -> bytes:
    buf = ctypes.create_string_buffer(count)
    got = ctypes.c_ulong(0)
    st = ft.FT_Read(h, buf, count, ctypes.byref(got))
    if st != 0:
        raise RuntimeError(f"FT_Read failed: st={st}")
    return buf.raw[:got.value]


def mpsse_sync(h):
    d2xx_write(h, b"\xAA")
    resp = d2xx_read(h, 2)
    if resp != b"\xFA\xAA":
        raise RuntimeError(f"MPSSE sync failed: got {resp.hex()}")


def mpsse_scan_idcodes(h, freq_hz: int, count_words: int = 4):
    # Disable divide-by-5 (60 MHz base): TCK = 30 MHz / (1 + div)
    div = max(0, int(round(30_000_000 / freq_hz)) - 1)
    nbytes = count_words * 4
    # 0x8A: disable div5, 0x97: disable adaptive, 0x8D: disable 3-phase
    # 0x86 divL divH: set clock
    # 0x80 0x08 0x0B: ADBUS0(TCK)=0 OUT, ADBUS1(TDI)=0 OUT, ADBUS2(TDO) IN, ADBUS3(TMS)=1 OUT
    # TMS sequence: 6 clocks TMS=1 (TLR), then 1 clock TMS=0 (RTI), 1 clock TMS=1 (Sel-DR), 2 clocks TMS=0 (Cap-DR, Shift-DR)
    cmd = bytearray([
        0x8A, 0x97, 0x8D,
        0x86, div & 0xFF, (div >> 8) & 0xFF,
        0x80, 0x08, 0x0B,
        0x4B, 0x05, 0x3F,        # 6x TMS=1 -> Test-Logic-Reset
        0x4B, 0x03, 0x02,        # 4 clocks: 0(RTI), 1(Sel-DR), 0(Cap-DR), 0(Shift-DR)
        0x28, (nbytes - 1) & 0xFF, ((nbytes - 1) >> 8) & 0xFF,  # Clock data bytes IN (LSB first, +ve edge)
        0x4B, 0x05, 0x3F,        # Back to TLR
        0x87,                    # Send Immediate
    ])
    d2xx_write(h, bytes(cmd))
    raw = d2xx_read(h, nbytes)
    if len(raw) != nbytes:
        raise RuntimeError(f"Short IDCODE read at {freq_hz} Hz: {len(raw)}/{nbytes} bytes")
    return list(struct.unpack(f"<{count_words}I", raw))


def main():
    print("=== [1] D2XX MPSSE Sync & Zynq XC7Z010 JTAG IDCODE Sweep (71CCCBA) ===")
    h = open_d2xx_mpsse(b"71CCCBA")
    try:
        mpsse_sync(h)
        print("  MPSSE 0xAA sync -> faaa PASS")
        for freq in (1_000_000, 3_000_000, 6_000_000, 12_000_000, 15_000_000):
            ids = mpsse_scan_idcodes(h, freq, 4)
            hex_ids = [f"0x{x:08X}" for x in ids]
            print(f"  TCK {freq/1e6:4.1f} MHz -> {hex_ids}")
    finally:
        ft.FT_Close(h)

    print("\n=== [2] Concurrent JTAG (71CCCBA) + SWD (GD71CCCBW -> STM32G031) ===")
    jtag_ok = 0
    swd_ok = 0
    errors = []
    iters = 20

    def jtag_worker():
        nonlocal jtag_ok
        jh = open_d2xx_mpsse(b"71CCCBA")
        try:
            mpsse_sync(jh)
            baseline = mpsse_scan_idcodes(jh, 6_000_000, 2)
            for k in range(iters):
                ids = mpsse_scan_idcodes(jh, 6_000_000, 2)
                if ids != baseline or ids[0] in (0, 0xFFFFFFFF):
                    errors.append(f"JTAG iter {k} mismatch: {ids} vs {baseline}")
                    return
                jtag_ok += 1
        except Exception as e:
            errors.append(f"JTAG exception: {e}")
        finally:
            ft.FT_Close(jh)

    def swd_worker():
        nonlocal swd_ok
        try:
            with ConnectHelper.session_with_chosen_probe(
                unique_id="GD71CCCBW",
                target_override="cortex_m",
                frequency=4_000_000,
                connect_mode="attach",
                blocking=False,
            ) as sess:
                tgt = sess.target
                for k in range(iters):
                    cpuid = tgt.read32(0xE000ED00)
                    idcode = tgt.read32(0x40015800)
                    if cpuid != 0x410CC601 or idcode != 0x10016466:
                        errors.append(f"SWD iter {k} mismatch: CPUID=0x{cpuid:08X} ID=0x{idcode:08X}")
                        return
                    swd_ok += 1
        except Exception as e:
            errors.append(f"SWD exception: {e}")

    t0 = time.perf_counter()
    tj = threading.Thread(target=jtag_worker)
    ts = threading.Thread(target=swd_worker)
    tj.start()
    ts.start()
    tj.join()
    ts.join()
    dt = time.perf_counter() - t0
    print(f"  Completed in {dt:.2f}s | JTAG {jtag_ok}/{iters} PASS | SWD {swd_ok}/{iters} PASS")
    if errors:
        print("  ERRORS:", errors)
        raise SystemExit(1)
    print("OVERALL: ALL PASS")


if __name__ == "__main__":
    main()
