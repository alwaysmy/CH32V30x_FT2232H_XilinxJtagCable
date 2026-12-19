#!/usr/bin/env python3
"""
FTLINK-CH32V30x Standalone Firmware Upgrader (CLI + Tkinter GUI)

Features:
  - Zero driver swap: talks to FTLINK over stock Windows FTDI D2XX (ftd2xx.dll)
  - Lists all FTDI devices and auto-identifies FTLINK adapters by Serial Number
  - Queries live App + Bootloader versions, USB speed, and compile flags via MPSSE 0xF0
  - Soft-triggers Bootloader mode on a specific Serial Number (no button/WCH-Link needed)
  - Flashes .hex or .bin via WCHIAPToolCLI.exe (if available) or built-in CH375DLL64 IAP engine
  - Verifies App re-enumeration and healthy boot after flashing

Usage:
  python tools/ftlink_upgrader.py --list
  python tools/ftlink_upgrader.py --info [--sn FTxxxxxxA]
  python tools/ftlink_upgrader.py --trigger-only [--sn FTxxxxxxA]
  python tools/ftlink_upgrader.py --flash App/build/CH32V30x_JtagCable.hex [--sn FTxxxxxxA]
  python tools/ftlink_upgrader.py --gui
"""

import argparse
import ctypes
from ctypes import byref, c_char, c_char_p, c_uint8, c_uint16, c_uint32, c_ulong, c_void_p
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
from pathlib import Path

# ---------------------------------------------------------------------------
# Constants
# ---------------------------------------------------------------------------
FT_OK = 0
FT_OPEN_BY_SERIAL_NUMBER = 1
FT_PURGE_RX = 1
FT_PURGE_TX = 2

CMD_QUERY_INFO = bytes([0xF0, 0x5A, 0xA5, 0x1F, 0x00, 0x87])
CMD_ENTER_BL   = bytes([0xF0, 0x5A, 0xA5, 0xB0, 0x07, 0x87])

# WCH IAP Protocol (EP2 OUT / EP2 IN on VID 0x4348 PID 0x55E0)
IAP_CMD_PROM   = 0x80
IAP_CMD_ERASE  = 0x81
IAP_CMD_VERIFY = 0x82
IAP_CMD_END    = 0x83
IAP_CMD_INFO   = 0x85
APP_BASE_ADDR  = 0x08005000

DEFAULT_IAP_CLI_CANDIDATES = [
    Path(__file__).resolve().parent / "WCHIAPToolCLI.exe",
    Path(r"D:\MyProjects\EmoeR_D\EmoeDAQ\2_PC_APPS\WCH_IAP_TOOL\WCHIAPToolCLI\bin\Debug\net9.0\WCHIAPToolCLI.exe"),
]

