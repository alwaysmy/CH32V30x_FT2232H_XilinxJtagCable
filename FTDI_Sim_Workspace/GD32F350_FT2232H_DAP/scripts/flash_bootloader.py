#!/usr/bin/env python3
"""全自动升级：触发 bootloader → 烧录 → 验证 APP 枚举"""
import usb.core
import subprocess
import time
import sys

CLI = r"D:\MyProjects\EmoeR_D\EmoeDAQ\2_PC_APPS\WCH_IAP_TOOL\WCHIAPToolCLI\bin\Debug\net9.0\WCHIAPToolCLI.exe"
HEX = r"D:\MyProjects\2_MyDesigns\MCU_JTAG_Simulator\1_Fw\CH32V30x_JtagCable\build\CH32V30x_JtagCable.hex"

def trigger_bootloader():
    dev = usb.core.find(idVendor=0x0403, idProduct=0x6014)
    if dev is None:
        print("FTDI 设备未找到；若已进入 IAP，请用 WCHIAPToolCLI --info 确认")
        return False
    try:
        dev.ctrl_transfer(0x40, 0x93, 0x5AA5, 0x5AA5, None)
    except:
        pass
    print("触发命令已发送")
    time.sleep(3)
    return True

def flash_app():
    r = subprocess.run([CLI, "--file", HEX, "--no-wait"], capture_output=True, text=True)
    print(r.stdout)
    if r.returncode != 0:
        print(f"烧录失败: {r.stderr}", file=sys.stderr)
        return False
    return True

if __name__ == "__main__":
    print("=== 1. 触发 bootloader ===")
    trigger_bootloader()
    print("Bootloader 状态请用 PowerShell 检查：")
    print(f"& '{CLI}' --info")
    print()

    print("=== 2. 烧录 APP ===")
    if not flash_app():
        sys.exit(1)

    time.sleep(3)
    dev = usb.core.find(idVendor=0x0403, idProduct=0x6014)
    print(f"FTDI 已恢复: {dev is not None}")
