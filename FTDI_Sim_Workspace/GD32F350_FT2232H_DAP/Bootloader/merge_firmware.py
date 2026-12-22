#!/usr/bin/env python3
"""Merge GD32F350 Bootloader (0x08000000, 20 KB) + App (0x08005000, 44 KB) into .bin and .hex."""
import sys
from pathlib import Path

FLASH_BASE = 0x08000000
APP_OFFSET = 0x5000
FLASH_SIZE = 0x10000  # 64 KB


def write_ihex(path: Path, data: bytes, base_addr: int) -> None:
    lines = []
    cur_hi = None
    for off in range(0, len(data), 16):
        chunk = data[off : off + 16]
        # Skip completely erased 16-byte lines inside padding gap to keep HEX compact
        if all(b == 0xFF for b in chunk) and off >= 0x4C00 and off < APP_OFFSET:
            continue
        addr = base_addr + off
        hi = (addr >> 16) & 0xFFFF
        lo = addr & 0xFFFF
        if hi != cur_hi:
            rec = bytes([0x02, 0x00, 0x00, 0x04, (hi >> 8) & 0xFF, hi & 0xFF])
            csum = (-sum(rec)) & 0xFF
            lines.append(":" + rec.hex().upper() + f"{csum:02X}")
            cur_hi = hi
        rec = bytes([len(chunk), (lo >> 8) & 0xFF, lo & 0xFF, 0x00]) + chunk
        csum = (-sum(rec)) & 0xFF
        lines.append(":" + rec.hex().upper() + f"{csum:02X}")
    lines.append(":00000001FF")
    path.write_text("\n".join(lines) + "\n", encoding="ascii")


def main() -> int:
    if len(sys.argv) != 5:
        print("Usage: merge_firmware.py <bl.bin> <app.bin> <out_merged.bin> <out_merged.hex>")
        return 2

    bl_bin = Path(sys.argv[1]).read_bytes()
    app_bin = Path(sys.argv[2]).read_bytes()
    out_bin = Path(sys.argv[3])
    out_hex = Path(sys.argv[4])

    if len(bl_bin) > APP_OFFSET:
        print(f"ERROR: Bootloader size {len(bl_bin)} B exceeds {APP_OFFSET} B!", file=sys.stderr)
        return 1
    if APP_OFFSET + len(app_bin) > FLASH_SIZE:
        print(
            f"ERROR: App size {len(app_bin)} B exceeds {FLASH_SIZE - APP_OFFSET} B!",
            file=sys.stderr,
        )
        return 1

    merged = bytearray(b"\xFF" * (APP_OFFSET + len(app_bin)))
    merged[0 : len(bl_bin)] = bl_bin
    merged[APP_OFFSET : APP_OFFSET + len(app_bin)] = app_bin

    out_bin.write_bytes(merged)
    write_ihex(out_hex, bytes(merged), FLASH_BASE)
    print(
        f"[MERGE] BL={len(bl_bin)} B (0x08000000) + APP={len(app_bin)} B (0x08005000) "
        f"-> {out_bin.name} ({len(merged)} B / {FLASH_SIZE} B = {len(merged)*100.0/FLASH_SIZE:.1f}%)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
