$sysFile = "App/User/system_ch32v30x.c"
$orig = Get-Content -Raw $sysFile
$openocd = "C:\MounRiver\MounRiver_Studio3\resources\app\resources\win32\components\WCH\OpenOCD\OpenOCD\bin\openocd.exe"
$cfg = "C:\MounRiver\MounRiver_Studio3\resources\app\resources\win32\components\WCH\OpenOCD\OpenOCD\bin\wch-riscv.cfg"
$py = "C:\Users\AlwaysTS\AppData\Local\Programs\Python\Python311\python.exe"

$pyScript = @'
import sys, time
from pyocd.core.helpers import ConnectHelper

mhz = int(sys.argv[1])
freqs = [mhz * 1000000 // 8, mhz * 1000000 // 4]
pat64k = [((i * 0x26544357) & 0xFFFFFFFF) for i in range(16384)]
for f in freqs:
    try:
        with ConnectHelper.session_with_chosen_probe(unique_id="XL1549C1W", target_override="rp2040", frequency=f, connect_mode="attach", blocking=False) as s:
            t = s.board.target
            t0 = time.perf_counter()
            t.write_memory_block32(0x20004000, pat64k)
            t.flush()
            tw = time.perf_counter() - t0
            t0 = time.perf_counter()
            got = t.read_memory_block32(0x20004000, len(pat64k))
            tr = time.perf_counter() - t0
            ok = (got == pat64k)
            print(f"  [OC={mhz}MHz] SWCLK={f/1e6:5.1f}MHz: {'PASS' if ok else 'MISMATCH'} | 64KB rd={64/tr:6.1f} KiB/s | wr={64/tw:6.1f} KiB/s", flush=True)
    except Exception as e:
        print(f"  [OC={mhz}MHz] SWCLK={f/1e6:5.1f}MHz: FAIL {e!r}", flush=True)
'@
Set-Content -Path "tests/_tmp_rp2040_oc.py" -Value $pyScript

try {
    foreach ($mhz in @(168, 192, 216)) {
        Write-Host "`n=== Testing OC_TEST_MHZ=$mhz MHz ==="
        $patched = "#define OC_TEST_MHZ $mhz`r`n" + $orig
        Set-Content -NoNewline -Path $sysFile -Value $patched
        cmake --build App/build -j | Out-Null
        if ($LASTEXITCODE -ne 0) { Write-Host "  BUILD FAILED"; continue }
        & $openocd -f $cfg -f tests/flash_all.tcl 2>&1 | Out-Null
        Start-Sleep -Seconds 2
        & $py tests/_tmp_rp2040_oc.py $mhz
    }
} finally {
    Set-Content -NoNewline -Path $sysFile -Value $orig
    Remove-Item -ErrorAction SilentlyContinue "tests/_tmp_rp2040_oc.py"
    Write-Host "`n=== Restoring stock 144 MHz firmware ==="
    cmake --build App/build -j | Out-Null
    & $openocd -f $cfg -f tests/flash_all.tcl 2>&1 | Out-Null
    Start-Sleep -Seconds 2
    Write-Host "=== Stock 144 MHz restored ==="
}
