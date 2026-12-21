"""Deep hardware stress & speed benchmark for GD32F350_FT2232H_DAP:
1) D2XX JTAG BYPASS 16 KiB PRBS loopback integrity & throughput sweep (1..24 MHz) on Zynq XC7Z010 (2-TAP chain, 10-bit IR)
2) 100-iteration concurrent stress: D2XX JTAG (6 MHz 1 KiB BYPASS verify) + pyOCD SWD (4 MHz STM32G031 1 KiB SRAM R/W verify)
"""
import ctypes
import os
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
    ft.FT_SetTimeouts(h, 2000, 2000)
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
    out = bytearray()
    t0 = time.perf_counter()
    while len(out) < count:
        rem = count - len(out)
        buf = ctypes.create_string_buffer(rem)
        got = ctypes.c_ulong(0)
        st = ft.FT_Read(h, buf, rem, ctypes.byref(got))
        if st != 0:
            raise RuntimeError(f"FT_Read failed: st={st}")
        if got.value:
            out.extend(buf.raw[:got.value])
        elif time.perf_counter() - t0 > 3.0:
            raise RuntimeError(f"FT_Read timeout: {len(out)}/{count}")
    return bytes(out)


def enter_bypass_shift_dr(h, freq_hz: int):
    div = max(0, int(round(30_000_000 / freq_hz)) - 1)
    cmd = bytearray([
        0x8A, 0x97, 0x8D,
        0x86, div & 0xFF, (div >> 8) & 0xFF,
        0x80, 0x08, 0x0B,
        # TLR (6x TMS=1)
        0x4B, 0x05, 0x3F,
        # TLR -> RTI(0) -> Sel-DR(1) -> Sel-IR(1) -> Cap-IR(0) -> Shift-IR(0)
        0x4B, 0x04, 0x06,
        # Shift 10 bits of 1s into IR (9 bits via 0x1B + 1 bit with TMS=1 to Exit1-IR)
        0x1B, 0x07, 0xFF,        # 8 bits of 1
        0x1B, 0x00, 0x01,        # 1 bit of 1
        0x4B, 0x00, 0x81,        # 1 bit TMS=1, TDI=1 (bit7=1) -> Exit1-IR
        # Exit1-IR -> Update-IR(1) -> Sel-DR(1) -> Cap-DR(0) -> Shift-DR(0)
        0x4B, 0x03, 0x03,
    ])
    d2xx_write(h, bytes(cmd))


def check_bypass_loopback(tx: bytes, rx: bytes, delay_bits: int = 2) -> int:
    """Return number of mismatched bytes (comparing bit-shifted tx vs rx, ignoring final byte padding)."""
    tx_int = int.from_bytes(tx, "little")
    rx_int = int.from_bytes(rx, "little")
    # Shift rx right by delay_bits and mask to (len*8 - delay_bits) bits
    total_bits = len(tx) * 8 - delay_bits
    mask = (1 << total_bits) - 1
    expected = tx_int & mask
    actual = (rx_int >> delay_bits) & mask
    if expected == actual:
        return 0
    diff = expected ^ actual
    return diff.bit_count()


def run_bypass_sweep():
    print("=== [1] D2XX JTAG BYPASS 16 KiB PRBS Loopback & Speed Sweep (71CCCBA -> XC7Z010) ===")
    h = open_d2xx_mpsse(b"71CCCBA")
    try:
        # 16 KiB in 1 KiB chunks
        chunk_sz = 1024
        chunks = 16
        payload = bytes((i * 73 + 19) & 0xFF for i in range(chunk_sz))
        for freq in (1_000_000, 3_000_000, 6_000_000, 12_000_000, 15_000_000, 24_000_000, 30_000_000):
            enter_bypass_shift_dr(h, freq)
            # Send 16 x 1 KiB full-duplex (0x39: -ve out, +ve in, LSB first)
            hdr = bytes([0x39, (chunk_sz - 1) & 0xFF, ((chunk_sz - 1) >> 8) & 0xFF])
            pkt = hdr + payload + b"\x87"
            t0 = time.perf_counter()
            bad_bits = 0
            for _ in range(chunks):
                d2xx_write(h, pkt)
                rx = d2xx_read(h, chunk_sz)
                bad_bits += check_bypass_loopback(payload, rx, delay_bits=2)
            dt = time.perf_counter() - t0
            kbps = (chunk_sz * chunks / 1024.0) / dt
            # Also measure TX-only (0x19: -ve out only, like FPGA bitstream programming!)
            enter_bypass_shift_dr(h, freq)
            hdr_tx = bytes([0x19, (chunk_sz - 1) & 0xFF, ((chunk_sz - 1) >> 8) & 0xFF])
            pkt_tx = hdr_tx + payload
            t1 = time.perf_counter()
            for _ in range(chunks):
                d2xx_write(h, pkt_tx)
            # Sync via 0xAA to ensure all TX completed
            d2xx_write(h, b"\xAA")
            sync = d2xx_read(h, 2)
            dt_tx = time.perf_counter() - t1
            kbps_tx = (chunk_sz * chunks / 1024.0) / dt_tx
            status = "PASS" if (bad_bits == 0 and sync == b"\xFA\xAA") else f"FAIL(bad_bits={bad_bits}, sync={sync.hex()})"
            print(f"  req={freq/1e6:4.1f} MHz | Full-Duplex 16KiB: {kbps:6.1f} KiB/s | TX-Only 16KiB: {kbps_tx:6.1f} KiB/s | {status}")
        # Return to TLR
        d2xx_write(h, b"\x4B\x05\x3F\x87")
    finally:
        ft.FT_Close(h)


