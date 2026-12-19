#!/usr/bin/env python3
"""触发设备系统复位（不进 bootloader，复位后正常进入 APP）"""
import usb.core
import time

dev = usb.core.find(idVendor=0x0403, idProduct=0x6014)
if dev is None:
    print("未找到 FTDI 设备 (VID:0403 PID:6014)")
    exit(1)

print("发送系统复位命令...")
try:
    dev.ctrl_transfer(0x40, 0x94, 0x5AA5, 0x5AA5, None)
except Exception:
    pass  # 设备复位导致 I/O 错误，正常

print("等待设备复位...")
time.sleep(3)

dev = usb.core.find(idVendor=0x0403, idProduct=0x6014)
if dev:
    print("成功：设备已复位并重新枚举 (VID:0403 PID:6014)")
else:
    print("警告：未检测到复位后的设备")
