@echo off
setlocal

REM ============================================================================
REM XLink Production Provisioning Script (WCH-LinkE: Bootloader + App)
REM Prefers WCH OpenOCD (MounRiver Studio, native WCH-LinkE v2.18+ support)
REM and falls back to bundled tools\production\wlink.exe.
REM
REM Usage:
REM   provision_wlink.bat [ProbeIndex] [BootloaderHex] [AppHex]
REM Examples:
REM   provision_wlink.bat 0
REM   provision_wlink.bat 0 Bootloader\build\CH32V30x_IAP.hex App\build_a7\CH32V30x_JtagCable.hex
REM ============================================================================

set "SCRIPT_DIR=%~dp0"
set "WLINK=%SCRIPT_DIR%wlink.exe"
set "OPENOCD=C:\MounRiver\MounRiver_Studio3\resources\app\resources\win32\components\WCH\OpenOCD\OpenOCD\bin\openocd.exe"
set "OPENOCD_CFG=C:\MounRiver\MounRiver_Studio3\resources\app\resources\win32\components\WCH\OpenOCD\OpenOCD\bin\wch-riscv.cfg"

set "PROBE_IDX=%~1"
if "%PROBE_IDX%"=="" set "PROBE_IDX=0"

set "BL_HEX=%~2"
if "%BL_HEX%"=="" set "BL_HEX=%SCRIPT_DIR%..\..\Bootloader\build\CH32V30x_IAP.hex"

set "APP_HEX=%~3"
if "%APP_HEX%"=="" set "APP_HEX=%SCRIPT_DIR%..\..\App\build\CH32V30x_JtagCable.hex"

if not exist "%BL_HEX%" (
    echo [ERROR] Bootloader HEX not found: "%BL_HEX%"
    exit /b 1
)
if not exist "%APP_HEX%" (
    echo [ERROR] App HEX not found: "%APP_HEX%"
    exit /b 1
)

set "BL_OCD=%BL_HEX:\=/%"
set "APP_OCD=%APP_HEX:\=/%"

if exist "%OPENOCD%" (
    if exist "%OPENOCD_CFG%" (
        echo ============================================================================
        echo [OpenOCD] Flashing Bootloader + App via WCH-LinkE #%PROBE_IDX%...
        echo   Bootloader: "%BL_HEX%"
        echo   App       : "%APP_HEX%"
        echo ============================================================================
        "%OPENOCD%" -f "%OPENOCD_CFG%" -c "wlink_set_index %PROBE_IDX%" -c "init" -c "halt" -c "flash erase_sector wch_riscv 0 last" -c "flash write_image \"%BL_OCD%\"" -c "verify_image \"%BL_OCD%\"" -c "flash write_image \"%APP_OCD%\"" -c "verify_image \"%APP_OCD%\"" -c "reset run" -c "shutdown"
        if errorlevel 1 (
            echo [ERROR] WCH OpenOCD provisioning failed. Ensure only one WCH-LinkE is connected at index 0.
            exit /b 1
        )
        echo [OK] Provisioning complete via WCH OpenOCD - Bootloader and App verified and reset.
        exit /b 0
    )
)

if not exist "%WLINK%" (
    echo [ERROR] Neither WCH OpenOCD nor bundled wlink.exe was found.
    exit /b 1
)

echo ============================================================================
echo [1/4] Checking WCH-LinkE #%PROBE_IDX% and target MCU via wlink.exe...
echo ============================================================================
"%WLINK%" -d %PROBE_IDX% status
if errorlevel 1 (
    echo [ERROR] WCH-LinkE #%PROBE_IDX% failed to detect MCU. Check SWDIO/SWCLK/GND and power.
    exit /b 1
)

echo ============================================================================
echo [2/4] Erasing target Flash...
echo ============================================================================
"%WLINK%" -d %PROBE_IDX% erase
if errorlevel 1 (
    echo [ERROR] Flash erase failed.
    exit /b 1
)

echo ============================================================================
echo [3/4] Flashing Bootloader (0x08000000): "%BL_HEX%"
echo ============================================================================
"%WLINK%" -d %PROBE_IDX% flash "%BL_HEX%" --no-detach
if errorlevel 1 (
    echo [ERROR] Bootloader flash failed.
    exit /b 1
)

echo ============================================================================
echo [4/4] Flashing App (0x08005000): "%APP_HEX%"
echo ============================================================================
"%WLINK%" -d %PROBE_IDX% flash "%APP_HEX%"
if errorlevel 1 (
    echo [ERROR] App flash failed.
    exit /b 1
)

"%WLINK%" -d %PROBE_IDX% reset
if errorlevel 1 (
    echo [ERROR] Target reset failed after flashing.
    exit /b 1
)
echo [OK] Provisioning complete via wlink.exe (Bootloader + App flashed and target reset).
exit /b 0


