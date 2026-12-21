#!/usr/bin/env python3
"""触发设备进入 bootloader 模式，不下载固件（带调试）"""
import usb.core
import usb.util
import time

IAP_CLI = r"D:\MyProjects\EmoeR_D\EmoeDAQ\2_PC_APPS\WCH_IAP_TOOL\WCHIAPToolCLI\bin\Debug\net9.0\WCHIAPToolCLI.exe"

print("1. 查找 FTDI 设备 (VID:0403 PID:6014)...")
dev = usb.core.find(idVendor=0x0403, idProduct=0x6014)
if dev is None:
    print("   未找到")
    # 列出所有 USB 设备
    print("\n所有 USB 设备:")
    for d in usb.core.find(find_all=True):
        try:
            print(f"   VID:0x{d.idVendor:04X} PID:0x{d.idProduct:04X}")
        except:
            pass
    exit(1)

print(f"   找到设备: {dev}")
print(f"   Manufacturer: {usb.util.get_string(dev, dev.iManufacturer) if dev.iManufacturer else 'N/A'}")
print(f"   Product: {usb.util.get_string(dev, dev.iProduct) if dev.iProduct else 'N/A'}")

print("\n2. 发送 bootloader 触发命令 (0x40, 0x93, 0x5AA5, 0x5AA5)...")
try:
    # detach kernel driver first
    try:
        if dev.is_kernel_driver_active(0):
            dev.detach_kernel_driver(0)
            print("   已分离内核驱动")
    except:
        pass

    result = dev.ctrl_transfer(0x40, 0x93, 0x5AA5, 0x5AA5, None, timeout=1000)
    print(f"   ctrl_transfer 返回: {result}")
except usb.core.USBError as e:
    if "Pipe error" in str(e) or "broken pipe" in str(e):
        print(f"   管道断开（设备已复位，预期行为）")
    else:
        print(f"   USB错误: {e}")

print("\n3. 等待设备复位...")
time.sleep(3)
print("   触发命令已发送。")
print("   注意：Windows 下 PyUSB 不能可靠检测 WCH IAP (VID:4348 PID:55E0)。")
print("   请用 PowerShell 验证 IAP：")
print(f"   & '{IAP_CLI}' --info")

print("\n4. 当前所有 USB 设备状态:")
for d in usb.core.find(find_all=True):
    try:
        print(f"   VID:0x{d.idVendor:04X} PID:0x{d.idProduct:04X}")
    except:
        pass
