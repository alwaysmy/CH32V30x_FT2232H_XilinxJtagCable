import argparse
import ctypes
import os
import random
import subprocess
import sys
import tempfile
import threading
import time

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


def open_d2xx_by_sn(sn_prefix: str):
    num = ctypes.c_uint32(0)
    assert ftd2xx.FT_CreateDeviceInfoList(ctypes.byref(num)) == 0
    nodes = (FT_DEVICE_LIST_INFO_NODE * num.value)()
    assert ftd2xx.FT_GetDeviceInfoList(nodes, ctypes.byref(num)) == 0
    target_idx = None
    found_sn = None
    for i in range(num.value):
        sn = nodes[i].SerialNumber.decode("ascii", errors="ignore")
        if sn_prefix in sn and sn.endswith("A"):
            target_idx = i
            found_sn = sn
            break
    if target_idx is None:
        for i in range(num.value):
            sn = nodes[i].SerialNumber.decode("ascii", errors="ignore")
            if sn_prefix in sn:
                target_idx = i
                found_sn = sn
                break
    assert target_idx is not None, f"D2XX device matching {sn_prefix!r} not found!"
    h = ctypes.c_void_p()
    assert ftd2xx.FT_Open(target_idx, ctypes.byref(h)) == 0
    assert ftd2xx.FT_ResetDevice(h) == 0
    assert ftd2xx.FT_SetTimeouts(h, 4000, 4000) == 0
    assert ftd2xx.FT_SetLatencyTimer(h, ctypes.c_ubyte(2)) == 0
    assert ftd2xx.FT_SetBitMode(h, ctypes.c_ubyte(0x00), ctypes.c_ubyte(0x00)) == 0
    assert ftd2xx.FT_SetBitMode(h, ctypes.c_ubyte(0x00), ctypes.c_ubyte(0x02)) == 0
    assert ftd2xx.FT_Purge(h, ctypes.c_uint32(3)) == 0
    return h, found_sn


def ft_write(h, data: bytes):
    written = ctypes.c_uint32(0)
    st = ftd2xx.FT_Write(h, data, len(data), ctypes.byref(written))
    assert st == 0 and written.value == len(data), f"FT_Write failed st={st} {written.value}/{len(data)}"


def ft_read_exact(h, n: int) -> bytes:
    out = bytearray()
    while len(out) < n:
        rem = n - len(out)
        buf = ctypes.create_string_buffer(rem)
        got = ctypes.c_uint32(0)
        st = ftd2xx.FT_Read(h, buf, rem, ctypes.byref(got))
        assert st == 0, f"FT_Read failed st={st}"
        if got.value == 0:
            raise TimeoutError(f"FT_Read timeout: got {len(out)}/{n}")
        out.extend(buf.raw[:got.value])
    return bytes(out)


def enter_bypass_shift_dr(h, div: int = 0):
    # Disable div5 (0x8A), set clk div (0x86), set JTAG pins (0x80: TMS=1, TCK=0, TDI=0, dir=0x0B)
    ft_write(h, bytes([0x8A, 0x86, div & 0xFF, (div >> 8) & 0xFF, 0x80, 0x08, 0x0B]))
    # Reset TAP (5 TMS=1) -> RTI(0) -> Sel-DR(1) -> Sel-IR(1) -> Cap-IR(0) -> Shift-IR(0)
    ft_write(h, bytes([0x4B, 5, 0x1F, 0x4B, 3, 0x03]))
    # Shift 16 ones into IR -> both DAP (4b) + XC7Z020 (6b) in BYPASS, Exit1-IR -> Update-IR -> RTI
    ft_write(h, bytes([0x19, 0x01, 0x00, 0xFF, 0xFF, 0x4B, 2, 0x83]))
    # Enter Shift-DR: TMS=1,0,0
    ft_write(h, bytes([0x4B, 2, 0x01]))


