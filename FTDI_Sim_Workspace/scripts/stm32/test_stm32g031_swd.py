#!/usr/bin/env python3
"""
STM32G031 (ARM Cortex-M0+) SWD verification suite for XLink CMSIS-DAP v2 probes.

Covers:
  1. info          : OpenOCD target ID, DPIDR, CPUID, DBGMCU_IDCODE, Flash size
  2. pyocd-sweep   : pyOCD SWD speed sweep (8/16/32-bit + 4 KiB SRAM R/W + Flash read + halt/reg/resume)
  3. openocd-sweep : OpenOCD SWD speed sweep (4 KiB SRAM load/verify + Flash dump)
  4. flash         : Non-destructive Flash erase/program/verify on the last 4 KiB (backup & restore)

Example:
  python scripts/stm32/test_stm32g031_swd.py --serial XL1549C1W --mode all
"""

import argparse
import os
import subprocess
import sys
import tempfile
import time
from pathlib import Path


DEFAULT_OPENOCD = r"D:\MyPrograms\InstalledProgram\AgRV_pio\AgRV_pio\packages\tool-agrv_openocd\bin\openocd.exe"
DEFAULT_SCRIPTS = r"D:\MyPrograms\InstalledProgram\AgRV_pio\AgRV_pio\packages\tool-agrv_openocd\share\openocd\scripts"


def run_openocd(oocd: str, scripts: str, serial: str, speed_khz: int, cmds: str) -> subprocess.CompletedProcess:
    init_cmd = (
        f"adapter driver cmsis-dap; adapter serial {serial}; "
        f"transport select swd"
    )
    # Place adapter speed AFTER target/stm32g0x.cfg so it overrides the cfg's default 2000 kHz
    full_cmds = f"adapter speed {speed_khz}; {cmds}"
    return subprocess.run(
        [oocd, "-s", scripts, "-c", init_cmd, "-f", "target/stm32g0x.cfg", "-c", full_cmds],
        capture_output=True,
        text=True,
    )


def run_info(oocd: str, scripts: str, serial: str, speed_khz: int) -> tuple[bool, int]:
    print(f"=== [1/4] OpenOCD Target Info (ADAPTER_SPEED={speed_khz} kHz) ===")
    cmds = (
        "init; halt; "
        'echo "CPUID=[mrw 0xE000ED00]"; '
        'echo "IDCODE=[mrw 0x40015800]"; '
        'echo "FLASHSIZE_KB=[mrh 0x1FFF75E0]"; '
        "flash probe 0; "
        "resume; exit"
    )
    res = run_openocd(oocd, scripts, serial, speed_khz, cmds)
    out = res.stdout + "\n" + res.stderr
    flash_kb = 64
    for line in out.splitlines():
        s = line.strip()
        if any(
            k in s
            for k in (
                "SWD DPIDR",
                "CPUID=",
                "IDCODE=",
                "FLASHSIZE_KB=",
                "device id",
                "flash size",
                "cortex_m",
                "Error",
            )
        ):
            print(" ", s)
        if s.startswith("FLASHSIZE_KB="):
            try:
                flash_kb = int(s.split("=", 1)[1], 0)
            except ValueError:
                pass
    ok = res.returncode == 0 and "CPUID=" in out
    print(f"  Result: {'PASS' if ok else 'FAIL'} (flash_kb={flash_kb})\n")
    return ok, flash_kb


