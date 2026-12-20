import ctypes, os, queue, struct, sys, time, threading, serial
from pyocd.core.helpers import ConnectHelper

DURATION_S = int(sys.argv[1]) if len(sys.argv) > 1 else 300
UART_PORT = sys.argv[2] if len(sys.argv) > 2 else "COM14"
UART_BAUD = int(sys.argv[3]) if len(sys.argv) > 3 else 6000000
SWD_UID = "XL1549C1W"
SWD_FREQ = 36_000_000
SRAM_BASE = 0x20001000
UART_CHUNK = 4096

ftd2xx = ctypes.WinDLL("ftd2xx.dll")

class FT_DEVICE_LIST_INFO_NODE(ctypes.Structure):
    _fields_ = [
        ("Flags", ctypes.c_uint32), ("Type", ctypes.c_uint32), ("ID", ctypes.c_uint32),
        ("LocId", ctypes.c_uint32), ("SerialNumber", ctypes.c_char * 16),
        ("Description", ctypes.c_char * 64), ("ftHandle", ctypes.c_void_p),
    ]

stop_ev = threading.Event()
stats = {
    "jtag_ops": 0, "jtag_bytes": 0, "jtag_err": 0, "jtag_first_err": None,
    "uart_tx": 0, "uart_rx": 0, "uart_chunks": 0, "uart_mismatch": 0, "uart_timeout": 0, "uart_first_err": None,
    "swd_ops": 0, "swd_bytes": 0, "swd_err": 0, "swd_first_err": None,
}

def jtag_worker():
    h = ctypes.c_void_p()
    try:
        num = ctypes.c_uint32(0)
        assert ftd2xx.FT_CreateDeviceInfoList(ctypes.byref(num)) == 0
        nodes = (FT_DEVICE_LIST_INFO_NODE * num.value)()
        assert ftd2xx.FT_GetDeviceInfoList(nodes, ctypes.byref(num)) == 0
        idx = None
        for i in range(num.value):
            sn = nodes[i].SerialNumber
            if nodes[i].ID == 0x04036010 and sn.endswith(b"A"):
                idx = i
                print(f"[JTAG] Opened D2XX [{i}] SN={sn!r} Desc={nodes[i].Description!r}", flush=True)
                break
        assert idx is not None, "XLink Port A not found"
        assert ftd2xx.FT_Open(idx, ctypes.byref(h)) == 0
        ftd2xx.FT_ResetDevice(h)
        ftd2xx.FT_SetTimeouts(h, 2000, 2000)
        ftd2xx.FT_SetLatencyTimer(h, 2)
        ftd2xx.FT_SetBitMode(h, 0, 0x00)
        ftd2xx.FT_SetBitMode(h, 0, 0x02)
        init_cmd = b"\x8A\x97\x8D\x86\x00\x00\x80\x08\x0B"
        nw = ctypes.c_uint32(0)
        ftd2xx.FT_Write(h, init_cmd, len(init_cmd), ctypes.byref(nw))
        time.sleep(0.02)
        ftd2xx.FT_Purge(h, 3)

        payload = bytes((i & 0xFF) for i in range(128))
        cmd = struct.pack("<BH", 0x31, len(payload) - 1) + payload + b"\x87"
        rxbuf = ctypes.create_string_buffer(len(payload))
        nr = ctypes.c_uint32(0)
        while not stop_ev.is_set():
            st1 = ftd2xx.FT_Write(h, cmd, len(cmd), ctypes.byref(nw))
            st2 = ftd2xx.FT_Read(h, rxbuf, len(payload), ctypes.byref(nr))
            if st1 != 0 or st2 != 0 or nr.value != len(payload):
                stats["jtag_err"] += 1
                if stats["jtag_first_err"] is None:
                    stats["jtag_first_err"] = f"st1={st1} st2={st2} nr={nr.value}/{len(payload)} at op={stats['jtag_ops']}"
            else:
                stats["jtag_ops"] += 1
                stats["jtag_bytes"] += len(payload)
    except Exception as e:
        stats["jtag_err"] += 1
        if stats["jtag_first_err"] is None:
            stats["jtag_first_err"] = repr(e)
    finally:
        if h.value:
            ftd2xx.FT_Close(h)

def uart_worker():
    ser = None
    q = queue.Queue(maxsize=16)
    uart_stop = threading.Event()
    try:
        ser = serial.Serial(UART_PORT, UART_BAUD, timeout=2.0, write_timeout=5.0)
        ser.reset_input_buffer()
        ser.reset_output_buffer()
        print(f"[UART] Opened {UART_PORT} @ {UART_BAUD} bps (chunk={UART_CHUNK}B)", flush=True)

        def rx_loop():
            while True:
                item = q.get()
                if item is None:
                    break
                got = bytearray()
                need = len(item)
                while len(got) < need:
                    part = ser.read(need - len(got))
                    if not part:
                        stats["uart_timeout"] += 1
                        if stats["uart_first_err"] is None:
                            stats["uart_first_err"] = f"RX timeout at chunk={stats['uart_chunks']} rx={stats['uart_rx']} (got {len(got)}/{need})"
                        uart_stop.set()
                        return
                    got.extend(part)
                stats["uart_rx"] += len(got)
                if bytes(got) != item:
                    stats["uart_mismatch"] += 1
                    if stats["uart_first_err"] is None:
                        for idx, (a, b) in enumerate(zip(item, got)):
                            if a != b:
                                shift = item.find(bytes(got[idx:idx + 16]), idx)
                                extra = f" (realign_drop={shift - idx}B)" if shift > idx else ""
                                stats["uart_first_err"] = f"Mismatch at chunk={stats['uart_chunks']} off={idx}: exp=0x{a:02X} got=0x{b:02X}{extra}"
                                break
                    uart_stop.set()
                    return
                stats["uart_chunks"] += 1

        t_rx = threading.Thread(target=rx_loop, daemon=True)
        t_rx.start()
        while not stop_ev.is_set() and not uart_stop.is_set():
            blk = os.urandom(UART_CHUNK)
            q.put(blk)
            view = memoryview(blk)
            sent = 0
            while sent < len(blk) and not uart_stop.is_set():
                n = ser.write(view[sent:])
                if not n:
                    raise serial.SerialTimeoutException("short write returned 0")
                sent += n
                stats["uart_tx"] += n
        q.put(None)
        t_rx.join(timeout=10.0)
    except Exception as e:
        stats["uart_timeout"] += 1
        if stats["uart_first_err"] is None:
            stats["uart_first_err"] = repr(e)
    finally:
        if ser is not None:
            ser.close()

