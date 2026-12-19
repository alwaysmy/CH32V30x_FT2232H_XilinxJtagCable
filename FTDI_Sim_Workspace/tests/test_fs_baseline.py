"""
USB Full-Speed (12 Mbps, 64B MPS) sustained throughput baseline for GD32 porting reference:
  1. Verifies USB Full-Speed (FT_FLAGS_HISPEED == 0) via ftd2xx.dll
  2. Measures sustained JTAG BYPASS (write-only & read-write) throughput over D2XX
  3. Measures sustained full-duplex UART loopback throughput (1M / 2M / 3M / 4.5M / 6M bps)
"""
import ctypes
import threading
import time
import serial
from serial.tools import list_ports


def check_ftdi_speed():
    dll = ctypes.WinDLL("ftd2xx.dll")
    n = ctypes.c_ulong()
    dll.FT_CreateDeviceInfoList(ctypes.byref(n))
    for i in range(n.value):
        f = ctypes.c_ulong()
        t = ctypes.c_ulong()
        idv = ctypes.c_ulong()
        loc = ctypes.c_ulong()
        sn = ctypes.create_string_buffer(16)
        desc = ctypes.create_string_buffer(64)
        h = ctypes.c_void_p()
        if dll.FT_GetDeviceInfoDetail(i, ctypes.byref(f), ctypes.byref(t), ctypes.byref(idv), ctypes.byref(loc), sn, desc, ctypes.byref(h)) == 0:
            s = sn.value.decode()
            if s.startswith("012345"):
                mode = "HS (480 Mbps)" if (f.value & 2) else "FS (12 Mbps, 64B MPS)"
                print(f"[SPEED] {s}: Flags=0x{f.value:x} -> {mode}")


def bench_jtag_d2xx_write_and_rw():
    dll = ctypes.WinDLL("ftd2xx.dll")
    h = ctypes.c_void_p()
    assert dll.FT_OpenEx(b"012345A", 1, ctypes.byref(h)) == 0, "FT_OpenEx(012345A) failed"
    try:
        dll.FT_ResetDevice(h)
        dll.FT_SetUSBParameters(h, 65536, 65536)
        dll.FT_SetLatencyTimer(h, 2)
        dll.FT_SetTimeouts(h, 5000, 5000)
        dll.FT_SetBitMode(h, 0x00, 0x00)
        dll.FT_SetBitMode(h, 0x00, 0x02)  # MPSSE
        dll.FT_Purge(h, 3)

        # Configure 30 MHz (MCU SPI1 = 36 MHz) + loopback off + TMS=0, TCK=0
        init_cmd = bytes([0x8A, 0x97, 0x8D, 0x86, 0x00, 0x00, 0x85, 0x80, 0x08, 0x0B])
        written = ctypes.c_ulong()
        dll.FT_Write(h, init_cmd, len(init_cmd), ctypes.byref(written))

        # 1) Write-only burst (simulates bitstream shift-out): 256 KB in 32 KB MPSSE 0x19 chunks
        chunk_len = 32768
        payload = bytes([(i * 37) & 0xFF for i in range(chunk_len)])
        hdr = bytes([0x19, (chunk_len - 1) & 0xFF, ((chunk_len - 1) >> 8) & 0xFF])
        pkt = hdr + payload
        n_chunks = 8  # 256 KB
        t0 = time.perf_counter()
        for _ in range(n_chunks):
            dll.FT_Write(h, pkt, len(pkt), ctypes.byref(written))
        # Sync with 0x81 + 0x87 so MCU finishes draining the last byte
        sync = bytes([0x81, 0x87])
        dll.FT_Write(h, sync, 2, ctypes.byref(written))
        rx1 = ctypes.create_string_buffer(1)
        rd = ctypes.c_ulong()
        dll.FT_Read(h, rx1, 1, ctypes.byref(rd))
        dt = time.perf_counter() - t0
        total_bytes = chunk_len * n_chunks
        print(f"[FS JTAG WRITE-ONLY] {total_bytes/1024:.0f} KB in {dt*1000:.1f} ms -> {total_bytes*8/dt/1e6:.2f} Mbps ({total_bytes/dt/1024:.1f} KB/s)")

        # 2) Full-duplex RW burst (internal loopback 0x84, 64 KB in 4 KB chunks)
        dll.FT_Write(h, bytes([0x84]), 1, ctypes.byref(written))
        rw_len = 4096
        rw_payload = bytes([((i * 13) ^ 0x5A) & 0xFF for i in range(rw_len)])
        rw_pkt = bytes([0x39, (rw_len - 1) & 0xFF, ((rw_len - 1) >> 8) & 0xFF]) + rw_payload + bytes([0x87])
        rx_buf = ctypes.create_string_buffer(rw_len)
        n_rw = 16  # 64 KB
        t0 = time.perf_counter()
        for _ in range(n_rw):
            dll.FT_Write(h, rw_pkt, len(rw_pkt), ctypes.byref(written))
            dll.FT_Read(h, rx_buf, rw_len, ctypes.byref(rd))
            assert rd.value == rw_len and rx_buf.raw == rw_payload, f"RW loopback mismatch: rd={rd.value}"
        dt = time.perf_counter() - t0
        dll.FT_Write(h, bytes([0x85]), 1, ctypes.byref(written))
        rw_total = rw_len * n_rw
        print(f"[FS JTAG FULL-DUPLEX RW] {rw_total/1024:.0f} KB in {dt*1000:.1f} ms -> {rw_total*8/dt/1e6:.2f} Mbps ({rw_total/dt/1024:.1f} KB/s), 0 errors")
    finally:
        dll.FT_Close(h)


