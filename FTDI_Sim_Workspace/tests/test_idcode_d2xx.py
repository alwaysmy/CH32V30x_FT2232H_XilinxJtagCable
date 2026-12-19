import ctypes
import struct
import time

ft = ctypes.windll.LoadLibrary("ftd2xx.dll")

class FT_DEVICE_LIST_INFO_NODE(ctypes.Structure):
    _fields_ = [
        ("Flags", ctypes.c_ulong),
        ("Type", ctypes.c_ulong),
        ("ID", ctypes.c_ulong),
        ("LocId", ctypes.c_ulong),
        ("SerialNumber", ctypes.c_char * 16),
        ("Description", ctypes.c_char * 64),
        ("ftHandle", ctypes.c_void_p),
    ]

n = ctypes.c_ulong(0)
assert ft.FT_CreateDeviceInfoList(ctypes.byref(n)) == 0
print(f"FTDI devices found: {n.value}")
if n.value == 0:
    raise SystemExit(1)

nodes = (FT_DEVICE_LIST_INFO_NODE * n.value)()
assert ft.FT_GetDeviceInfoList(nodes, ctypes.byref(n)) == 0
for i in range(n.value):
    nd = nodes[i]
    print(
        f"  [{i}] Flags=0x{nd.Flags:x} Type={nd.Type} ID=0x{nd.ID:08x} "
        f"Loc=0x{nd.LocId:x} SN={nd.SerialNumber!r} Desc={nd.Description!r}"
    )

h = ctypes.c_void_p()
st = ft.FT_Open(0, ctypes.byref(h))
print(f"FT_Open(0) -> status={st}, handle={h.value}")
if st != 0:
    raise SystemExit(2)

try:
    ft.FT_ResetDevice(h)
    ft.FT_SetTimeouts(h, 1000, 1000)
    ft.FT_SetLatencyTimer(h, ctypes.c_ubyte(16))
    ft.FT_SetBitMode(h, ctypes.c_ubyte(0x00), ctypes.c_ubyte(0x00))
    time.sleep(0.02)
    ft.FT_SetBitMode(h, ctypes.c_ubyte(0x00), ctypes.c_ubyte(0x02))
    time.sleep(0.02)
    ft.FT_Purge(h, 3)

    def write_bytes(b: bytes):
        written = ctypes.c_ulong(0)
        st = ft.FT_Write(h, b, len(b), ctypes.byref(written))
        if st != 0 or written.value != len(b):
            raise RuntimeError(f"FT_Write failed: st={st}, written={written.value}/{len(b)}")

    def read_bytes(count: int):
        buf = ctypes.create_string_buffer(count)
        read = ctypes.c_ulong(0)
        st = ft.FT_Read(h, buf, count, ctypes.byref(read))
        if st != 0:
            raise RuntimeError(f"FT_Read failed: st={st}")
        return buf.raw[: read.value]

    # 1. Bad command sync check: 0xAA -> 0xFA 0xAA
    write_bytes(b"\xAA\x87")
    r_sync = read_bytes(2)
    print(f"Sync 0xAA -> {r_sync.hex(' ')}")

    # 2. Configure JTAG pins & clock:
    #    0x8B (div5=12MHz), 0x97 (no adaptive), 0x8D (no 3-phase)
    #    0x86 0x05 0x00 (1 MHz)
    #    0x80 0x08 0x0B (TCK=0, TDI=0, TDO=in, TMS=1; dir: TCK/TDI/TMS out)
    #    0x85 (loopback off)
    init_seq = bytes([
        0x8B, 0x97, 0x8D,
        0x86, 0x05, 0x00,
        0x80, 0x08, 0x0B,
        0x85,
        # 6 TMS=1 -> Test-Logic-Reset (loads IDCODE into DR)
        0x4B, 0x05, 0x7F,
        # TMS=0,1,0,0 -> Run-Test/Idle -> Select-DR -> Capture-DR -> Shift-DR
        0x4B, 0x03, 0x02,
        # Read 8 bytes (64 bits) from TDO LSB-first on +ve edge (0x28)
        0x28, 0x07, 0x00,
        0x87,
    ])
    write_bytes(init_seq)
    r_id = read_bytes(8)
    print(f"Raw 64-bit IDCODE bytes ({len(r_id)} B): {r_id.hex(' ')}")
    if len(r_id) == 8:
        id0, id1 = struct.unpack("<II", r_id)
        print(f"  TAP[0] IDCODE = 0x{id0:08X}")
        print(f"  TAP[1] IDCODE = 0x{id1:08X}")
finally:
    ft.FT_Close(h)