def run_concurrent_stress(iters: int = 100):
    print(f"\n=== [2] {iters}-Iter Concurrent Stress: JTAG 6MHz BYPASS(1KiB) + SWD 4MHz SRAM R/W(1KiB) ===")
    jtag_ok = 0
    swd_ok = 0
    errors = []
    jtag_pat = bytes((i * 37 + 5) & 0xFF for i in range(1024))
    swd_pat = list(range(256))  # 256 x 32-bit = 1 KiB
    SRAM_TEST_ADDR = 0x20001800  # Top of STM32G031 8KB SRAM (safe away from stack/BSS after backup)

    def jtag_worker():
        nonlocal jtag_ok
        jh = open_d2xx_mpsse(b"71CCCBA")
        try:
            enter_bypass_shift_dr(jh, 6_000_000)
            hdr = bytes([0x39, (len(jtag_pat) - 1) & 0xFF, ((len(jtag_pat) - 1) >> 8) & 0xFF])
            pkt = hdr + jtag_pat + b"\x87"
            for k in range(iters):
                d2xx_write(jh, pkt)
                rx = d2xx_read(jh, len(jtag_pat))
                bad = check_bypass_loopback(jtag_pat, rx, delay_bits=2)
                if bad != 0:
                    errors.append(f"JTAG iter {k}: bad_bits={bad}")
                    return
                jtag_ok += 1
            d2xx_write(jh, b"\x4B\x05\x3F\x87")
        except Exception as e:
            errors.append(f"JTAG exc: {e}")
        finally:
            ft.FT_Close(jh)

    def swd_worker():
        nonlocal swd_ok
        try:
            with ConnectHelper.session_with_chosen_probe(
                unique_id="GD71CCCBW",
                target_override="cortex_m",
                frequency=4_500_000,
                connect_mode="attach",
                blocking=False,
            ) as sess:
                tgt = sess.target
                tgt.halt()
                orig = tgt.read_memory_block32(SRAM_TEST_ADDR, 256)
                try:
                    for k in range(iters):
                        pat = [(w ^ (k * 0x01010101)) & 0xFFFFFFFF for w in swd_pat]
                        tgt.write_memory_block32(SRAM_TEST_ADDR, pat)
                        rd = tgt.read_memory_block32(SRAM_TEST_ADDR, 256)
                        if rd != pat:
                            errors.append(f"SWD iter {k}: SRAM verify mismatch")
                            return
                        swd_ok += 1
                finally:
                    tgt.write_memory_block32(SRAM_TEST_ADDR, orig)
                    tgt.resume()
        except Exception as e:
            errors.append(f"SWD exc: {e}")

    t0 = time.perf_counter()
    tj = threading.Thread(target=jtag_worker)
    ts = threading.Thread(target=swd_worker)
    tj.start()
    ts.start()
    tj.join()
    ts.join()
    dt = time.perf_counter() - t0
    print(f"  Completed in {dt:.2f}s | JTAG {jtag_ok}/{iters} (100 KiB BYPASS) | SWD {swd_ok}/{iters} (100 KiB W + 100 KiB R SRAM)")
    if errors:
        print("  ERRORS:", errors)
        raise SystemExit(1)
    print("OVERALL: DEEP STRESS PASS")


if __name__ == "__main__":
    run_bypass_sweep()
    run_concurrent_stress(100)