# ---------------------------------------------------------------------------
# FTDI D2XX ctypes wrapper (zero pip dependencies)
# ---------------------------------------------------------------------------
class D2XX:
    def __init__(self):
        self.dll = None
        for name in ("ftd2xx.dll", "ftd2xx64.dll"):
            try:
                self.dll = ctypes.WinDLL(name)
                break
            except OSError:
                continue
        if self.dll is None:
            raise RuntimeError("未找到 ftd2xx.dll，请先安装 FTDI 官方驱动 (CDM)")

        self.dll.FT_CreateDeviceInfoList.argtypes = [ctypes.POINTER(c_ulong)]
        self.dll.FT_CreateDeviceInfoList.restype = c_ulong

        self.dll.FT_GetDeviceInfoDetail.argtypes = [
            c_ulong, ctypes.POINTER(c_ulong), ctypes.POINTER(c_ulong),
            ctypes.POINTER(c_ulong), ctypes.POINTER(c_ulong),
            c_char_p, c_char_p, ctypes.POINTER(c_void_p)
        ]
        self.dll.FT_GetDeviceInfoDetail.restype = c_ulong

        self.dll.FT_OpenEx.argtypes = [c_void_p, c_ulong, ctypes.POINTER(c_void_p)]
        self.dll.FT_OpenEx.restype = c_ulong

        self.dll.FT_Close.argtypes = [c_void_p]
        self.dll.FT_Close.restype = c_ulong

        self.dll.FT_ResetDevice.argtypes = [c_void_p]
        self.dll.FT_ResetDevice.restype = c_ulong

        self.dll.FT_SetTimeouts.argtypes = [c_void_p, c_ulong, c_ulong]
        self.dll.FT_SetTimeouts.restype = c_ulong

        self.dll.FT_SetLatencyTimer.argtypes = [c_void_p, c_uint8]
        self.dll.FT_SetLatencyTimer.restype = c_ulong

        self.dll.FT_SetBitMode.argtypes = [c_void_p, c_uint8, c_uint8]
        self.dll.FT_SetBitMode.restype = c_ulong

        self.dll.FT_Purge.argtypes = [c_void_p, c_ulong]
        self.dll.FT_Purge.restype = c_ulong

        self.dll.FT_Write.argtypes = [c_void_p, c_void_p, c_ulong, ctypes.POINTER(c_ulong)]
        self.dll.FT_Write.restype = c_ulong

        self.dll.FT_Read.argtypes = [c_void_p, c_void_p, c_ulong, ctypes.POINTER(c_ulong)]
        self.dll.FT_Read.restype = c_ulong

        self.dll.FT_GetQueueStatus.argtypes = [c_void_p, ctypes.POINTER(c_ulong)]
        self.dll.FT_GetQueueStatus.restype = c_ulong

    def list_devices(self):
        num = c_ulong(0)
        st = self.dll.FT_CreateDeviceInfoList(byref(num))
        if st != FT_OK:
            raise RuntimeError(f"FT_CreateDeviceInfoList failed: {st}")
        devs = []
        for i in range(num.value):
            flags = c_ulong(0)
            dtype = c_ulong(0)
            dev_id = c_ulong(0)
            loc_id = c_ulong(0)
            sn_buf = ctypes.create_string_buffer(64)
            desc_buf = ctypes.create_string_buffer(64)
            handle = c_void_p(0)
            st = self.dll.FT_GetDeviceInfoDetail(
                i, byref(flags), byref(dtype), byref(dev_id), byref(loc_id),
                sn_buf, desc_buf, byref(handle)
            )
            if st == FT_OK:
                vid = (dev_id.value >> 16) & 0xFFFF
                pid = dev_id.value & 0xFFFF
                sn = sn_buf.value.decode("ascii", errors="replace")
                desc = desc_buf.value.decode("ascii", errors="replace")
                is_ftlink = (
                    ("REV1A_22" in desc.upper())
                    or ("REV1B_66" in desc.upper())
                    or ("REV1B_46" in desc.upper())
                    or ("FTLINK" in desc.upper() and sn != "2025100501")
                    or sn.startswith("FT")
                )
                devs.append({
                    "index": i,
                    "flags": flags.value,
                    "vid": vid,
                    "pid": pid,
                    "loc_id": loc_id.value,
                    "serial": sn,
                    "description": desc,
                    "is_ftlink": is_ftlink,
                })
        return devs

    def open_mpsse(self, serial: str):
        h = c_void_p(0)
        sn_bytes = serial.encode("ascii")
        st = self.dll.FT_OpenEx(ctypes.c_char_p(sn_bytes), FT_OPEN_BY_SERIAL_NUMBER, byref(h))
        if st != FT_OK:
            raise RuntimeError(f"无法打开设备 SN={serial} (FT_STATUS={st})")
        try:
            self.dll.FT_ResetDevice(h)
            self.dll.FT_SetTimeouts(h, 1500, 1500)
            self.dll.FT_SetLatencyTimer(h, 2)
            self.dll.FT_SetBitMode(h, 0x00, 0x00)
            time.sleep(0.02)
            self.dll.FT_SetBitMode(h, 0x00, 0x02)
            time.sleep(0.02)
            self.dll.FT_Purge(h, FT_PURGE_RX | FT_PURGE_TX)
            return h
        except Exception:
            self.dll.FT_Close(h)
            raise

    def write(self, h, data: bytes) -> int:
        written = c_ulong(0)
        buf = ctypes.create_string_buffer(data, len(data))
        st = self.dll.FT_Write(h, buf, len(data), byref(written))
        if st != FT_OK:
            raise RuntimeError(f"FT_Write failed: {st}")
        return written.value

    def read_exact(self, h, n: int, timeout_s: float = 1.5) -> bytes:
        deadline = time.monotonic() + timeout_s
        out = bytearray()
        while len(out) < n and time.monotonic() < deadline:
            avail = c_ulong(0)
            self.dll.FT_GetQueueStatus(h, byref(avail))
            want = min(n - len(out), max(avail.value, 1))
            if avail.value == 0:
                time.sleep(0.01)
                continue
            buf = ctypes.create_string_buffer(want)
            got = c_ulong(0)
            st = self.dll.FT_Read(h, buf, want, byref(got))
            if st != FT_OK:
                raise RuntimeError(f"FT_Read failed: {st}")
            if got.value > 0:
                out.extend(buf.raw[:got.value])
        return bytes(out)

    def close(self, h):
        if h:
            self.dll.FT_Close(h)