def bench_d2xx_jtag(sn_prefix: str, block_size: int = 16384, iters: int = 8):
    h, sn = open_d2xx_by_sn(sn_prefix)
    try:
        enter_bypass_shift_dr(h, div=0)
        rng = random.Random(20261221)
        payload = bytes(rng.getrandbits(8) for _ in range(block_size))
        n_tx = block_size - 1
        cmd_tx = bytes([0x19, n_tx & 0xFF, (n_tx >> 8) & 0xFF]) + payload

        # Warmup + TX-only (0x19) benchmark
        ft_write(h, cmd_tx + bytes([0x87]))
        t0 = time.perf_counter()
        for _ in range(iters):
            ft_write(h, cmd_tx)
        # Sync with 1-byte read + 0x87 so all TX bytes are flushed through SPI1
        ft_write(h, bytes([0x39, 0x00, 0x00, 0x00, 0x87]))
        _ = ft_read_exact(h, 1)
        dt_tx = time.perf_counter() - t0
        tx_kibs = (block_size * iters) / 1024.0 / dt_tx
        tx_kbs = (block_size * iters) / 1000.0 / dt_tx

        # Full-duplex (0x39) on real external BYPASS (2-bit delay, NO 0x84 loopback!)
        tx_fd = payload + b"\x00"
        n_fd = len(tx_fd) - 1
        cmd_fd = bytes([0x39, n_fd & 0xFF, (n_fd >> 8) & 0xFF]) + tx_fd + bytes([0x87])
        tx_int = int.from_bytes(tx_fd, "little")
        mask = (1 << (block_size * 8)) - 1
        expected = tx_int & mask

        # Verify first
        ft_write(h, cmd_fd)
        rx0 = ft_read_exact(h, len(tx_fd))
        rx_int = int.from_bytes(rx0, "little")
        delay_bits = None
        for s in range(0, 8):
            if ((rx_int >> s) & mask) == expected:
                delay_bits = s
                break
        assert delay_bits is not None, f"Real BYPASS 0x39 mismatch! tx[:8]={tx_fd[:8].hex()} rx[:8]={rx0[:8].hex()}"

        t0 = time.perf_counter()
        for _ in range(iters):
            ft_write(h, cmd_fd)
            rx = ft_read_exact(h, len(tx_fd))
            assert len(rx) == len(tx_fd)
        dt_fd = time.perf_counter() - t0
        fd_kibs = (len(tx_fd) * iters) / 1024.0 / dt_fd
        fd_kbs = (len(tx_fd) * iters) / 1000.0 / dt_fd

        print(
            f"[D2XX {sn}] block={block_size//1024}KiB x{iters} (real BYPASS, delay={delay_bits}b): "
            f"TX(0x19)={tx_kibs:.1f} KiB/s ({tx_kbs:.1f} KB/s), "
            f"FD(0x39)={fd_kibs:.1f} KiB/s ({fd_kbs:.1f} KB/s)"
        )
    finally:
        ftd2xx.FT_Close(h)


def bench_xsdb(sn_prefix: str, xsdb_bat: str, freqs_mhz=(6, 10, 15, 30)):
    tcl_lines = [
        "connect",
        f'jtag targets -set -filter {{level == 0 && jtag_cable_serial =~ "*{sn_prefix}*"}}',
        'puts "SELECTED_CABLE=[jtag targets]"',
    ]
    for f in freqs_mhz:
        hz = f * 1000000
        tcl_lines += [
            f"jtag frequency {hz}",
            f'set actual_f [jtag frequency]',
            f'targets -set -filter {{name =~ "*APU*" && jtag_cable_serial =~ "*{sn_prefix}*"}}',
            # Warmup (Zynq-7020 OCM low bank 0x00000000, 4 KiB = 1024 words)
            "mrd -force 0x00000000 1024 > NUL",
            "set t0 [clock microseconds]",
            "for {set i 0} {$i < 5} {incr i} { mrd -force 0x00000000 1024 }",
            "set dt [expr {[clock microseconds] - $t0}]",
            f'set kibs [expr {{(4.0 * 5.0 * 1000000.0) / $dt}}]',
            f'puts [format "XSDB_RESULT req=%dM actual=%s dt_us=%d rate=%.1f KiB/s" {f} $actual_f $dt $kibs]',
        ]
    tcl_lines.append("disconnect")
    with tempfile.NamedTemporaryFile("w", suffix=".tcl", delete=False, encoding="ascii") as tf:
        # Remove "> NUL" (not valid in Tcl) -> just discard return value
        cleaned = "\n".join(line.replace(" > NUL", "") for line in tcl_lines) + "\n"
        tf.write(cleaned)
        tcl_path = tf.name
    try:
        proc = subprocess.run([xsdb_bat, tcl_path], capture_output=True, text=True, timeout=120)
        found_res = False
        for line in proc.stdout.splitlines():
            if "XSDB_RESULT" in line or "Error" in line or "ERROR" in line:
                print(line)
                if "XSDB_RESULT" in line:
                    found_res = True
        if not found_res or proc.returncode != 0:
            print("=== XSDB FULL STDOUT ===")
            print(proc.stdout[-2500:])
            print("=== XSDB FULL STDERR ===")
            print(proc.stderr[-1500:])
        if proc.returncode != 0:
            raise SystemExit(proc.returncode)
    finally:
        if os.path.exists(tcl_path):
            os.remove(tcl_path)


