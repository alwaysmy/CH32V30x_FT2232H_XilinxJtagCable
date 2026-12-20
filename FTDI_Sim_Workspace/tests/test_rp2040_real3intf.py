import ctypes, os, queue, struct, sys, time, threading, serial
from pyocd.core.helpers import ConnectHelper

DUR = float(sys.argv[1]) if len(sys.argv) > 1 else 30.0
stop_ev = threading.Event()
st = {
    "jtag_ok": 0, "jtag_err": 0, "jtag_msg": None,
    "uart_rx": 0, "uart_tx": 0, "uart_err": 0, "uart_msg": None,
    "swd_ok": 0, "swd_err": 0, "swd_msg": None,
}

def jtag_fn():
    ft = ctypes.WinDLL("ftd2xx.dll")
    class Node(ctypes.Structure):
        _fields_ = [
            ("Flags", ctypes.c_uint32), ("Type", ctypes.c_uint32), ("ID", ctypes.c_uint32),
            ("LocId", ctypes.c_uint32), ("SN", ctypes.c_char * 16),
            ("Desc", ctypes.c_char * 64), ("h", ctypes.c_void_p),
        ]
    h = ctypes.c_void_p()
    try:
        n = ctypes.c_uint32(0)
        ft.FT_CreateDeviceInfoList(ctypes.byref(n))
        nodes = (Node * n.value)()
        ft.FT_GetDeviceInfoList(nodes, ctypes.byref(n))
        idx = [i for i in range(n.value) if nodes[i].ID == 0x04036010 and nodes[i].SN.endswith(b"A")][0]
        assert ft.FT_Open(idx, ctypes.byref(h)) == 0
        ft.FT_ResetDevice(h)
        ft.FT_SetTimeouts(h, 2000, 2000)
        ft.FT_SetLatencyTimer(h, 2)
        ft.FT_SetBitMode(h, 0, 0)
        ft.FT_SetBitMode(h, 0, 2)
        nw = ctypes.c_uint32(0)
        nr = ctypes.c_uint32(0)
        init = b"\x8A\x97\x8D\x86\x00\x00\x80\x08\x0B"
        ft.FT_Write(h, init, len(init), ctypes.byref(nw))
        # TLR -> Shift-DR -> read 8B IDCODE -> TLR
        cmd = b"\x4B\x07\xFF\x4B\x03\x02\x28\x07\x00\x4B\x05\xFF\x87"
        buf = ctypes.create_string_buffer(8)
        while not stop_ev.is_set():
            s1 = ft.FT_Write(h, cmd, len(cmd), ctypes.byref(nw))
            s2 = ft.FT_Read(h, buf, 8, ctypes.byref(nr))
            if s1 != 0 or s2 != 0 or nr.value != 8:
                st["jtag_err"] += 1
                st["jtag_msg"] = st["jtag_msg"] or f"io err {s1}/{s2}/{nr.value}"
                break
            id0, id1 = struct.unpack("<II", buf.raw[:8])
            if id0 != 0x23727093 or id1 != 0x4BA00477:
                st["jtag_err"] += 1
                st["jtag_msg"] = st["jtag_msg"] or f"bad idcode 0x{id0:08X} 0x{id1:08X}"
                break
            st["jtag_ok"] += 1
    except Exception as e:
        st["jtag_err"] += 1
        st["jtag_msg"] = st["jtag_msg"] or repr(e)
    finally:
        if h.value:
            ft.FT_Close(h)

def uart_fn():
    ser = None
    q = queue.Queue(maxsize=16)
    ustop = threading.Event()
    try:
        ser = serial.Serial("COM14", 6000000, timeout=2.0, write_timeout=5.0)
        ser.reset_input_buffer()
        ser.reset_output_buffer()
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
                        st["uart_msg"] = st["uart_msg"] or "rx timeout"
                        ustop.set()
                        return
                    got.extend(p)
                st["uart_rx"] += len(got)
                if bytes(got) != item:
                    st["uart_err"] += 1
                    st["uart_msg"] = st["uart_msg"] or "mismatch"
                    ustop.set()
                    return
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
        tr.join(timeout=5.0)
    except Exception as e:
        st["uart_err"] += 1
        st["uart_msg"] = st["uart_msg"] or repr(e)
    finally:
        if ser:
            ser.close()

def swd_fn():
    try:
        with ConnectHelper.session_with_chosen_probe(
            unique_id="XL1549C1W", target_override="rp2040", frequency=36_000_000, connect_mode="attach", blocking=False
        ) as s:
            t = s.board.target
            base = [((0x5A000000 ^ (i * 0x01030507)) & 0xFFFFFFFF) for i in range(128)]
            while not stop_ev.is_set():
                salt = (st["swd_ok"] * 0x9E3779B1) & 0xFFFFFFFF
                pat = [(v ^ salt) for v in base]
                t.write_memory_block32(0x20004000, pat)
                got = t.read_memory_block32(0x20004000, 128)
                if got != pat:
                    st["swd_err"] += 1
                    st["swd_msg"] = "sram mismatch"
                    break
                st["swd_ok"] += 1
    except Exception as e:
        st["swd_err"] += 1
        st["swd_msg"] = st["swd_msg"] or repr(e)

ts = [threading.Thread(target=f) for f in (jtag_fn, uart_fn, swd_fn)]
t0 = time.perf_counter()
for x in ts:
    x.start()
time.sleep(DUR)
stop_ev.set()
for x in ts:
    x.join(timeout=15.0)
dt = time.perf_counter() - t0
print(f"Duration={dt:.2f}s")
print(f"JTAG Zynq-7020 IDCODE @30MHz: ok={st['jtag_ok']}, err={st['jtag_err']}, msg={st['jtag_msg']}")
print(f"UART COM14 6Mbps: tx={st['uart_tx']/1e6:.2f}MB rx={st['uart_rx']/1e6:.2f}MB ({st['uart_rx']*10/dt/1e6:.2f}Mbps), err={st['uart_err']}, msg={st['uart_msg']}")
print(f"SWD  RP2040 36MHz: ok={st['swd_ok']} ({st['swd_ok']*1024/dt/1024:.1f}KiB/s), err={st['swd_err']}, msg={st['swd_msg']}")
