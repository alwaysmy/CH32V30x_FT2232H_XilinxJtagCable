"""
Non-intrusive USBHS SOF Watchdog diagnostic reader & fault-injection verifier.
Uses official FTDI D2XX FT_ReadEE(0x5A10..0x5A14) / FT_WriteEE(0x5A1F, 0xC1EA).
"""
import argparse
import ctypes
import subprocess
import sys
import time


ftd2xx = ctypes.WinDLL("ftd2xx.dll")
FT_OPEN_BY_SERIAL_NUMBER = 1


def open_sn(sn: str):
    h = ctypes.c_void_p()
    st = ftd2xx.FT_OpenEx(sn.encode("ascii"), FT_OPEN_BY_SERIAL_NUMBER, ctypes.byref(h))
    if st != 0:
        return None
    return h


def close_h(h):
    if h:
        ftd2xx.FT_Close(h)


def read_ee(h, addr: int) -> int:
    val = ctypes.c_uint16(0)
    st = ftd2xx.FT_ReadEE(h, ctypes.c_uint32(addr), ctypes.byref(val))
    if st != 0:
        raise RuntimeError(f"FT_ReadEE(0x{addr:04X}) failed: status={st}")
    return val.value


def write_ee(h, addr: int, val: int):
    st = ftd2xx.FT_WriteEE(h, ctypes.c_uint32(addr), ctypes.c_uint16(val))
    if st != 0:
        raise RuntimeError(f"FT_WriteEE(0x{addr:04X}, 0x{val:04X}) failed: status={st}")


def read_diag(sn: str):
    h = open_sn(sn)
    if not h:
        return None
    try:
        return {
            "wdg_cnt": read_ee(h, 0x5A10),
            "last_frame": read_ee(h, 0x5A11),
            "last_stat": read_ee(h, 0x5A12),
            "budget": read_ee(h, 0x5A13),
            "spi_tmo": read_ee(h, 0x5A14),
        }
    finally:
        close_h(h)


def clear_diag(sn: str):
    h = open_sn(sn)
    if not h:
        raise RuntimeError(f"Cannot open {sn} to clear diag")
    try:
        write_ee(h, 0x5A1F, 0xC1EA)
    finally:
        close_h(h)
    time.sleep(0.1)


def wait_diag_change(sn: str, prev_cnt: int, timeout_s: float = 9.0):
    t0 = time.monotonic()
    while time.monotonic() - t0 < timeout_s:
        try:
            d = read_diag(sn)
            if d is not None and d["wdg_cnt"] != prev_cnt:
                return d, time.monotonic() - t0
        except Exception:
            pass
        time.sleep(0.25)
    return None, time.monotonic() - t0


def inject_freeze(wlink_dev: int):
    r1 = subprocess.run(
        ["wlink", "-d", str(wlink_dev), "--no-detach", "dump", "0x40023400", "16"],
        capture_output=True, text=True, timeout=10,
    )
    r2 = subprocess.run(
        ["wlink", "-d", str(wlink_dev), "resume"],
        capture_output=True, text=True, timeout=10,
    )
    if r1.returncode != 0 or r2.returncode != 0:
        raise RuntimeError(f"wlink inject failed: r1={r1.returncode} {r1.stderr} r2={r2.returncode} {r2.stderr}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sn", default="1549C1A")
    ap.add_argument("--wlink-dev", type=int, default=0)
    ap.add_argument("--mode", choices=["read", "clear", "test-budget"], default="read")
    args = ap.parse_args()

    if args.mode == "read":
        d = read_diag(args.sn)
        print(f"DIAG[{args.sn}]: {d}")
        return 0 if d is not None else 1

    if args.mode == "clear":
        clear_diag(args.sn)
        d = read_diag(args.sn)
        print(f"CLEARED[{args.sn}]: {d}")
        return 0

    # mode == test-budget
    print(f"[0] Initial diag: {read_diag(args.sn)}")
    clear_diag(args.sn)
    d0 = read_diag(args.sn)
    print(f"[1] After clear:  {d0}")
    assert d0 == {"wdg_cnt": 0, "last_frame": 0, "last_stat": 0, "budget": 0, "spi_tmo": 0}, f"Clear failed: {d0}"

    # Wait 1s so device is definitely armed (s_seen_active=1, past 250ms grace)
    time.sleep(1.0)

    print("[2] Fault injection #1 (expect auto-recovery -> cnt=1, budget=1)...")
    inject_freeze(args.wlink_dev)
    d1, dt1 = wait_diag_change(args.sn, 0, timeout_s=10.0)
    print(f"    Recovered in {dt1:.2f}s: {d1}")
    assert d1 is not None and d1["wdg_cnt"] == 1 and d1["budget"] == 1 and d1["last_frame"] != 0 and d1["spi_tmo"] == 0

    time.sleep(1.0)
    print("[3] Fault injection #2 (expect auto-recovery -> cnt=2, budget=2)...")
    inject_freeze(args.wlink_dev)
    d2, dt2 = wait_diag_change(args.sn, 1, timeout_s=10.0)
    print(f"    Recovered in {dt2:.2f}s: {d2}")
    assert d2 is not None and d2["wdg_cnt"] == 2 and d2["budget"] == 2 and d2["last_frame"] != 0 and d2["spi_tmo"] == 0

    time.sleep(1.0)
    print("[4] Fault injection #3 (budget=2 exhausted -> MUST NOT auto-reset within 6.5s)...")
    inject_freeze(args.wlink_dev)
    d3, dt3 = wait_diag_change(args.sn, 2, timeout_s=6.5)
    print(f"    After {dt3:.2f}s wait: d3={d3} (expected None)")
    assert d3 is None, f"Unexpected auto-recovery when budget exhausted: {d3}"

    print("[5] Manual wlink reset to recover from capped freeze...")
    subprocess.run(["wlink", "-d", str(args.wlink_dev), "reset"], check=True, capture_output=True, timeout=10)
    time.sleep(2.5)
    d_post = read_diag(args.sn)
    print(f"    Post manual reset diag: {d_post}")
    assert d_post is not None and d_post["wdg_cnt"] == 2 and d_post["budget"] == 2

    clear_diag(args.sn)
    d_end = read_diag(args.sn)
    print(f"[6] Final clean diag: {d_end}")
    assert d_end == {"wdg_cnt": 0, "last_frame": 0, "last_stat": 0, "budget": 0, "spi_tmo": 0}
    print("ALL USBHS WDG BUDGET & NON-INTRUSIVE DIAG TESTS PASSED!")
    return 0


if __name__ == "__main__":
    sys.exit(main())