def bench_concurrent_jtag_swd(sn_prefix: str, dap_serial: str, rounds: int = 100):
    from pyocd.core.helpers import ConnectHelper

    err = []
    jtag_done = [0]
    swd_done = [0]

    def jtag_worker():
        h = None
        try:
            h, _ = open_d2xx_by_sn(sn_prefix)
            enter_bypass_shift_dr(h, div=0)
            rng = random.Random(99)
            tx = bytes(rng.getrandbits(8) for _ in range(1024)) + b"\x00"
            n = len(tx) - 1
            cmd = bytes([0x39, n & 0xFF, (n >> 8) & 0xFF]) + tx + bytes([0x87])
            tx_int = int.from_bytes(tx, "little")
            mask = (1 << (1024 * 8)) - 1
            expected = tx_int & mask
            # Detect delay bits once
            ft_write(h, cmd)
            rx0 = ft_read_exact(h, len(tx))
            d = next(s for s in range(8) if ((int.from_bytes(rx0, "little") >> s) & mask) == expected)
            for _ in range(rounds):
                ft_write(h, cmd)
                rx = ft_read_exact(h, len(tx))
                if ((int.from_bytes(rx, "little") >> d) & mask) != expected:
                    raise RuntimeError("JTAG BYPASS bit error during concurrency!")
                jtag_done[0] += 1
        except Exception as e:
            err.append(f"JTAG: {e}")
        finally:
            if h is not None:
                ftd2xx.FT_Close(h)

    def swd_worker():
        try:
            with ConnectHelper.session_with_chosen_probe(
                unique_id=dap_serial,
                options={"frequency": 36_000_000, "connect_mode": "under-reset"},
            ) as sess:
                tgt = sess.target
                tgt.halt()
                rng = random.Random(77)
                buf = bytes(rng.getrandbits(8) for _ in range(1024))
                sram_addr = 0x20000400
                for _ in range(rounds):
                    tgt.write_memory_block8(sram_addr, buf)
                    rb = bytes(tgt.read_memory_block8(sram_addr, len(buf)))
                    if rb != buf:
                        raise RuntimeError("SWD SRAM verify error during concurrency!")
                    swd_done[0] += 1
        except Exception as e:
            err.append(f"SWD: {e}")

    t0 = time.perf_counter()
    t1 = threading.Thread(target=jtag_worker)
    t2 = threading.Thread(target=swd_worker)
    t1.start()
    t2.start()
    t1.join()
    t2.join()
    dt = time.perf_counter() - t0
    if err or jtag_done[0] != rounds or swd_done[0] != rounds:
        print(f"[CONCURRENT FAIL] jtag={jtag_done[0]}/{rounds} swd={swd_done[0]}/{rounds} err={err}")
        raise SystemExit(1)
    print(f"[CONCURRENT PASS] {rounds} rounds JTAG(1KB 0x39 BYPASS) + SWD(1KB STM32G031 SRAM W+R): {dt:.2f} s (0 errors)")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--sn", default="1549C1")
    ap.add_argument("--dap", default="XL1549C1W")
    ap.add_argument("--xsdb", default=r"C:\Xilinx\Vitis\2023.1\bin\xsdb.bat")
    ap.add_argument("--mode", choices=["all", "d2xx", "xsdb", "concurrent"], default="all")
    args = ap.parse_args()

    if args.mode in ("all", "d2xx"):
        bench_d2xx_jtag(args.sn, block_size=16384, iters=16)
        bench_d2xx_jtag(args.sn, block_size=32768, iters=8)
    if args.mode in ("all", "xsdb"):
        bench_xsdb(args.sn, args.xsdb)
    if args.mode in ("all", "concurrent"):
        bench_concurrent_jtag_swd(args.sn, args.dap, rounds=100)


if __name__ == "__main__":
    main()
