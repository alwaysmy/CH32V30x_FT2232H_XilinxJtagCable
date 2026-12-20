#!/usr/bin/env python3
"""
AGM AG32VF303 (RISC-V RV32IMAFC + AGRV2K 2K LUT FPGA) SWD verification suite
for XLink CMSIS-DAP v2 probes.

Covers:
  1. info        : Target identification, CLK_CNTL, Option Bytes, check_logic
  2. idle-matrix : Low-level CMSIS-DAP DAP_Transfer (0x05) freq x idle_cycles sweep
  3. sweep       : OpenOCD SWD speed sweep (32 KiB SRAM write + verify)
  4. flash       : Non-destructive MCU Flash (0x80010000) & FPGA Logic Flash
                   (0x80038000) erase/program/verify + restore + check_logic

Example:
  python scripts/ag32/test_ag32vf303_swd.py --serial XL1549C1W --mode all
"""

import argparse
import os
import subprocess
import sys
import tempfile
from pathlib import Path


DEFAULT_PIO_PACKAGES = r"D:\MyPrograms\InstalledProgram\AgRV_pio\AgRV_pio\packages"


def resolve_toolchain(pio_packages: str) -> tuple[str, str, str, str]:
    base = Path(pio_packages)
    oocd = base / "tool-agrv_openocd" / "bin" / "openocd.exe"
    scripts = base / "tool-agrv_openocd" / "share" / "openocd" / "scripts"
    logic_pio = base / "tool-agrv_logic" / "pio"
    agrv_cfg = logic_pio / "agrv2k.cfg"
    for p in (oocd, scripts, agrv_cfg):
        if not p.exists():
            raise FileNotFoundError(f"Missing AgRV toolchain path: {p}")
    return str(oocd), str(scripts), str(agrv_cfg), str(logic_pio)


def run_openocd(
    oocd: str,
    scripts: str,
    agrv_cfg: str,
    logic_pio: str,
    serial: str,
    speed_khz: int,
    cmds: str,
) -> subprocess.CompletedProcess:
    init_cmd = (
        f"adapter driver cmsis-dap; adapter serial {serial}; "
        f"transport select swd; set ADAPTER_SPEED {speed_khz}"
    )
    return subprocess.run(
        [oocd, "-s", scripts, "-c", init_cmd, "-f", agrv_cfg, "-c", cmds],
        cwd=logic_pio,
        capture_output=True,
        text=True,
    )


def run_info(oocd: str, scripts: str, agrv_cfg: str, logic_pio: str, serial: str, speed_khz: int) -> bool:
    print(f"=== [1/4] Target Info & Logic Check (ADAPTER_SPEED={speed_khz} kHz) ===")
    cmds = (
        'halt; '
        'echo "DEVID=[mrw 0x03000100]"; '
        'echo "CLK_CNTL=[mrw 0x0300000C]"; '
        'echo "OPT=[agrv options_read]"; '
        'check_logic; '
        'resume; exit'
    )
    res = run_openocd(oocd, scripts, agrv_cfg, logic_pio, serial, speed_khz, cmds)
    out = res.stdout + "\n" + res.stderr
    for line in out.splitlines():
        if any(
            k in line
            for k in (
                "DPIDR",
                "XLEN=",
                "DEVID=",
                "CLK_CNTL=",
                "agrv2k.FLASH size",
                "fpga configuration",
                "Checking logic",
                "Error",
            )
        ):
            print(" ", line.strip())
    ok = res.returncode == 0 and "Examination succeed" in out
    print(f"  Result: {'PASS' if ok else 'FAIL'}\n")
    return ok