def parse_info_packet(pkt: bytes) -> dict:
    if len(pkt) != 16 or pkt[0] != 0xAC or pkt[1] != 0xF0 or pkt[15] != 0x55:
        raise RuntimeError(f"设备返回了非预期的版本包 (可能不是 FTLINK v1.4.0+ 固件): {pkt.hex(' ')}")
    app_ver = f"{pkt[2]}.{pkt[3]}.{pkt[4]}"
    bl_ver = f"{pkt[5]}.{pkt[6]}.{pkt[7]}"
    flags = pkt[8]
    extra_map = {0: "NONE", 1: "HID", 2: "WINUSB"}
    uid_hash = (pkt[10] << 24) | (pkt[11] << 16) | (pkt[12] << 8) | pkt[13]
    return {
        "app_version": app_ver,
        "bl_version": bl_ver if (pkt[5] or pkt[6] or pkt[7]) else "Legacy (<2.0.0)",
        "hwspi": bool(flags & (1 << 0)),
        "force_fs": bool(flags & (1 << 1)),
        "btn_enable": bool(flags & (1 << 2)),
        "nrst_enable": bool(flags & (1 << 3)),
        "vref_enable": bool(flags & (1 << 4)),
        "uid_serial": bool(flags & (1 << 5)),
        "dev_type": "FT2232H" if (flags & (1 << 6)) else "FT232H",
        "extra_intf": extra_map.get(pkt[9], f"UNKNOWN({pkt[9]})"),
        "uid_hash": f"0x{uid_hash:08X}",
        "usb_speed": "High-Speed (480M)" if pkt[14] == 1 else "Full-Speed (12M)",
    }


def pick_target_serial(d2xx: D2XX, requested_sn: str | None) -> str:
    devs = d2xx.list_devices()
    if requested_sn:
        for d in devs:
            if d["serial"] == requested_sn:
                return requested_sn
        # Allow matching base SN without trailing 'A'
        for d in devs:
            if d["serial"] == requested_sn + "A":
                return d["serial"]
        raise RuntimeError(f"未找到指定序列号的 FTDI 设备: {requested_sn}")

    # Auto-select FTLINK Channel A (PID 0x6010 with JTAG/Channel A, or FT232H FTLINK)
    candidates = [
        d for d in devs
        if d["is_ftlink"] and ("UART" not in d["description"].upper()) and not d["serial"].endswith("B")
    ]
    if len(candidates) == 1:
        return candidates[0]["serial"]
    if len(candidates) == 0:
        raise RuntimeError("未自动检测到 FTLINK 设备，请使用 --list 查看并通过 --sn 指定序列号")
    sn_list = ", ".join(c["serial"] for c in candidates)
    raise RuntimeError(f"检测到多个 FTLINK 设备 ({sn_list})，请使用 --sn 明确指定目标设备")


def query_device_info(d2xx: D2XX, serial: str) -> dict:
    h = d2xx.open_mpsse(serial)
    try:
        d2xx.write(h, CMD_QUERY_INFO)
        pkt = d2xx.read_exact(h, 16, timeout_s=1.5)
        info = parse_info_packet(pkt)
        info["serial"] = serial
        return info
    finally:
        d2xx.close(h)


def trigger_bootloader(d2xx: D2XX, serial: str, log=print) -> None:
    log(f"[1/3] 正在通过 D2XX 免驱指令触发设备 {serial} 进入 Bootloader...")
    h = d2xx.open_mpsse(serial)
    try:
        d2xx.write(h, CMD_ENTER_BL)
        ack = d2xx.read_exact(h, 4, timeout_s=1.5)
        if ack != bytes([0xAC, 0xB0, 0x07, 0x55]):
            raise RuntimeError(f"Bootloader 触发未收到有效 ACK: {ack.hex(' ')}")
        log("      设备已确认 ACK，正在复位并重新枚举为 WCH IAP (4348:55E0)...")
    finally:
        d2xx.close(h)


