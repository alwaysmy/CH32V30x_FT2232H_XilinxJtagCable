import ctypes
import random
from test_usb_mpsse_suite import open_target, ft_write, ft_read, ftd2xx

def test_jtag_bypass():
    h = open_target()
    try:
        # 18 MHz SPI1 (0x8A disable div5, 0x86 div=0 -> 30MHz req -> SPI1 18MHz)
        # Set JTAG pins: TCK=0, TDI=0, TDO=in, TMS=1 (dir=0x0B)
        ft_write(h, bytes([0x8A, 0x86, 0x00, 0x00, 0x80, 0x08, 0x0B]))
        # Reset TAP (5 TMS=1) -> Run-Test/Idle (TMS=0) -> Select-DR(1) -> Select-IR(1) -> Capture-IR(0) -> Shift-IR(0)
        # TMS sequence: 1,1,1,1,1,0,1,1,0,0 -> 10 bits: 6 bits 0b011111 (0x1F) + 4 bits 0b0011 (0x03)
        ft_write(h, bytes([0x4B, 5, 0x1F, 0x4B, 3, 0x03]))
        # Shift 16 ones into IR (covers 4-bit ARM DAP + 6-bit XC7Z020 = 10 bits -> both in BYPASS!)
        # 15 bits TDI=1, then 1 bit TMS=1 (Exit1-IR) + TDI=1 (0x81)
        ft_write(h, bytes([0x19, 0x01, 0x00, 0xFF, 0xFF, 0x4B, 2, 0x83])) # Update-IR -> Run-Test/Idle (1,1,0)
        # Go to Shift-DR: TMS=1 (Select-DR), 0 (Capture-DR), 0 (Shift-DR)
        ft_write(h, bytes([0x4B, 2, 0x01]))

        # Shift 2048 random bytes + 1 trailing byte using 0x39 (LSB RW, hits SPI1+DMA!)
        rng = random.Random(12345)
        tx = bytes(rng.getrandbits(8) for _ in range(2048)) + b"\x00"
        n = len(tx) - 1
        ft_write(h, bytes([0x39, n & 0xFF, (n >> 8) & 0xFF]) + tx + bytes([0x87]))
        rx = ft_read(h, len(tx))
        assert len(rx) == len(tx), f"Len mismatch {len(rx)} vs {len(tx)}"

        # 2 TAPs in BYPASS => TDO is delayed by exactly 2 bits (LSB-first stream)!
        tx_int = int.from_bytes(tx, "little")
        rx_int = int.from_bytes(rx, "little")
        # Compare bits [2 .. 2048*8 + 1] of rx_int against bits [0 .. 2048*8 - 1] of tx_int
        mask = (1 << (2048 * 8)) - 1
        expected = tx_int & mask
        actual = (rx_int >> 2) & mask
        if actual == expected:
            print("[PASS] Real XC7Z020+DAP BYPASS 2048B @ 18MHz SPI1+DMA: 100% BIT-EXACT!")
        else:
            diff = actual ^ expected
            first_bad_bit = (diff & -diff).bit_length() - 1
            print(f"[FAIL] BYPASS mismatch! First bad bit={first_bad_bit} (byte {first_bad_bit//8})")
            print("  TX[:16]:", tx[:16].hex())
            print("  RX[:16]:", rx[:16].hex())
            # Also check shift by 0..8 bits to see if there's a bit-slip!
            for s in range(0, 8):
                if ((rx_int >> s) & ((1 << 256) - 1)) == (tx_int & ((1 << 256) - 1)):
                    print(f"  NOTE: First 32B match at bit-delay = {s}!")
            raise SystemExit(1)
    finally:
        ftd2xx.FT_Close(h)

if __name__ == "__main__":
    test_jtag_bypass()
