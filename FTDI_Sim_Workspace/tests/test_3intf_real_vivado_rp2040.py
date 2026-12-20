import hashlib, os, queue, subprocess, sys, time, threading, serial
from pyocd.core.helpers import ConnectHelper

VIVADO_BAT = r"C:\Xilinx\Vivado\2023.1\bin\vivado.bat"
TCL_FILE = "tests/vivado_xlink_36m_ilavio.tcl"
UART_PORT = "COM14"
UART_BAUD = 6000000
SWD_UID = "XL1549C1W"
SWD_FREQ = int(sys.argv[1]) if len(sys.argv) > 1 else 36_000_000
BOOTROM_SHA = "cef262c7c9ca9cd7"
FLASH_SHA = None

stop_ev = threading.Event()
st = {
    "vivado_rc": -1, "vivado_lines": [],
    "uart_tx": 0, "uart_rx": 0, "uart_chunks": 0, "uart_err": 0, "uart_msg": None,
    "swd_rom_ok": 0, "swd_flash_ok": 0, "swd_sram_ok": 0, "swd_bytes": 0, "swd_err": 0, "swd_msg": None,
}

def uart_worker():
    ser = None
    q = queue.Queue(maxsize=16)
    ustop = threading.Event()
    try:
        ser = serial.Serial(UART_PORT, UART_BAUD, timeout=2.0, write_timeout=5.0)
        ser.reset_input_buffer()
        ser.reset_output_buffer()
        print(f"[UART] Started {UART_PORT} @ {UART_BAUD} bps", flush=True)
        def rx():
            while True:
                item = q.get()
                if item is None:
                    break
                got = bytearray()
                while len(got) < len(item):
                    p = ser.read(len(item) - len(got))
                    if not p:
                        st["uart_err"] += 1
                        st["uart_msg"] = st["uart_msg"] or f"rx timeout at chunk={st['uart_chunks']}"
                        ustop.set()
                        return
                    got.extend(p)
                st["uart_rx"] += len(got)
                if bytes(got) != item:
                    st["uart_err"] += 1
                    st["uart_msg"] = st["uart_msg"] or f"mismatch at chunk={st['uart_chunks']}"
                    ustop.set()
                    return
                st["uart_chunks"] += 1
        tr = threading.Thread(target=rx, daemon=True)
        tr.start()
        while not stop_ev.is_set() and not ustop.is_set():
            blk = os.urandom(4096)
            q.put(blk)
            v = memoryview(blk)
            sent = 0
            while sent < len(blk) and not ustop.is_set():
                n = ser.write(v[sent:])
                sent += n
                st["uart_tx"] += n
        q.put(None)
        tr.join(timeout=10.0)
    except Exception as e:
        st["uart_err"] += 1
        st["uart_msg"] = st["uart_msg"] or repr(e)
    finally:
        if ser:
            ser.close()