# ---------------------------------------------------------------------------
# Intel HEX -> raw binary helper (for native CH375 fallback)
# ---------------------------------------------------------------------------
def load_firmware_bin(path: Path) -> bytes:
    ext = path.suffix.lower()
    if ext == ".bin":
        return path.read_bytes()
    if ext != ".hex":
        raise RuntimeError(f"不支持的固件格式: {path.suffix} (仅支持 .hex / .bin)")

    chunks = {}
    upper = 0
    for line in path.read_text(encoding="ascii").splitlines():
        line = line.strip()
        if not line or not line.startswith(":"):
            continue
        byte_count = int(line[1:3], 16)
        addr = int(line[3:7], 16)
        rec_type = int(line[7:9], 16)
        data = bytes.fromhex(line[9:9 + byte_count * 2])
        if rec_type == 0x00:
            abs_addr = (upper << 16) + addr
            for i, b in enumerate(data):
                chunks[abs_addr + i] = b
        elif rec_type == 0x04:
            upper = struct.unpack(">H", data)[0]
        elif rec_type == 0x01:
            break
    if not chunks:
        raise RuntimeError("HEX 文件为空")
    min_addr = min(chunks.keys())
    max_addr = max(chunks.keys())
    if min_addr >= APP_BASE_ADDR:
        base = APP_BASE_ADDR
    elif 0x00005000 <= min_addr < 0x08000000:
        base = 0x00005000
    else:
        raise RuntimeError(f"固件起始地址 0x{min_addr:08X} 位于 Bootloader 保护区 (<0x5000)，拒绝刷写以防变砖")
    out = bytearray(b"\xFF" * (max_addr - base + 1))
    for a, b in chunks.items():
        out[a - base] = b
    return bytes(out)


def find_iap_cli(user_path: str | None) -> Path | None:
    if user_path:
        p = Path(user_path)
        if not p.is_file():
            raise RuntimeError(f"指定的 WCHIAPToolCLI 不存在: {p}")
        return p
    which = shutil.which("WCHIAPToolCLI.exe")
    if which:
        return Path(which)
    for cand in DEFAULT_IAP_CLI_CANDIDATES:
        if cand.is_file():
            return cand
    return None