def run_pyocd_sweep(serial: str, freqs_khz: list[int], flash_kb: int) -> bool:
    print("=== [2/4] pyOCD SWD Speed Sweep (8/16/32-bit + 4 KiB SRAM R/W + Flash Read) ===")
    try:
        from pyocd.core.helpers import ConnectHelper
    except ImportError:
        print("  SKIP: pyocd not installed\n")
        return True

    flash_bytes = min(flash_kb * 1024, 65536)
    sram_base = 0x20000800
    sram_size = 4096
    any_pass = False

    for fkhz in freqs_khz:
        try:
            with ConnectHelper.session_with_chosen_probe(
                unique_id=serial,
                target_override="cortex_m",
                frequency=fkhz * 1000,
                options={"connect_mode": "attach"},
            ) as session:
                target = session.target
                target.halt()

                # Backup 4 KiB SRAM window
                orig = bytes(target.read_memory_block8(sram_base, sram_size))

                # 8-bit unaligned, 16-bit, 32-bit single-word checks
                p8 = os.urandom(65)
                target.write_memory_block8(sram_base + 1, list(p8))
                r8 = bytes(target.read_memory_block8(sram_base + 1, 65))
                assert r8 == p8, "8-bit unaligned mismatch"

                target.write16(sram_base + 0x80, 0xA55A)
                assert target.read16(sram_base + 0x80) == 0xA55A, "16-bit mismatch"

                target.write32(sram_base + 0x90, 0xDEADBEEF)
                assert target.read32(sram_base + 0x90) == 0xDEADBEEF, "32-bit mismatch"

                # 4 KiB SRAM block write + verify
                pat = os.urandom(sram_size)
                t0 = time.perf_counter()
                target.write_memory_block8(sram_base, list(pat))
                target.flush()
                t1 = time.perf_counter()
                rb = bytes(target.read_memory_block8(sram_base, sram_size))
                t2 = time.perf_counter()
                assert rb == pat, "4 KiB SRAM mismatch"

                # Restore SRAM
                target.write_memory_block8(sram_base, list(orig))
                target.flush()

                # Flash continuous read
                t3 = time.perf_counter()
                _ = target.read_memory_block8(0x08000000, flash_bytes)
                t4 = time.perf_counter()

                # Core registers
                pc = target.read_core_register("pc")
                sp = target.read_core_register("sp")
                target.resume()

                wr_kib = (sram_size / 1024.0) / max(t1 - t0, 1e-6)
                rd_kib = (sram_size / 1024.0) / max(t2 - t1, 1e-6)
                fl_kib = (flash_bytes / 1024.0) / max(t4 - t3, 1e-6)
                print(
                    f"  {fkhz:5d} kHz: PASS  SRAM wr={wr_kib:6.1f} rd={rd_kib:6.1f} KiB/s | "
                    f"Flash({flash_bytes//1024}K) rd={fl_kib:6.1f} KiB/s | PC={pc:#010x} SP={sp:#010x}"
                )
                any_pass = True
        except Exception as e:
            print(f"  {fkhz:5d} kHz: FAIL  ({type(e).__name__}: {e})")
    print(f"  Result: {'PASS' if any_pass else 'FAIL'}\n")
    return any_pass


def run_openocd_sweep(
    oocd: str, scripts: str, serial: str, freqs_khz: list[int], flash_kb: int
) -> int:
    print("=== [3/4] OpenOCD SWD Speed Sweep (4 KiB SRAM Load/Verify + Flash Dump) ===")
    flash_bytes = min(flash_kb * 1024, 65536)
    max_pass = 0
    with tempfile.TemporaryDirectory() as td:
        t4 = Path(td) / "sram_4k.bin"
        fl = Path(td) / "flash_dump.bin"
        t4.write_bytes(os.urandom(4096))
        t4_tcl = str(t4).replace("\\", "/")
        fl_tcl = str(fl).replace("\\", "/")

        for fkhz in freqs_khz:
            cmds = (
                f"init; halt; "
                f"echo [capture {{load_image {t4_tcl} 0x20000800 bin}}]; "
                f"echo [capture {{verify_image {t4_tcl} 0x20000800 bin}}]; "
                f"echo [capture {{dump_image {fl_tcl} 0x08000000 {flash_bytes:#x}}}]; "
                f"resume; exit"
            )
            res = run_openocd(oocd, scripts, serial, fkhz, cmds)
            out = res.stdout + "\n" + res.stderr
            ok = res.returncode == 0 and "verified 4096 bytes" in out and f"dumped {flash_bytes} bytes" in out
            rates = [
                l.strip()
                for l in out.splitlines()
                if any(k in l for k in ("downloaded 4096", "verified 4096", f"dumped {flash_bytes}"))
            ]
            print(f"  {fkhz:5d} kHz: {'PASS' if ok else 'FAIL'}  {' | '.join(rates)}")
            if ok:
                max_pass = fkhz
    print(f"  Max stable OpenOCD speed: {max_pass} kHz\n")
    return max_pass