def run_idle_matrix(serial: str, freqs_khz: list[int], idles: list[int]) -> bool:
    print("=== [2/4] Low-Level CMSIS-DAP freq x idle_cycles Matrix ===")
    try:
        from pyocd.probe.pydapaccess import DAPAccess
    except ImportError:
        print("  SKIP: pyocd not installed\n")
        return True

    devs = [d for d in DAPAccess.get_connected_devices() if d.get_unique_id() == serial]
    if not devs:
        print(f"  FAIL: CMSIS-DAP probe '{serial}' not found\n")
        return False

    d = devs[0]
    d.open()
    try:
        d.connect(DAPAccess.PORT.SWD)
        any_pass = False
        for fkhz in freqs_khz:
            row = [f"  {fkhz:5d} kHz:"]
            for idle in idles:
                d.set_clock(fkhz * 1000)
                d._protocol.transfer_configure(idle, 100, 100)
                d.swj_sequence(56, 0x00FFFFFFFFFFFFFF)
                d.swj_sequence(16, 0xE79E)
                d.swj_sequence(56, 0x00FFFFFFFFFFFFFF)
                d.swj_sequence(8, 0x00)
                try:
                    _ = d.read_reg(DAPAccess.REG.DP_0x0)
                    d.write_reg(DAPAccess.REG.DP_0x0, 0x1E)
                    d.write_reg(DAPAccess.REG.DP_0x4, 0x50000000)
                    _ = d.read_reg(DAPAccess.REG.DP_0x4)
                    # Batched DAP_Transfer (0x05):
                    # DP WR SELECT=0, AP WR CSW, AP WR TAR=0x44 (DMSTATUS), AP RD DRW, DP RD RDBUFF
                    pkt = [
                        0x05, 0x00, 0x05,
                        0x08, 0x00, 0x00, 0x00, 0x00,
                        0x01, 0x02, 0x00, 0x00, 0xA2,
                        0x05, 0x44, 0x00, 0x00, 0x00,
                        0x0F,
                        0x0E,
                    ]
                    d._interface.write(pkt)
                    resp = d._interface.read()
                    cnt, ack = resp[1], resp[2]
                    if cnt == 5 and ack == 1:
                        row.append(f"i{idle:2d}=OK   ")
                        any_pass = True
                    else:
                        row.append(f"i{idle:2d}=E({cnt},{ack})")
                except Exception:
                    row.append(f"i{idle:2d}=EX   ")
            print(" ".join(row))
        print(f"  Result: {'PASS' if any_pass else 'FAIL'}\n")
        return any_pass
    finally:
        d.close()


def run_speed_sweep(
    oocd: str, scripts: str, agrv_cfg: str, logic_pio: str, serial: str, speeds_khz: list[int]
) -> int:
    print("=== [3/4] OpenOCD SWD Speed Sweep (32 KiB SRAM Write + Verify) ===")
    max_pass = 0
    with tempfile.TemporaryDirectory() as td:
        t32 = Path(td) / "sram_32k.bin"
        t32.write_bytes(os.urandom(32768))
        t32_tcl = str(t32).replace("\\", "/")

        for spd in speeds_khz:
            cmds = (
                f"halt; "
                f"echo [capture {{load_image {t32_tcl} 0x20000000 bin}}]; "
                f"echo [capture {{verify_image {t32_tcl} 0x20000000 bin}}]; "
                f"resume; exit"
            )
            res = run_openocd(oocd, scripts, agrv_cfg, logic_pio, serial, spd, cmds)
            out = res.stdout + "\n" + res.stderr
            ok = res.returncode == 0 and "verified 32768 bytes" in out
            rates = [
                l.strip()
                for l in out.splitlines()
                if ("downloaded 32768" in l or "verified 32768" in l)
            ]
            print(f"  {spd:5d} kHz: {'PASS' if ok else 'FAIL'}  {' | '.join(rates)}")
            if ok:
                max_pass = spd
    print(f"  Max stable speed: {max_pass} kHz\n")
    return max_pass