def flash_via_ch375_native(fw_path: Path, log=print) -> None:
    dll = None
    for name in ("CH375DLL64.dll", "CH375DLL.dll"):
        try:
            dll = ctypes.WinDLL(name)
            break
        except OSError:
            continue
    if dll is None:
        raise RuntimeError("未找到 WCHIAPToolCLI.exe 且系统缺少 CH375DLL64.dll，请通过 --iap-cli 指定刷写工具或安装 WCH CH372/CH375 驱动")

    fw_data = load_firmware_bin(fw_path)
    log(f"      已加载固件 {fw_path.name} ({len(fw_data)} 字节)，等待 CH375 IAP 设备就绪...")

    dll.CH375OpenDevice.argtypes = [c_ulong]
    dll.CH375OpenDevice.restype = c_void_p
    dll.CH375CloseDevice.argtypes = [c_ulong]
    dll.CH375SetTimeout.argtypes = [c_ulong, c_ulong, c_ulong]
    dll.CH375WriteData.argtypes = [c_ulong, c_void_p, ctypes.POINTER(c_ulong)]
    dll.CH375WriteData.restype = c_ulong
    dll.CH375ReadData.argtypes = [c_ulong, c_void_p, ctypes.POINTER(c_ulong)]
    dll.CH375ReadData.restype = c_ulong

    dev_idx = 0
    opened = False
    deadline = time.monotonic() + 8.0
    while time.monotonic() < deadline:
        h = dll.CH375OpenDevice(dev_idx)
        if h and h != 0xFFFFFFFFFFFFFFFF and h != 0xFFFFFFFF:
            opened = True
            break
        time.sleep(0.25)
    if not opened:
        raise RuntimeError("等待 WCH IAP 设备 (4348:55E0) 超时")

    try:
        dll.CH375SetTimeout(dev_idx, 3000, 3000)

        def xfer(pkt: bytes, expect_rx: int = 2) -> bytes:
            wlen = c_ulong(len(pkt))
            wbuf = ctypes.create_string_buffer(pkt, len(pkt))
            if not dll.CH375WriteData(dev_idx, wbuf, byref(wlen)):
                raise RuntimeError("CH375WriteData 失败")
            if expect_rx == 0:
                return b""
            rbuf = ctypes.create_string_buffer(64)
            rlen = c_ulong(64)
            if not dll.CH375ReadData(dev_idx, rbuf, byref(rlen)):
                raise RuntimeError("CH375ReadData 失败")
            return rbuf.raw[:rlen.value]

        # 1. Query Bootloader V2.0 info (optional)
        try:
            r = xfer(bytes([IAP_CMD_INFO, 0x00]), expect_rx=32)
            if len(r) >= 16 and struct.unpack_from("<I", r, 0)[0] == 0x4654424C:
                log(f"      Bootloader 握手成功: V{r[4]}.{r[5]}.{r[6]}")
        except Exception:
            pass

        # 2. Erase
        log("      [IAP] 正在擦除准备...")
        r = xfer(bytes([IAP_CMD_ERASE, 0x00]))
        if len(r) < 2 or r[1] != 0x00:
            raise RuntimeError(f"CMD_IAP_ERASE 失败: {r.hex(' ')}")

        # 3. Program (62 bytes per chunk)
        log("      [IAP] 正在烧录 Flash...")
        total = len(fw_data)
        offset = 0
        while offset < total:
            chunk = fw_data[offset:offset + 62]
            pkt = bytes([IAP_CMD_PROM, len(chunk)]) + chunk
            r = xfer(pkt)
            if len(r) < 2 or r[1] != 0x00:
                raise RuntimeError(f"CMD_IAP_PROM 失败 @ 0x{offset:X}: {r.hex(' ')}")
            offset += len(chunk)

        # 4. Verify (56 bytes per chunk)
        log("      [IAP] 正在校验 Flash...")
        offset = 0
        while offset < total:
            chunk = fw_data[offset:offset + 56]
            addr_bytes = struct.pack("<I", APP_BASE_ADDR + offset)
            pkt = bytes([IAP_CMD_VERIFY, len(chunk)]) + addr_bytes + chunk
            r = xfer(pkt)
            if len(r) < 2 or r[1] != 0x00:
                raise RuntimeError(f"CMD_IAP_VERIFY 失败 @ 0x{offset:X}: {r.hex(' ')}")
            offset += len(chunk)

        # 5. End & jump to App
        log("      [IAP] 校验通过，发送 END 并跳转至新固件...")
        xfer(bytes([IAP_CMD_END, 0x00]), expect_rx=0)
    finally:
        dll.CH375CloseDevice(dev_idx)


def flash_firmware(d2xx: D2XX, serial: str | None, fw_path: Path, iap_cli: str | None = None,
                   already_in_bl: bool = False, log=print) -> dict | None:
    if not fw_path.is_file():
        raise RuntimeError(f"固件文件不存在: {fw_path}")

    # Validate address safety before touching hardware
    load_firmware_bin(fw_path)

    target_sn = None
    if not already_in_bl:
        target_sn = pick_target_serial(d2xx, serial)
        trigger_bootloader(d2xx, target_sn, log=log)
        time.sleep(1.5)

    cli_path = find_iap_cli(iap_cli)
    log(f"[2/3] 正在烧录固件: {fw_path.name} ...")
    if cli_path is not None:
        cmd = [
            str(cli_path),
            "--file", str(fw_path.resolve()),
            "--vid-pid", "4348:55E0",
            "--auto",
            "--no-wait",
            "--timeout", "60000",
        ]
        log(f"      调用 {cli_path.name} ...")
        res = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace")
        for line in (res.stdout or "").splitlines():
            if line.strip():
                log(f"      {line}")
        if res.returncode != 0:
            err = (res.stderr or "").strip()
            raise RuntimeError(f"WCHIAPToolCLI 烧录失败 (exit={res.returncode}): {err}")
    else:
        flash_via_ch375_native(fw_path, log=log)

    log("[3/3] 等待新固件重启并确认健康状态...")
    time.sleep(2.0)
    deadline = time.monotonic() + 8.0
    while time.monotonic() < deadline:
        try:
            sn = target_sn if target_sn else pick_target_serial(d2xx, serial)
            info = query_device_info(d2xx, sn)
            log(f"      升级成功! SN={info['serial']} | App V{info['app_version']} | BL V{info['bl_version']} | {info['usb_speed']}")
            return info
        except Exception:
            time.sleep(0.4)
    log("      固件已烧录完成，但未能自动回读新版本（若新固件更改了序列号或未启用 0xF0，属正常现象）。")
    return None


