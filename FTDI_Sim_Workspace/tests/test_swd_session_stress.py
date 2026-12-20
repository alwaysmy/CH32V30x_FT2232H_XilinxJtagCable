import hashlib, os, sys, time, traceback
from pyocd.core.helpers import ConnectHelper

ROUNDS = int(sys.argv[1]) if len(sys.argv) > 1 else 10
FREQS = [1_000_000, 4_500_000, 9_000_000, 18_000_000, 36_000_000]
SRAM = 0x20004000
pat4k = [((0x5A000000 ^ (i * 0x01030507)) & 0xFFFFFFFF) for i in range(1024)]

total = 0
fails = 0
for r in range(ROUNDS):
    for f in FREQS:
        total += 1
        t0 = time.perf_counter()
        stage = "connect"
        try:
            with ConnectHelper.session_with_chosen_probe(
                unique_id="XL1549C1W", target_override="rp2040", frequency=f, connect_mode="attach", blocking=False
            ) as s:
                t = s.board.target
                stage = "bootrom"
                rom = bytes(t.read_memory_block8(0x00000000, 4096))
                assert rom[0x10:0x14] == b"Mu\x01\x02", f"bad magic {rom[0x10:0x14]!r}"
                stage = "sram_wr"
                t.write_memory_block32(SRAM, pat4k)
                t.flush()
                stage = "sram_rd"
                got = t.read_memory_block32(SRAM, len(pat4k))
                assert got == pat4k, "sram mismatch"
                stage = "disconnect"
            dt = time.perf_counter() - t0
            print(f"[{total:02d}] r={r} {f/1e6:4.1f}MHz PASS ({dt:.2f}s)", flush=True)
        except Exception as e:
            fails += 1
            dt = time.perf_counter() - t0
            print(f"[{total:02d}] r={r} {f/1e6:4.1f}MHz FAIL at stage={stage} ({dt:.2f}s): {e!r}", flush=True)
            traceback.print_exc()

print(f"\nSUMMARY: total={total}, pass={total - fails}, fail={fails}", flush=True)
sys.exit(0 if fails == 0 else 1)
