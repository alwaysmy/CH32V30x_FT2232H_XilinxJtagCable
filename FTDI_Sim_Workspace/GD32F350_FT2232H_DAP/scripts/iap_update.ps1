param(
    [string]$FirmwareFile = "",
    [string]$Python = "C:\Users\AlwaysTS\AppData\Local\Programs\Python\Python311\python.exe"
)

$ErrorActionPreference = "Stop"
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path

$IapCli = "D:\MyProjects\EmoeR_D\EmoeDAQ\2_PC_APPS\WCH_IAP_TOOL\WCHIAPToolCLI\bin\Debug\net9.0\WCHIAPToolCLI.exe"
$TriggerScript = Join-Path $scriptDir "trigger_bootloader.py"
$CheckScript = Join-Path $scriptDir "check_mode.py"

if (-not $FirmwareFile) {
    $FirmwareFile = Join-Path (Resolve-Path "$scriptDir\..\build") "CH32V30x_JtagCable.hex"
}

foreach ($f in @($FirmwareFile, $IapCli, $TriggerScript, $CheckScript, $Python)) {
    if (-not (Test-Path $f)) { Write-Error "Missing: $f"; exit 1 }
}

& $Python $CheckScript 2>&1 | Out-Null
$initMode = $LASTEXITCODE
if ($initMode -eq 2) { Write-Error "No USB device found"; exit 1 }

Write-Host "=== IAP Update ===" -ForegroundColor Cyan

if ($initMode -eq 0) {
    Write-Host "[1] Trigger bootloader..." -ForegroundColor Yellow
    & $Python $TriggerScript 2>&1
    if ($LASTEXITCODE -ne 0) { Write-Error "Trigger failed"; exit 1 }
    Write-Host "  OK" -ForegroundColor Green
} else {
    Write-Host "[1] Already in bootloader mode" -ForegroundColor Yellow
}

Write-Host "[2] IAP CLI flashing..." -ForegroundColor Yellow
& $IapCli -f $FirmwareFile --no-wait --timeout 300000 2>&1
if ($LASTEXITCODE -ne 0) { Write-Error "IAP failed"; exit 1 }
Write-Host "  OK" -ForegroundColor Green

Write-Host "[3] Waiting for device..." -ForegroundColor Yellow
Start-Sleep -Seconds 5

$retries = 0
while ($retries -lt 10) {
    & $Python $CheckScript 2>&1 | Out-Null
    $mode = $LASTEXITCODE
    if ($mode -eq 0) {
        Write-Host "  App mode (0403:6014)" -ForegroundColor Green
        break
    }
    $retries++
    Start-Sleep -Seconds 1
}

if ($mode -eq 1) {
    Write-Host "  Stuck in bootloader, wlink reset..." -ForegroundColor Yellow
    wlink reset 2>&1 | Out-Null
    Start-Sleep -Seconds 8
    & $Python $CheckScript 2>&1 | Out-Null
    if ($LASTEXITCODE -eq 0) {
        Write-Host "  App mode (0403:6014)" -ForegroundColor Green
    } else {
        Write-Error "Still not in app mode"
        exit 1
    }
} elseif ($mode -eq 2) {
    Write-Error "Device lost"
    exit 1
}

Write-Host "=== IAP Update Complete ===" -ForegroundColor Cyan