# ---------------------------------------------------------------------------
# Optional Tkinter GUI (--gui)
# ---------------------------------------------------------------------------
def launch_gui():
    import tkinter as tk
    from tkinter import filedialog, messagebox, scrolledtext, ttk

    root = tk.Tk()
    root.title("FTLINK-CH32V30x 固件升级工具")
    root.geometry("680x480")
    root.resizable(True, True)

    d2xx = D2XX()
    sn_var = tk.StringVar()
    fw_var = tk.StringVar()
    info_var = tk.StringVar(value="未查询设备信息")

    def append_log(msg: str):
        def _do():
            log_box.configure(state="normal")
            log_box.insert("end", msg + "\n")
            log_box.see("end")
            log_box.configure(state="disabled")
        root.after(0, _do)

    def refresh_devices():
        try:
            devs = d2xx.list_devices()
            ch_a = [d for d in devs if not d["serial"].endswith("B")]
            items = [f"{d['serial']}  ({d['description']}, {d['vid']:04X}:{d['pid']:04X})" for d in ch_a]
            combo["values"] = items
            if items:
                # Prefer FTLINK device
                pick = 0
                for idx, d in enumerate(ch_a):
                    if d["is_ftlink"]:
                        pick = idx
                        break
                combo.current(pick)
            append_log(f"已刷新设备列表，共发现 {len(ch_a)} 个通道 A / 单通道 FTDI 设备。")
        except Exception as e:
            append_log(f"[错误] 刷新设备失败: {e}")

    def selected_sn() -> str | None:
        raw = sn_var.get().strip()
        return raw.split()[0] if raw else None

    def on_query():
        sn = selected_sn()
        if not sn:
            messagebox.showwarning("提示", "请先选择目标设备")
            return
        try:
            info = query_device_info(d2xx, sn)
            summary = (
                f"App V{info['app_version']} | BL V{info['bl_version']} | "
                f"{info['dev_type']} ({info['extra_intf']}) | {info['usb_speed']}"
            )
            info_var.set(summary)
            append_log(f"[信息] {sn}: {summary} | UID={info['uid_hash']}")
        except Exception as e:
            info_var.set(f"查询失败: {e}")
            append_log(f"[错误] 查询失败: {e}")

    def on_browse():
        p = filedialog.askopenfilename(
            title="选择 FTLINK 固件文件",
            filetypes=[("Firmware Files", "*.hex *.bin"), ("All Files", "*.*")],
        )
        if p:
            fw_var.set(p)

    def on_trigger():
        sn = selected_sn()
        if not sn:
            messagebox.showwarning("提示", "请先选择目标设备")
            return
        def _work():
            try:
                trigger_bootloader(d2xx, sn, log=append_log)
            except Exception as e:
                append_log(f"[错误] 触发失败: {e}")
        threading.Thread(target=_work, daemon=True).start()

    def on_flash():
        sn = selected_sn()
        fw = fw_var.get().strip()
        if not fw:
            messagebox.showwarning("提示", "请先选择 .hex 或 .bin 固件文件")
            return
        btn_flash.configure(state="disabled")
        def _work():
            try:
                info = flash_firmware(d2xx, sn, Path(fw), log=append_log)
                if info:
                    root.after(0, lambda: info_var.set(
                        f"App V{info['app_version']} | BL V{info['bl_version']} | {info['usb_speed']}"
                    ))
                    root.after(0, lambda: messagebox.showinfo("完成", f"固件升级成功！\n当前版本: App V{info['app_version']} / BL V{info['bl_version']}"))
            except Exception as e:
                append_log(f"[错误] 升级失败: {e}")
                root.after(0, lambda: messagebox.showerror("升级失败", str(e)))
            finally:
                root.after(0, lambda: btn_flash.configure(state="normal"))
        threading.Thread(target=_work, daemon=True).start()

    frm_top = ttk.Frame(root, padding=10)
    frm_top.pack(fill="x")
    ttk.Label(frm_top, text="目标设备:").grid(row=0, column=0, sticky="w")
    combo = ttk.Combobox(frm_top, textvariable=sn_var, width=48, state="readonly")
    combo.grid(row=0, column=1, padx=6, sticky="ew")
    ttk.Button(frm_top, text="刷新", command=refresh_devices).grid(row=0, column=2, padx=2)
    ttk.Button(frm_top, text="查版本", command=on_query).grid(row=0, column=3, padx=2)

    ttk.Label(frm_top, text="固件文件:").grid(row=1, column=0, sticky="w", pady=(8, 0))
    ttk.Entry(frm_top, textvariable=fw_var, width=50).grid(row=1, column=1, padx=6, pady=(8, 0), sticky="ew")
    ttk.Button(frm_top, text="浏览...", command=on_browse).grid(row=1, column=2, columnspan=2, pady=(8, 0), sticky="ew")
    frm_top.columnconfigure(1, weight=1)

    frm_status = ttk.Frame(root, padding=(10, 0, 10, 6))
    frm_status.pack(fill="x")
    ttk.Label(frm_status, textvariable=info_var, foreground="#005A9E").pack(side="left")

    frm_btn = ttk.Frame(root, padding=(10, 4))
    frm_btn.pack(fill="x")
    ttk.Button(frm_btn, text="仅进入 Bootloader", command=on_trigger).pack(side="left", padx=(0, 8))
    btn_flash = ttk.Button(frm_btn, text="一键升级固件", command=on_flash)
    btn_flash.pack(side="left")

    log_box = scrolledtext.ScrolledText(root, height=16, state="disabled", font=("Consolas", 9))
    log_box.pack(fill="both", expand=True, padx=10, pady=(4, 10))

    refresh_devices()
    root.mainloop()


