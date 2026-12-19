"""
Verify FT2232H (MI_00+MI_01) + WinUSB (MI_02, EP5 0x05/0x85) composite coexistence.
Uses Windows native setupapi.dll + winusb.dll via ctypes (no third-party packages required).
"""
import ctypes
from ctypes import wintypes
import sys
import time
import serial
from serial.tools import list_ports

# CMSIS-DAP v2 DeviceInterfaceGUID registered by MS OS 2.0 descriptor on MI_02
CMSIS_DAP_V2_GUID = "{CDB3B5AD-293B-4663-AA36-1AAE46463776}"

DIGCF_PRESENT = 0x02
DIGCF_DEVICEINTERFACE = 0x10
GENERIC_READ = 0x80000000
GENERIC_WRITE = 0x40000000
FILE_SHARE_READ = 0x01
FILE_SHARE_WRITE = 0x02
OPEN_EXISTING = 3
FILE_FLAG_OVERLAPPED = 0x40000000
INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value
PIPE_TRANSFER_TIMEOUT = 0x03


class GUID(ctypes.Structure):
    _fields_ = [
        ("Data1", wintypes.DWORD),
        ("Data2", wintypes.WORD),
        ("Data3", wintypes.WORD),
        ("Data4", ctypes.c_ubyte * 8),
    ]


class SP_DEVICE_INTERFACE_DATA(ctypes.Structure):
    _fields_ = [
        ("cbSize", wintypes.DWORD),
        ("InterfaceClassGuid", GUID),
        ("Flags", wintypes.DWORD),
        ("Reserved", ctypes.POINTER(wintypes.ULONG)),
    ]


def guid_from_str(s: str) -> GUID:
    s = s.strip("{}").split("-")
    g = GUID()
    g.Data1 = int(s[0], 16)
    g.Data2 = int(s[1], 16)
    g.Data3 = int(s[2], 16)
    d4 = bytes.fromhex(s[3] + s[4])
    for i in range(8):
        g.Data4[i] = d4[i]
    return g


def find_winusb_path(guid_str: str) -> str:
    setupapi = ctypes.WinDLL("setupapi.dll", use_last_error=True)
    setupapi.SetupDiGetClassDevsW.argtypes = [ctypes.POINTER(GUID), wintypes.LPCWSTR, wintypes.HWND, wintypes.DWORD]
    setupapi.SetupDiGetClassDevsW.restype = wintypes.HANDLE
    setupapi.SetupDiEnumDeviceInterfaces.argtypes = [
        wintypes.HANDLE, ctypes.c_void_p, ctypes.POINTER(GUID), wintypes.DWORD, ctypes.POINTER(SP_DEVICE_INTERFACE_DATA)
    ]
    setupapi.SetupDiEnumDeviceInterfaces.restype = wintypes.BOOL
    setupapi.SetupDiGetDeviceInterfaceDetailW.argtypes = [
        wintypes.HANDLE, ctypes.POINTER(SP_DEVICE_INTERFACE_DATA), ctypes.c_void_p, wintypes.DWORD,
        ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p
    ]
    setupapi.SetupDiGetDeviceInterfaceDetailW.restype = wintypes.BOOL
    setupapi.SetupDiDestroyDeviceInfoList.argtypes = [wintypes.HANDLE]

    guid = guid_from_str(guid_str)
    hdev = setupapi.SetupDiGetClassDevsW(ctypes.byref(guid), None, None, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE)
    if hdev == INVALID_HANDLE_VALUE:
        raise RuntimeError(f"SetupDiGetClassDevsW failed: {ctypes.get_last_error()}")

    try:
        idx = 0
        while True:
            ifdata = SP_DEVICE_INTERFACE_DATA()
            ifdata.cbSize = ctypes.sizeof(ifdata)
            if not setupapi.SetupDiEnumDeviceInterfaces(hdev, None, ctypes.byref(guid), idx, ctypes.byref(ifdata)):
                break
            req_size = wintypes.DWORD(0)
            setupapi.SetupDiGetDeviceInterfaceDetailW(hdev, ctypes.byref(ifdata), None, 0, ctypes.byref(req_size), None)
            buf = ctypes.create_string_buffer(req_size.value)
            # cbSize = 8 on 64-bit Windows, 6 on 32-bit
            cb = 8 if ctypes.sizeof(ctypes.c_void_p) == 8 else 6
            ctypes.memmove(buf, ctypes.byref(wintypes.DWORD(cb)), 4)
            if setupapi.SetupDiGetDeviceInterfaceDetailW(hdev, ctypes.byref(ifdata), buf, req_size.value, None, None):
                path = ctypes.wstring_at(ctypes.addressof(buf) + 4)
                if "vid_0403&pid_6010&mi_02" in path.lower():
                    return path
            idx += 1
    finally:
        setupapi.SetupDiDestroyDeviceInfoList(hdev)
    raise RuntimeError("FTLINK WINUSB (VID_0403&PID_6010&MI_02) device interface not found")


