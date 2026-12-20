#!/usr/bin/env python3
"""
AG32VF303 SWD speed benchmark (10 MHz HSI vs 200 MHz PLL) supporting both
XLink CMSIS-DAP v2 and commercial DAPLink probes.
"""

import argparse
import os
import re
import subprocess
import sys
import tempfile
import time
from pathlib import Path

PIO_PKGS = Path(r"D:\MyPrograms\InstalledProgram\AgRV_pio\AgRV_pio\packages")
OOCD = PIO_PKGS / "tool-agrv_openocd" / "bin" / "openocd.exe"
SCRIPTS = PIO_PKGS / "tool-agrv_openocd" / "share" / "openocd" / "scripts"
LOGIC_PIO = PIO_PKGS / "tool-agrv_logic" / "pio"
AGRV_CFG = LOGIC_PIO / "agrv2k.cfg"


def run_oocd(serial: str, speed_khz: int, cmds: str) -> subprocess.CompletedProcess:
    init_cmd = (
        f"set ADAPTER cmsis-dap; set ADAPTER_SERIAL {serial}; "
        f"set TRANSPORT swd; set ADAPTER_SPEED {speed_khz}"
    )
    return subprocess.run(
        [str(OOCD), "-s", str(SCRIPTS), "-c", init_cmd, "-f", str(AGRV_CFG), "-c", cmds],
        cwd=str(LOGIC_PIO),
        capture_output=True,
        text=True,
    )


def do_info(serial: str, speed_khz: int) -> None:
    cmds = (
        "halt; "
        "set devid [mrw 0x03000100]; set clk [mrw 0x0300000C]; "
        "echo [format {DEVID=0x%08x CLK_CNTL=0x%08x} $devid $clk]; "
        "check_logic; resume; exit"
    )
    r = run_oocd(serial, speed_khz, cmds)
    out = r.stdout + "\n" + r.stderr
    for line in out.splitlines():
        if any(k in line for k in ("CMSIS-DAP:", "clock speed", "DPIDR", "DEVID=", "CLK_CNTL=", "Checking logic", "Error", "Warn")):
            print(" ", line)
    print(f"  RC={r.returncode}")


def do_sweep(serial: str, speeds: list[int], size_kb: int = 64) -> None:
    data = bytes(((i * 37 + 0x5A) & 0xFF) for i in range(size_kb * 1024))
    with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as tf:
        tf.write(data)
        bin_path = tf.name
    try:
        bin_posix = bin_path.replace("\\", "/")
        print(f"=== SWD Speed Sweep ({size_kb} KiB SRAM write + verify) ===")
        for spd in speeds:
            cmds = (
                "halt; "
                "set clk [mrw 0x0300000C]; "
                "echo [format {CLK_CNTL=0x%08x} $clk]; "
                "set t0 [clock milliseconds]; "
                f"load_image {{{bin_posix}}} 0x20004000 bin; "
                "set t1 [clock milliseconds]; "
                f"verify_image {{{bin_posix}}} 0x20004000 bin; "
                "set t2 [clock milliseconds]; "
                "echo [format {TIMING_MS wr=%d vfy=%d} [expr {$t1-$t0}] [expr {$t2-$t1}]]; "
                "resume; shutdown"
            )
            r = run_oocd(serial, spd, cmds)
            out = r.stdout + "\n" + r.stderr
            ok = (r.returncode == 0) and ("TIMING_MS" in out) and ("Error" not in out)
            clk_m = re.search(r"CLK_CNTL=(0x[0-9a-fA-F]+)", out)
            tm = re.search(r"TIMING_MS wr=(\d+) vfy=(\d+)", out)
            clk_s = clk_m.group(1) if clk_m else "?"
            if ok and tm:
                wr_ms, vfy_ms = max(1, int(tm.group(1))), max(1, int(tm.group(2)))
                wr_kbs = size_kb * 1000.0 / wr_ms
                vfy_kbs = size_kb * 1000.0 / vfy_ms
                rates = f"wr={wr_kbs:6.1f} KiB/s ({wr_ms} ms) | vfy={vfy_kbs:6.1f} KiB/s ({vfy_ms} ms)"
            else:
                err_lines = [l.strip() for l in out.splitlines() if "Error" in l or "JUNK" in l]
                rates = err_lines[0] if err_lines else f"RC={r.returncode}"
            print(f"  {spd:6d} kHz | {'PASS' if ok else 'FAIL'} | CLK={clk_s} | {rates}")
    finally:
        if os.path.exists(bin_path):
            os.remove(bin_path)


def do_flash_pll(serial: str, speed_khz: int, bench_dir: Path) -> None:
    mcu_bin = (bench_dir / ".pio" / "build" / "release" / "ag32vf303_pll_test.bin").resolve()
    logic_bin = (bench_dir / ".pio" / "logic" / "pll_test.bin").resolve()
    if not mcu_bin.exists() or not logic_bin.exists():
        raise FileNotFoundError(f"Missing build artifacts: {mcu_bin} / {logic_bin}")
    mcu_posix = str(mcu_bin).replace("\\", "/")
    logic_posix = str(logic_bin).replace("\\", "/")
    # Flash compressed logic to 0x80034000 via agrv flash_logic (or direct flash write + option)
    # Use platformio's openocd logic command or flash write_image
    cmds = (
        "halt; "
        f"flash write_image erase {{{mcu_posix}}} 0x80000000 bin; "
        f"verify_image {{{mcu_posix}}} 0x80000000 bin; "
        "reset run; exit"
    )
    r = run_oocd(serial, speed_khz, cmds)
    print(r.stdout)
    print(r.stderr)
    print(f"MCU flash RC={r.returncode}")


def do_flash_bench(serial: str, speed_khz: int, size_kb: int = 16) -> None:
    data = bytes(((i * 73 + 0xA5) & 0xFF) for i in range(size_kb * 1024))
    with tempfile.NamedTemporaryFile(suffix=".bin", delete=False) as tf:
        tf.write(data)
        bin_path = tf.name
    try:
        bin_posix = bin_path.replace("\\", "/")
        cmds = (
            "halt; "
            f"flash write_image erase {{{bin_posix}}} 0x80010000 bin; "
            f"verify_image {{{bin_posix}}} 0x80010000 bin; "
            f"flash erase_address 0x80010000 {size_kb * 1024}; "
            "resume; shutdown"
        )
        r = run_oocd(serial, speed_khz, cmds)
        out = r.stdout + "\n" + r.stderr
        print(f"=== {size_kb} KiB Flash Write+Verify @ {speed_khz} kHz (RC={r.returncode}) ===")
        for line in out.splitlines():
            if any(k in line for k in ("clock speed", "erased", "wrote", "verified", "Error")):
                print(" ", line)
    finally:
        if os.path.exists(bin_path):
            os.remove(bin_path)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--serial", required=True)
    ap.add_argument("--mode", choices=["info", "sweep", "flash-mcu", "flash-bench"], default="info")
    ap.add_argument("--speed", type=int, default=1000)
    ap.add_argument("--speeds", default="500,1000,1500,2000,4000,8000,10000,15000,18000,36000")
    args = ap.parse_args()

    if args.mode == "info":
        do_info(args.serial, args.speed)
    elif args.mode == "sweep":
        speeds = [int(x) for x in args.speeds.split(",") if x.strip()]
        do_sweep(args.serial, speeds)
    elif args.mode == "flash-mcu":
        do_flash_pll(args.serial, args.speed, Path(__file__).parent)
    elif args.mode == "flash-bench":
        do_flash_bench(args.serial, args.speed)
    return 0


if __name__ == "__main__":
    sys.exit(main())