# ---------------------------------------------------------------------------
# Main CLI entry
# ---------------------------------------------------------------------------
def main():
    parser = argparse.ArgumentParser(description="FTLINK-CH32V30x 独立固件升级上位机 (免驱 D2XX 触发 + WCH IAP 刷写)")
    parser.add_argument("--list", action="store_true", help="列出所有已连接的 FTDI 设备")
    parser.add_argument("--sn", type=str, default=None, help="指定目标设备序列号 (如 FTxxxxxxA)")
    parser.add_argument("--info", action="store_true", help="查询目标设备 App/Bootloader 版本与硬件编译选项")
    parser.add_argument("--trigger-only", action="store_true", help="仅触发目标设备进入 Bootloader (不刷写)")
    parser.add_argument("--flash", type=str, default=None, help="一键触发 Bootloader 并刷写指定 .hex/.bin 固件")
    parser.add_argument("--already-in-bl", action="store_true", help="设备已在 Bootloader 模式，跳过 D2XX 触发直接刷写")
    parser.add_argument("--iap-cli", type=str, default=None, help="指定 WCHIAPToolCLI.exe 路径 (可选)")
    parser.add_argument("--gui", action="store_true", help="启动图形界面 (Tkinter)")
    args = parser.parse_args()

    if args.gui:
        launch_gui()
        return

    d2xx = D2XX()

    if args.list:
        devs = d2xx.list_devices()
        if not devs:
            print("未检测到任何 FTDI 设备。")
            return
        print(f"{'Idx':<4} {'VID:PID':<10} {'Serial':<18} {'FTLINK':<7} {'Description'}")
        print("-" * 70)
        for d in devs:
            tag = "YES" if d["is_ftlink"] else "-"
            print(f"{d['index']:<4} {d['vid']:04X}:{d['pid']:04X}  {d['serial']:<18} {tag:<7} {d['description']}")
        return

    if args.info:
        sn = pick_target_serial(d2xx, args.sn)
        info = query_device_info(d2xx, sn)
        print(f"Device Serial : {info['serial']}")
        print(f"App Version   : V{info['app_version']}")
        print(f"BL Version    : V{info['bl_version']}")
        print(f"Emulated Chip : {info['dev_type']} (Extra Intf: {info['extra_intf']})")
        print(f"USB Speed     : {info['usb_speed']}")
        print(f"UID Hash      : {info['uid_hash']}")
        print(f"Build Flags   : HWSPI={info['hwspi']}, FORCE_FS={info['force_fs']}, UID_SN={info['uid_serial']}, BTN={info['btn_enable']}, nRST={info['nrst_enable']}, VREF={info['vref_enable']}")
        return

    if args.trigger_only:
        sn = pick_target_serial(d2xx, args.sn)
        trigger_bootloader(d2xx, sn)
        return

    if args.flash:
        flash_firmware(
            d2xx, args.sn, Path(args.flash),
            iap_cli=args.iap_cli, already_in_bl=args.already_in_bl
        )
        return

    parser.print_help()


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:
        print(f"[ERROR] {exc}", file=sys.stderr)
        sys.exit(1)
