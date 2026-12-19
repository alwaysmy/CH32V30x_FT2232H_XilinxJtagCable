import os
import random
import subprocess
import sys
import threading
import time
import serial
import serial.tools.list_ports

TARGET_UART_SN = "2026040501B"

def find_uart_port() -> str:
    for p in serial.tools.list_ports.comports():
        if TARGET_UART_SN in (p.hwid or ""):
            return p.device
    raise RuntimeError(f"FT2232H Channel B ({TARGET_UART_SN}) COM port not found!")

def loopback_transfer(ser: serial.Serial, payload: bytes, timeout_s: float = 10.0) -> bytes:
    """Simultaneously write and read in separate threads to avoid OS buffer deadlock on large payloads."""
    rx_chunks = []
    err = []

    def reader():
        deadline = time.monotonic() + timeout_s
        rem = len(payload)
        while rem > 0 and time.monotonic() < deadline:
            chunk = ser.read(min(rem, 4096))
            if chunk:
                rx_chunks.append(chunk)
                rem -= len(chunk)

    t = threading.Thread(target=reader, daemon=True)
    t.start()
    try:
        mv = memoryview(payload)
        off = 0
        while off < len(payload):
            n = ser.write(mv[off:off + 2048])
            if n:
                off += n
        ser.flush()
    except Exception as e:
        err.append(e)
    t.join(timeout=timeout_s + 1.0)
    if err:
        raise err[0]
    return b"".join(rx_chunks)

def test_uart_baudrates_and_sizes(port: str):
    print(f"[T-UART-01] Testing PA2<->PA3 loopback on {port}")
    rng = random.Random(20260405)

    # 1. Sweep baudrates with 2048B PRBS payload
    bauds = [9600, 115200, 460800, 921600, 1500000, 2000000, 3000000]
    for baud in bauds:
        nbytes = 256 if baud == 9600 else 4096
        payload = rng.randbytes(nbytes)
        with serial.Serial(port, baudrate=baud, timeout=0.2, write_timeout=5.0) as ser:
            ser.reset_input_buffer()
            ser.reset_output_buffer()
            time.sleep(0.02)
            t0 = time.monotonic()
            rx = loopback_transfer(ser, payload, timeout_s=max(3.0, nbytes * 20.0 / baud + 1.0))
            dt = time.monotonic() - t0
        assert rx == payload, f"Baud {baud} mismatch: rx={len(rx)}/{len(payload)}"
        print(f"  baud={baud:>7d} bps  len={nbytes:>5d} B  time={dt*1000:6.1f} ms  eff={nbytes*8/dt/1e3:7.1f} kbps  PASS")

    # 2. Boundary packet sizes at 2 Mbps (including 64KB continuous stream)
    sizes = [1, 2, 63, 64, 65, 510, 511, 512, 513, 1024, 4096, 65536]
    with serial.Serial(port, baudrate=2000000, timeout=0.2, write_timeout=5.0) as ser:
        ser.reset_input_buffer()
        ser.reset_output_buffer()
        time.sleep(0.02)
        for sz in sizes:
            payload = rng.randbytes(sz)
            t0 = time.monotonic()
            rx = loopback_transfer(ser, payload, timeout_s=5.0)
            dt = time.monotonic() - t0
            assert rx == payload, f"Size {sz} mismatch: rx={len(rx)}/{sz}"
            if sz >= 4096:
                print(f"  size={sz:>5d} B @ 2Mbps  time={dt*1000:6.1f} ms  eff={sz*8/dt/1e6:5.2f} Mbps  PASS")
    print(f"  All boundary sizes {sizes} PASS")

def test_uart_framing(port: str):
    print(f"[T-UART-02] Testing framing (8E1, 8O1, 8N2) on {port}")
    rng = random.Random(7020)
    configs = [
        ("8E1", serial.EIGHTBITS, serial.PARITY_EVEN, serial.STOPBITS_ONE),
        ("8O1", serial.EIGHTBITS, serial.PARITY_ODD,  serial.STOPBITS_ONE),
        ("8N2", serial.EIGHTBITS, serial.PARITY_NONE, serial.STOPBITS_TWO),
    ]
    for name, bs, par, sb in configs:
        payload = rng.randbytes(1024)
        with serial.Serial(port, baudrate=460800, bytesize=bs, parity=par, stopbits=sb, timeout=0.2) as ser:
            ser.reset_input_buffer()
            time.sleep(0.02)
            rx = loopback_transfer(ser, payload, timeout_s=3.0)
        assert rx == payload, f"Framing {name} mismatch: rx={len(rx)}/{len(payload)}"
        print(f"  {name} @ 460800 bps (1024 B): PASS")

def test_dual_channel_concurrent(port: str):
    print(f"[T-DUAL-01] Concurrent Ch A Vivado 4.05MB x3 + Ch B 2Mbps UART streaming on {port}")
    stop_evt = threading.Event()
    uart_stats = {"bytes": 0, "chunks": 0, "errors": []}

    def uart_worker():
        rng = random.Random(9999)
        try:
            with serial.Serial(port, baudrate=2000000, timeout=0.2, write_timeout=5.0) as ser:
                ser.reset_input_buffer()
                ser.reset_output_buffer()
                while not stop_evt.is_set():
                    payload = rng.randbytes(4096)
                    rx = loopback_transfer(ser, payload, timeout_s=4.0)
                    if rx != payload:
                        uart_stats["errors"].append(f"chunk {uart_stats['chunks']}: rx={len(rx)}/{len(payload)}")
                        break
                    uart_stats["bytes"] += len(payload)
                    uart_stats["chunks"] += 1
        except Exception as e:
            uart_stats["errors"].append(str(e))

    t_uart = threading.Thread(target=uart_worker, daemon=True)
    t_uart.start()

    vivado_bat = r"C:\Xilinx\Vivado\2018.3\bin\vivado.bat"
    t0 = time.monotonic()
    proc = subprocess.run(
        [vivado_bat, "-mode", "batch", "-nojournal", "-nolog", "-source", "tests/vivado_reg_test.tcl"],
        capture_output=True, text=True
    )
    dt_viv = time.monotonic() - t0
    stop_evt.set()
    t_uart.join(timeout=5.0)

    for line in proc.stdout.splitlines():
        if any(k in line for k in ("=== T-VIV", "PASS", "FAIL", "Bit program", "DONE_PIN", "IDCODE")):
            print("  [Vivado]", line.strip())

    assert proc.returncode == 0, f"Vivado failed (rc={proc.returncode}):\n{proc.stdout[-800:]}\n{proc.stderr[-400:]}"
    assert not uart_stats["errors"], f"UART concurrent errors: {uart_stats['errors']}"
    assert uart_stats["bytes"] >= 100000, f"UART transferred too little data: {uart_stats['bytes']} B"
    print(f"  [T-DUAL-01] PASS! Vivado 3x 4.05MB completed in {dt_viv:.1f}s while UART looped {uart_stats['bytes']} B ({uart_stats['chunks']} chunks) @ 2Mbps with 0 errors!")

if __name__ == "__main__":
    port = find_uart_port()
    test_uart_baudrates_and_sizes(port)
    test_uart_framing(port)
    if "--with-vivado" in sys.argv:
        test_dual_channel_concurrent(port)
    print("\nALL UART / DUAL-CHANNEL TESTS PASSED!")
