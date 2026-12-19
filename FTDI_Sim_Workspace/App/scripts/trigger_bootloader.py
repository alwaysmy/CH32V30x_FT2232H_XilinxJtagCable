#!/usr/bin/env python3
"""触发设备进入 bootloader 模式，不下载固件"""
import usb.core
import time

# 查找 FTDI 设备 (APP 模式)
dev = usb.core.find(idVendor=0x0403, idProduct=0x6014)
if dev is None:
    print("未找到 FTDI 设备 (VID:0403 PID:6014)")
    exit(1)

print("发送 bootloader 触发命令...")
try:
    dev.ctrl_transfer(0x40, 0x93, 0x5AA5, 0x5AA5, None)
except Exception:
    pass  # 设备复位导致 I/O 错误，正常

print("等待设备进入 bootloader 模式...")
time.sleep(3)

print("触发命令已发送。")
print("注意：Windows 下 PyUSB 不能可靠检测 WCH IAP (VID:4348 PID:55E0)，")
print("请使用 WCHIAPToolCLI 验证：")
print(
    r"D:\MyProjects\EmoeR_D\EmoeDAQ\2_PC_APPS\WCH_IAP_TOOL\WCHIAPToolCLI\bin\Debug\net9.0\WCHIAPToolCLI.exe --info"
)