def find_ftdi_com():
    for p in list_ports.comports():
        if "0403:6010" in (p.hwid or "").upper():
            return p.device
    raise RuntimeError("No FT2232H COM port found")


def bench_uart_stream(port, baud, duration_s=3.0):
    s = serial.Serial(port, baud, timeout=1.0)
    try:
        s.reset_input_buffer()
        s.reset_output_buffer()
    except Exception:
        pass
    chunk_size = 4096
    tx_chunk = bytes([(i * 17 + 3) & 0xFF for i in range(chunk_size)])
    stop_flag = False
    tx_bytes = 0
    rx_bytes = 0
    mismatches = 0
    err = None

    def tx_worker():
        nonlocal tx_bytes, err
        t_end = time.perf_counter() + duration_s
        try:
            while time.perf_counter() < t_end:
                n = s.write(tx_chunk)
                tx_bytes += n
        except Exception as e:
            err = e

    t0 = time.perf_counter()
    th = threading.Thread(target=tx_worker)
    th.start()

    # Read concurrently while TX is running
    expected_pos = 0
    while th.is_alive() or rx_bytes < tx_bytes:
        want = min(4096, max(64, tx_bytes - rx_bytes))
        data = s.read(want)
        if not data:
            if not th.is_alive():
                break
            continue
        for b in data:
            if b != tx_chunk[expected_pos]:
                mismatches += 1
            expected_pos = (expected_pos + 1) % chunk_size
        rx_bytes += len(data)

    th.join()
    dt = time.perf_counter() - t0
    s.close()
    mbps = rx_bytes * 8 / dt / 1e6
    line_eff = (mbps / (baud / 1e6 * 0.8)) * 100.0  # 8N1 payload = 8/10 of baud
    status = "PASS" if (err is None and mismatches == 0 and rx_bytes == tx_bytes and rx_bytes > 0) else "FAIL"
    print(f"[FS UART {baud/1e6:.2f} Mbps] {status} | TX={tx_bytes}B RX={rx_bytes}B in {dt:.2f}s -> {mbps:.2f} Mbps (8N1 eff {line_eff:.1f}%), mismatches={mismatches}")


if __name__ == "__main__":
    check_ftdi_speed()
    bench_jtag_d2xx_write_and_rw()
    port = find_ftdi_com()
    for baud in (1000000, 2000000, 3000000, 4500000, 6000000):
        bench_uart_stream(port, baud, duration_s=3.0)
