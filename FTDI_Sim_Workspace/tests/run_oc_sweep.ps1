$sysFile = "App/User/system_ch32v30x.c"
$orig = Get-Content -Raw $sysFile
$openocd = "C:\MounRiver\MounRiver_Studio3\resources\app\resources\win32\components\WCH\OpenOCD\OpenOCD\bin\openocd.exe"
$cfg = "C:\MounRiver\MounRiver_Studio3\resources\app\resources\win32\components\WCH\OpenOCD\OpenOCD\bin\wch-riscv.cfg"
$vivado = "C:\Xilinx\Vivado\2023.1\bin\vivado.bat"

try {
    foreach ($mhz in @(168, 192, 216)) {
        $tck = [int]($mhz / 4)
        Write-Host "`n========================================================"
        Write-Host "=== TESTING OC_TEST_MHZ=$mhz MHz (SPI1 /4 = $tck MHz) ==="
        Write-Host "========================================================"
        $patched = "#define OC_TEST_MHZ $mhz`r`n" + $orig
        Set-Content -NoNewline -Path $sysFile -Value $patched

        cmake --build App/build -j | Out-Null
        if ($LASTEXITCODE -ne 0) { Write-Host "BUILD FAILED at $mhz MHz"; continue }

        & $openocd -f $cfg -f tests/flash_all.tcl 2>&1 | Select-String -Pattern "Error|fail|verified|finished" | ForEach-Object { Write-Host "  [OCD] $_" }
        Start-Sleep -Seconds 2

        $out = & $vivado -mode batch -nojournal -nolog -source tests/vivado_36m_test.tcl 2>&1
        $rc = $LASTEXITCODE
        $out | Select-String -Pattern "Run |VIO|ILA|PASSED|ERROR|no longer|mismatch" | ForEach-Object { Write-Host "  [VIV] $_" }
        Write-Host "  => RESULT @ ${mhz}MHz (TCK=${tck}MHz): exit_code=$rc"
    }
} finally {
    Set-Content -NoNewline -Path $sysFile -Value $orig
    Write-Host "`n=== Restored system_ch32v30x.c to stock 144 MHz ==="
}