def swd_worker():
    try:
        with ConnectHelper.session_with_chosen_probe(
            unique_id=SWD_UID, target_override="cortex_m", frequency=SWD_FREQ, connect_mode="attach", blocking=False
        ) as session:
            target = session.board.target
            print(f"[SWD ] Connected {SWD_UID} @ {SWD_FREQ/1e6:.1f} MHz DPIDR=0x{target.dp.dpidr.idr:08X}", flush=True)
            base_pat = [((0x5A000000 ^ (i * 0x01030507)) & 0xFFFFFFFF) for i in range(128)]
            while not stop_ev.is_set():
                try:
                    salt = (stats["swd_ops"] * 0x9E3779B1) & 0xFFFFFFFF
                    pat = [(v ^ salt) for v in base_pat]
                    target.write_memory_block32(SRAM_BASE, pat)
                    got = target.read_memory_block32(SRAM_BASE, len(pat))
                    if got != pat:
                        stats["swd_err"] += 1
                        if stats["swd_first_err"] is None:
                            stats["swd_first_err"] = f"SRAM verify mismatch at op={stats['swd_ops']}"
                    else:
                        stats["swd_ops"] += 1
                        stats["swd_bytes"] += len(pat) * 4 * 2
                except Exception as e:
                    stats["swd_err"] += 1
                    if stats["swd_first_err"] is None:
                        stats["swd_first_err"] = f"op={stats['swd_ops']} err={e!r}"
                    break
    except Exception as e:
        stats["swd_err"] += 1
        if stats["swd_first_err"] is None:
            stats["swd_first_err"] = repr(e)

print(f"=== 3-Interface Concurrent Stress Test ({DURATION_S}s): JTAG 30MHz + UART {UART_BAUD/1e6:.1f}Mbps + SWD 36MHz ===", flush=True)
threads = [
    threading.Thread(target=jtag_worker),
    threading.Thread(target=uart_worker),
    threading.Thread(target=swd_worker),
]
t0 = time.perf_counter()
for t in threads:
    t.start()

next_rep = t0 + 60.0
while True:
    now = time.perf_counter()
    if (now - t0) >= DURATION_S:
        break
    if now >= next_rep:
        el = now - t0
        u_mbps = (stats["uart_rx"] * 10.0) / el / 1e6
        print(
            f"[{el:5.1f}s] JTAG={stats['jtag_ops']}ops/{stats['jtag_bytes']/el/1024:.1f}KiB/s(err={stats['jtag_err']}) | "
            f"UART={stats['uart_rx']/1e6:.2f}MB/{u_mbps:.2f}Mbps(mis={stats['uart_mismatch']},to={stats['uart_timeout']}) | "
            f"SWD={stats['swd_ops']}ops/{stats['swd_bytes']/el/1024:.1f}KiB/s(err={stats['swd_err']})",
            flush=True,
        )
        next_rep += 60.0
    time.sleep(0.5)

stop_ev.set()
for t in threads:
    t.join(timeout=15.0)
dt = time.perf_counter() - t0
u_mbps = (stats["uart_rx"] * 10.0) / dt / 1e6 if dt > 0 else 0.0
print("\n=== FINAL 3-INTERFACE SUMMARY ===", flush=True)
print(f"Duration: {dt:.2f} s", flush=True)
print(f"JTAG (30MHz MPSSE): ops={stats['jtag_ops']}, bytes={stats['jtag_bytes']} ({stats['jtag_bytes']/dt/1024:.1f} KiB/s), err={stats['jtag_err']}, first_err={stats['jtag_first_err']}", flush=True)
print(f"UART ({UART_PORT} {UART_BAUD}bps): tx={stats['uart_tx']} ({stats['uart_tx']/1e6:.2f} MB), rx={stats['uart_rx']} ({stats['uart_rx']/1e6:.2f} MB), chunks={stats['uart_chunks']}, eff={u_mbps:.2f} Mbps, mismatch={stats['uart_mismatch']}, timeout={stats['uart_timeout']}, first_err={stats['uart_first_err']}", flush=True)
print(f"SWD  (36MHz pyOCD): ops={stats['swd_ops']}, rw_bytes={stats['swd_bytes']} ({stats['swd_bytes']/dt/1024:.1f} KiB/s), err={stats['swd_err']}, first_err={stats['swd_first_err']}", flush=True)
passed = (
    stats["jtag_ops"] > 0 and stats["jtag_err"] == 0
    and stats["uart_rx"] > 0 and stats["uart_rx"] == stats["uart_tx"]
    and stats["uart_mismatch"] == 0 and stats["uart_timeout"] == 0
    and stats["swd_ops"] > 0 and stats["swd_err"] == 0
)
print(f"OVERALL_STATUS={'PASS' if passed else 'FAIL'}", flush=True)
sys.exit(0 if passed else 1)