def swd_worker():
    try:
        with ConnectHelper.session_with_chosen_probe(
            unique_id=SWD_UID, target_override="rp2040", frequency=SWD_FREQ, connect_mode="attach", blocking=False
        ) as s:
            t = s.board.target
            print(f"[SWD ] Connected RP2040 @ {SWD_FREQ/1e6:.1f} MHz DPIDR=0x{t.dp.dpidr.idr:08X}", flush=True)
            base = [((0x5A000000 ^ (i * 0x01030507)) & 0xFFFFFFFF) for i in range(1024)]
            step = 0
            while not stop_ev.is_set():
                # 1) BootROM 16KB full readback + magic + SHA256 check
                rom = bytes(t.read_memory_block8(0x00000000, 16384))
                if rom[0x10:0x14] != b"Mu\x01\x02" or hashlib.sha256(rom).hexdigest()[:16] != BOOTROM_SHA:
                    st["swd_err"] += 1
                    st["swd_msg"] = f"BootROM mismatch at step={step}"
                    break
                st["swd_rom_ok"] += 1
                st["swd_bytes"] += 16384

                # 2) XIP Flash 64KB full readback + SHA256 check (every 4th loop to keep SRAM/ROM fast)
                if (step % 4) == 0:
                    fl = bytes(t.read_memory_block8(0x10000000, 65536))
                    fl_sha = hashlib.sha256(fl).hexdigest()[:16]
                    if FLASH_SHA is None:
                        globals()["FLASH_SHA"] = fl_sha
                        print(f"[SWD ] XIP Flash 64KB baseline sha256[:16]={fl_sha}", flush=True)
                    elif fl_sha != FLASH_SHA:
                        st["swd_err"] += 1
                        st["swd_msg"] = f"XIP Flash mismatch at step={step} ({fl_sha} != {FLASH_SHA})"
                        break
                    st["swd_flash_ok"] += 1
                    st["swd_bytes"] += 65536

                # 3) 4KB SRAM rotating write + readback verify
                salt = (step * 0x9E3779B1) & 0xFFFFFFFF
                pat = [(v ^ salt) for v in base]
                t.write_memory_block32(0x20004000, pat)
                t.flush()
                got = t.read_memory_block32(0x20004000, len(pat))
                if got != pat:
                    st["swd_err"] += 1
                    st["swd_msg"] = f"SRAM mismatch at step={step}"
                    break
                st["swd_sram_ok"] += 1
                st["swd_bytes"] += 8192
                step += 1
    except Exception as e:
        st["swd_err"] += 1
        st["swd_msg"] = st["swd_msg"] or repr(e)
        print(f"[SWD ] ERROR: {e!r}", flush=True)

print("=== Real Business 3-Interface Concurrent Stress: Vivado 36MHz Bitstream+VIO+ILA + UART 6Mbps + RP2040 BootROM/Flash/SRAM 36MHz ===", flush=True)
tu = threading.Thread(target=uart_worker)
ts = threading.Thread(target=swd_worker)
t0 = time.perf_counter()
tu.start()
ts.start()
time.sleep(1.5)  # Let UART 6Mbps + RP2040 SWD saturate bus before Vivado starts

proc = subprocess.run(
    [VIVADO_BAT, "-mode", "batch", "-nojournal", "-nolog", "-source", TCL_FILE],
    capture_output=True, text=True, encoding="utf-8", errors="replace"
)
st["vivado_rc"] = proc.returncode
for line in (proc.stdout or "").splitlines():
    if any(k in line for k in ("SELECTED TARGET", "PARAM.FREQUENCY", "Run ", "VIO ", "ILA ", "PASSED", "ERROR")):
        print(f"[VIV ] {line}", flush=True)
        st["vivado_lines"].append(line)

stop_ev.set()
tu.join(timeout=15.0)
ts.join(timeout=15.0)
dt = time.perf_counter() - t0
print("\n=== FINAL REAL-BUSINESS 3-INTERFACE SUMMARY ===", flush=True)
print(f"Duration: {dt:.2f} s", flush=True)
print(f"JTAG (Vivado 36MHz Bitstream x3 + VIO + ILA): rc={st['vivado_rc']}", flush=True)
print(f"UART ({UART_PORT} 6Mbps): tx={st['uart_tx']/1e6:.2f} MB, rx={st['uart_rx']/1e6:.2f} MB ({st['uart_rx']*10/dt/1e6:.2f} Mbps), chunks={st['uart_chunks']}, err={st['uart_err']}, msg={st['uart_msg']}", flush=True)
print(f"SWD  (RP2040 {SWD_FREQ/1e6:.1f}MHz): bootrom_16KB={st['swd_rom_ok']}, xip_flash_64KB={st['swd_flash_ok']}, sram_4KB_rw={st['swd_sram_ok']}, total={st['swd_bytes']/1e6:.2f} MB ({st['swd_bytes']/dt/1024:.1f} KiB/s), err={st['swd_err']}, msg={st['swd_msg']}", flush=True)
ok = (st["vivado_rc"] == 0 and st["uart_err"] == 0 and st["uart_tx"] == st["uart_rx"] > 0 and st["swd_err"] == 0 and st["swd_rom_ok"] > 0)
print(f"OVERALL_STATUS={'PASS' if ok else 'FAIL'}", flush=True)
sys.exit(0 if ok else 1)