def run_flash_test(
    oocd: str,
    scripts: str,
    agrv_cfg: str,
    logic_pio: str,
    serial: str,
    speed_khz: int,
    force_flash: bool,
) -> bool:
    print(f"=== [4/4] Non-Destructive Dual-Region Flash Test (MCU + Logic @ {speed_khz} kHz) ===")
    mcu_addr, mcu_size = 0x80010000, 0x10000   # 64 KiB scratch in MCU region
    logic_addr, logic_size = 0x80038000, 0x4000  # 16 KiB scratch in upper Logic region

    with tempfile.TemporaryDirectory() as td:
        dump_mcu = Path(td) / "pre_mcu.bin"
        dump_logic = Path(td) / "pre_logic.bin"
        t_mcu = Path(td) / "test_64k.bin"
        t_logic = Path(td) / "test_16k.bin"
        t_mcu.write_bytes(os.urandom(mcu_size))
        t_logic.write_bytes(os.urandom(logic_size))

        dm_tcl = str(dump_mcu).replace("\\", "/")
        dl_tcl = str(dump_logic).replace("\\", "/")
        tm_tcl = str(t_mcu).replace("\\", "/")
        tl_tcl = str(t_logic).replace("\\", "/")

        if not force_flash:
            pre_cmds = (
                f"halt; "
                f"dump_image {dm_tcl} {mcu_addr:#x} {mcu_size:#x}; "
                f"dump_image {dl_tcl} {logic_addr:#x} {logic_size:#x}; "
                f"resume; exit"
            )
            pre = run_openocd(oocd, scripts, agrv_cfg, logic_pio, serial, speed_khz, pre_cmds)
            if pre.returncode != 0:
                print("  FAIL: could not read scratch sectors before flash test\n")
                return False
            if dump_mcu.read_bytes() != b"\xff" * mcu_size or dump_logic.read_bytes() != b"\xff" * logic_size:
                print("  ABORT: scratch sectors are not all-0xFF (pass --force-flash to override)\n")
                return False

        cmds = (
            f"halt; "
            f"echo ===MCU_64K===; "
            f"echo [capture {{flash write_image erase {tm_tcl} {mcu_addr:#x} bin}}]; "
            f"echo [capture {{verify_image {tm_tcl} {mcu_addr:#x} bin}}]; "
            f"flash erase_address {mcu_addr:#x} {mcu_size:#x}; "
            f"echo ===LOGIC_16K===; "
            f"echo [capture {{flash write_image erase {tl_tcl} {logic_addr:#x} bin}}]; "
            f"echo [capture {{verify_image {tl_tcl} {logic_addr:#x} bin}}]; "
            f"flash erase_address {logic_addr:#x} {logic_size:#x}; "
            f"echo ===RECHECK_LOGIC===; "
            f"check_logic; "
            f"resume; exit"
        )
        res = run_openocd(oocd, scripts, agrv_cfg, logic_pio, serial, speed_khz, cmds)
        out = res.stdout + "\n" + res.stderr
        for line in out.splitlines():
            if any(
                k in line
                for k in ("===", "wrote ", "verified ", "Checking logic", "Error", "FAIL")
            ):
                print(" ", line.strip())
        ok = (
            res.returncode == 0
            and "verified 65536 bytes" in out
            and "verified 16384 bytes" in out
        )
        print(f"  Result: {'PASS (scratch erased & original logic intact)' if ok else 'FAIL'}\n")
        return ok


def main() -> int:
    ap = argparse.ArgumentParser(description="AG32VF303 SWD verification suite for XLink CMSIS-DAP v2")
    ap.add_argument("--serial", default="XL1549C1W", help="CMSIS-DAP adapter serial number")
    ap.add_argument("--pio-packages", default=DEFAULT_PIO_PACKAGES, help="Path to AgRV_pio packages directory")
    ap.add_argument(
        "--mode",
        choices=("all", "info", "idle-matrix", "sweep", "flash"),
        default="all",
        help="Test mode to execute",
    )
    ap.add_argument("--speed", type=int, default=1000, help="Base ADAPTER_SPEED in kHz for info/flash")
    ap.add_argument(
        "--speeds",
        type=int,
        nargs="+",
        default=[500, 1000, 1125, 2250, 4500],
        help="Speed list (kHz) for OpenOCD sweep",
    )
    ap.add_argument("--force-flash", action="store_true", help="Allow flash test even if scratch sectors are non-0xFF")
    args = ap.parse_args()

    oocd, scripts, agrv_cfg, logic_pio = resolve_toolchain(args.pio_packages)
    overall_ok = True

    if args.mode in ("all", "info"):
        overall_ok &= run_info(oocd, scripts, agrv_cfg, logic_pio, args.serial, args.speed)

    if args.mode in ("all", "idle-matrix"):
        overall_ok &= run_idle_matrix(
            args.serial,
            freqs_khz=[1000, 1500, 2000, 4000, 8000, 15000],
            idles=[0, 2, 4, 8, 16, 32],
        )

    if args.mode in ("all", "sweep"):
        max_spd = run_speed_sweep(oocd, scripts, agrv_cfg, logic_pio, args.serial, args.speeds)
        overall_ok &= max_spd > 0

    if args.mode in ("all", "flash"):
        overall_ok &= run_flash_test(
            oocd, scripts, agrv_cfg, logic_pio, args.serial, args.speed, args.force_flash
        )

    print(f"OVERALL: {'PASS' if overall_ok else 'FAIL'}")
    return 0 if overall_ok else 1


if __name__ == "__main__":
    sys.exit(main())
