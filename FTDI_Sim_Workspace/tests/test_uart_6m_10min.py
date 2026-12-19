import os
import sys
import time
import queue
import threading
import serial

PORT = sys.argv[1] if len(sys.argv) > 1 else "COM9"
BAUD = int(sys.argv[2]) if len(sys.argv) > 2 else 6000000
DURATION_S = int(sys.argv[3]) if len(sys.argv) > 3 else 600
CHUNK_SIZE = 4096
OUT_LOG = "tests/uart_6m_10min_result.txt"

def main():
    ser = serial.Serial(PORT, BAUD, timeout=2.0, write_timeout=5.0)
    ser.reset_input_buffer()
    ser.reset_output_buffer()

    q = queue.Queue(maxsize=32)
    stop_event = threading.Event()
    stats = {
        "tx_bytes": 0,
        "rx_bytes": 0,
        "chunks": 0,
        "mismatches": 0,
        "timeouts": 0,
        "first_err": None,
    }

    def rx_worker():
        while True:
            item = q.get()
            if item is None:
                break
            expected = item
            got = bytearray()
            need = len(expected)
            while len(got) < need:
                part = ser.read(need - len(got))
                if not part:
                    stats["timeouts"] += 1
                    if stats["first_err"] is None:
                        stats["first_err"] = f"RX timeout at rx_bytes={stats['rx_bytes']} (got {len(got)}/{need})"
                    stop_event.set()
                    return
                got.extend(part)
            stats["rx_bytes"] += len(got)
            if bytes(got) != expected:
                stats["mismatches"] += 1
                if stats["first_err"] is None:
                    for idx, (a, b) in enumerate(zip(expected, got)):
                        if a != b:
                            stats["first_err"] = f"Mismatch at chunk {stats['chunks']} offset {idx}: exp=0x{a:02x} got=0x{b:02x}"
                            break
                stop_event.set()
                return
            stats["chunks"] += 1

    t_rx = threading.Thread(target=rx_worker, daemon=True)
    t_rx.start()

    t_start = time.perf_counter()
    next_report = t_start + 60.0
    print(f"=== UART {BAUD} bps Sustained Stress Test ({DURATION_S}s) on {PORT} ===", flush=True)

    try:
        while (time.perf_counter() - t_start) < DURATION_S and not stop_event.is_set():
            blk = os.urandom(CHUNK_SIZE)
            q.put(blk)
            ser.write(blk)
            stats["tx_bytes"] += len(blk)
            now = time.perf_counter()
            if now >= next_report:
                elapsed = now - t_start
                mbps = (stats["rx_bytes"] * 10.0) / elapsed / 1e6
                print(f"[{elapsed:6.1f}s] tx={stats['tx_bytes']/1e6:.2f}MB rx={stats['rx_bytes']/1e6:.2f}MB eff={mbps:.2f}Mbps err={stats['mismatches']} to={stats['timeouts']}", flush=True)
                next_report += 60.0
    finally:
        q.put(None)
        t_rx.join(timeout=10.0)
        elapsed = time.perf_counter() - t_start
        ser.close()

    eff_mbps = (stats["rx_bytes"] * 10.0) / elapsed / 1e6 if elapsed > 0 else 0.0
    passed = (stats["mismatches"] == 0 and stats["timeouts"] == 0 and stats["rx_bytes"] == stats["tx_bytes"] and stats["rx_bytes"] > 0)
    summary = (
        f"PORT={PORT} BAUD={BAUD} DURATION={elapsed:.2f}s\n"
        f"TX_BYTES={stats['tx_bytes']} ({stats['tx_bytes']/1e6:.2f} MB)\n"
        f"RX_BYTES={stats['rx_bytes']} ({stats['rx_bytes']/1e6:.2f} MB)\n"
        f"CHUNKS={stats['chunks']} EFF_MBPS={eff_mbps:.2f}\n"
        f"MISMATCHES={stats['mismatches']} TIMEOUTS={stats['timeouts']}\n"
        f"FIRST_ERR={stats['first_err']}\n"
        f"STATUS={'PASS' if passed else 'FAIL'}\n"
    )
    print("\n=== FINAL SUMMARY ===\n" + summary, flush=True)
    with open(OUT_LOG, "w", encoding="utf-8") as f:
        f.write(summary)
    sys.exit(0 if passed else 1)

if __name__ == "__main__":
    main()