def test_winusb_bulk_echo():
    path = find_winusb_path(CMSIS_DAP_V2_GUID)
    print(f"[WINUSB] Found device path: {path}")

    k32 = ctypes.WinDLL("kernel32.dll", use_last_error=True)
    k32.CreateFileW.argtypes = [
        wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
        wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE
    ]
    k32.CreateFileW.restype = wintypes.HANDLE
    k32.CloseHandle.argtypes = [wintypes.HANDLE]

    winusb = ctypes.WinDLL("winusb.dll", use_last_error=True)
    winusb.WinUsb_Initialize.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.HANDLE)]
    winusb.WinUsb_Initialize.restype = wintypes.BOOL
    winusb.WinUsb_Free.argtypes = [wintypes.HANDLE]
    winusb.WinUsb_SetPipePolicy.argtypes = [wintypes.HANDLE, ctypes.c_ubyte, wintypes.ULONG, wintypes.ULONG, ctypes.c_void_p]
    winusb.WinUsb_SetPipePolicy.restype = wintypes.BOOL
    winusb.WinUsb_WritePipe.argtypes = [wintypes.HANDLE, ctypes.c_ubyte, ctypes.c_void_p, wintypes.ULONG, ctypes.POINTER(wintypes.ULONG), ctypes.c_void_p]
    winusb.WinUsb_WritePipe.restype = wintypes.BOOL
    winusb.WinUsb_ReadPipe.argtypes = [wintypes.HANDLE, ctypes.c_ubyte, ctypes.c_void_p, wintypes.ULONG, ctypes.POINTER(wintypes.ULONG), ctypes.c_void_p]
    winusb.WinUsb_ReadPipe.restype = wintypes.BOOL

    hfile = k32.CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, None, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, None)
    if hfile == INVALID_HANDLE_VALUE:
        raise RuntimeError(f"CreateFileW failed: {ctypes.get_last_error()}")

    hwinusb = wintypes.HANDLE()
    try:
        if not winusb.WinUsb_Initialize(hfile, ctypes.byref(hwinusb)):
            raise RuntimeError(f"WinUsb_Initialize failed: {ctypes.get_last_error()}")
        timeout = wintypes.ULONG(1000)
        winusb.WinUsb_SetPipePolicy(hwinusb, 0x05, PIPE_TRANSFER_TIMEOUT, 4, ctypes.byref(timeout))
        winusb.WinUsb_SetPipePolicy(hwinusb, 0x85, PIPE_TRANSFER_TIMEOUT, 4, ctypes.byref(timeout))

        for pkt_len in (16, 64, 256, 512):
            tx = bytes([(0x5A + i) & 0xFF for i in range(pkt_len)])
            expected = bytes([tx[0] ^ 0x80]) + tx[1:]
            tx_buf = ctypes.create_string_buffer(tx, pkt_len)
            rx_buf = ctypes.create_string_buffer(pkt_len)
            written = wintypes.ULONG(0)
            read = wintypes.ULONG(0)
            if not winusb.WinUsb_WritePipe(hwinusb, 0x05, tx_buf, pkt_len, ctypes.byref(written), None):
                raise RuntimeError(f"WinUsb_WritePipe({pkt_len}) failed: {ctypes.get_last_error()}")
            if not winusb.WinUsb_ReadPipe(hwinusb, 0x85, rx_buf, pkt_len, ctypes.byref(read), None):
                raise RuntimeError(f"WinUsb_ReadPipe({pkt_len}) failed: {ctypes.get_last_error()}")
            if read.value != pkt_len or rx_buf.raw != expected:
                raise AssertionError(f"Mismatch at len={pkt_len}: read={read.value}, rx[:4]={rx_buf.raw[:4].hex()}")
            print(f"[PASS] WinUSB Bulk EP5 echo {pkt_len}B: tx[0]=0x{tx[0]:02X} -> rx[0]=0x{rx_buf.raw[0]:02X}")
    finally:
        if hwinusb.value:
            winusb.WinUsb_Free(hwinusb)
        k32.CloseHandle(hfile)


def test_uart_6mbps_quick():
    port = None
    for p in list_ports.comports():
        if "0403:6010" in (p.hwid or "").upper():
            port = p.device
            break
    assert port, "No FT2232H (0403:6010) COM port found"
    s = serial.Serial(port, 6000000, timeout=1.0)
    chunk = bytes(range(256)) * 16  # 4 KB per chunk (matches Windows default RX buffer)
    total = 0
    t0 = time.perf_counter()
    for _ in range(16):  # 64 KB total
        s.write(chunk)
        rx = s.read(len(chunk))
        assert rx == chunk, f"UART mismatch on {port}: got {len(rx)}/{len(chunk)}"
        total += len(rx)
    dt = time.perf_counter() - t0
    s.close()
    print(f"[PASS] {port} UART 6Mbps loopback {total}B in {dt*1000:.1f}ms ({total*8/dt/1e6:.2f} Mbps)")


if __name__ == "__main__":
    test_winusb_bulk_echo()
    test_uart_6mbps_quick()
    print("ALL WINUSB + UART COMPOSITE TESTS PASSED!")