def run_flash_test(
    oocd: str, scripts: str, serial: str, speed_khz: int, flash_kb: int
) -> bool:
    # Last 4 KiB (2 x 2 KiB pages on STM32G0)
    test_size = 4096
    test_addr = 0x08000000 + flash_kb * 1024 - test_size
    print(
        f"=== [4/4] Non-Destructive Flash Erase/Program/Verify "
        f"({test_addr:#x}, {test_size//1024} KiB @ {speed_khz} kHz) ==="
    )
    with tempfile.TemporaryDirectory() as td:
        bak = Path(td) / "bak_4k.bin"
        pat = Path(td) / "pat_4k.bin"
        pat.write_bytes(os.urandom(test_size))
        bak_tcl = str(bak).replace("\\", "/")
        pat_tcl = str(pat).replace("\\", "/")

        # 1. Backup original 4 KiB
        r0 = run_openocd(
            oocd, scripts, serial, speed_khz,
            f"init; halt; dump_image {bak_tcl} {test_addr:#x} {test_size:#x}; resume; exit",
        )
        if r0.returncode != 0 or not bak.exists() or bak.stat().st_size != test_size:
            print("  FAIL: backup failed\n")
            return False

        was_blank = bak.read_bytes() == b"\xff" * test_size
        restore_cmd = (
            f"flash erase_address {test_addr:#x} {test_size:#x}"
            if was_blank
            else f"flash write_image erase {bak_tcl} {test_addr:#x} bin; verify_image {bak_tcl} {test_addr:#x} bin"
        )

        # 2. Erase + program + verify + restore
        cmds = (
            f"init; halt; "
            f"echo [capture {{flash write_image erase {pat_tcl} {test_addr:#x} bin}}]; "
            f"echo [capture {{verify_image {pat_tcl} {test_addr:#x} bin}}]; "
            f"{restore_cmd}; "
            f"resume; exit"
        )
        r1 = run_openocd(oocd, scripts, serial, speed_khz, cmds)
        out = r1.stdout + "\n" + r1.stderr
        for line in out.splitlines():
            if any(k in line for k in ("wrote ", "verified ", "erased ", "Error")):
                print(" ", line.strip())
        ok = r1.returncode == 0 and f"verified {test_size} bytes" in out
        print(
            f"  Result: {'PASS (original 4 KiB restored)' if ok else 'FAIL'} "
            f"(orig_was_blank={was_blank})\n"
        )
        return ok


def main() -> int:
    ap = argparse.ArgumentParser(description="STM32G031 SWD verification suite for XLink CMSIS-DAP v2")
    ap.add_argument("--serial", default="XL1549C1W", help="CMSIS-DAP adapter serial number")
    ap.add_argument("--openocd", default=DEFAULT_OPENOCD, help="Path to openocd.exe")
    ap.add_argument("--openocd-scripts", default=DEFAULT_SCRIPTS, help="Path to OpenOCD scripts dir")
    ap.add_argument(
        "--mode",
        choices=("all", "info", "pyocd-sweep", "openocd-sweep", "flash"),
        default="all",
    )
    ap.add_argument(
        "--speeds",
        type=int,
        nargs="+",
        default=[1000, 2250, 4500, 9000, 18000, 36000],
        help="Speed list (kHz) for sweeps",
    )
    args = ap.parse_args()

    overall_ok = True
    flash_kb = 64

    if args.mode in ("all", "info", "pyocd-sweep", "openocd-sweep", "flash"):
        ok_info, flash_kb = run_info(args.openocd, args.openocd_scripts, args.serial, 4000)
        if args.mode in ("all", "info"):
            overall_ok &= ok_info

    if args.mode in ("all", "pyocd-sweep"):
        overall_ok &= run_pyocd_sweep(args.serial, args.speeds, flash_kb)

    max_oocd = 4000
    if args.mode in ("all", "openocd-sweep"):
        max_oocd = run_openocd_sweep(args.openocd, args.openocd_scripts, args.serial, args.speeds, flash_kb)
        overall_ok &= max_oocd > 0

    if args.mode in ("all", "flash"):
        overall_ok &= run_flash_test(args.openocd, args.openocd_scripts, args.serial, max_oocd or 4000, flash_kb)

    print(f"OVERALL: {'PASS' if overall_ok else 'FAIL'}")
    return 0 if overall_ok else 1


if __name__ == "__main__":
    sys.exit(main())
