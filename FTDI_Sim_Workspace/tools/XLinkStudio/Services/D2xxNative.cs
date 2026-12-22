using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

namespace XLinkStudio.Services;

public sealed record FtdiDeviceItem(
    uint Index,
    uint Flags,
    uint Type,
    uint Id,
    uint LocId,
    string SerialNumber,
    string Description)
{
    public ushort Vid => (ushort)(Id >> 16);
    public ushort Pid => (ushort)(Id & 0xFFFF);
    public bool IsChannelA => !SerialNumber.EndsWith("B", StringComparison.OrdinalIgnoreCase);
    public string DisplayText => $"[{Index}] {Description}  |  SN: {SerialNumber}  |  {Vid:X4}:{Pid:X4}";
}

public sealed record AppDeviceInfo(
    string AppVersion,
    string BootloaderVersion,
    byte HwFlags,
    byte ExtraIntf,
    string Uid32Hex,
    bool IsUsbHighSpeed)
{
    public string ExtraIntfName => ExtraIntf switch
    {
        1 => "HID (MI_02)",
        2 => "WinUSB (MI_02)",
        _ => "NONE"
    };

    public string HwFlagsSummary
    {
        get
        {
            var list = new List<string>();
            if ((HwFlags & 0x01) != 0) list.Add("HWSPI");
            if ((HwFlags & 0x02) != 0) list.Add("FORCE_FS");
            if ((HwFlags & 0x04) != 0) list.Add("BTN");
            if ((HwFlags & 0x08) != 0) list.Add("nRST");
            if ((HwFlags & 0x10) != 0) list.Add("VREF");
            if ((HwFlags & 0x20) != 0) list.Add("UID_SN");
            if ((HwFlags & 0x40) != 0) list.Add("FT2232H");
            return list.Count > 0 ? string.Join(", ", list) : "Default";
        }
    }
}

public static class D2xxNative
{
    private const uint FT_OK = 0;
    private const uint FT_OPEN_BY_SERIAL_NUMBER = 1;
    private const byte FT_BITMODE_RESET = 0x00;
    private const byte FT_BITMODE_MPSSE = 0x02;
    private const uint FT_PURGE_RX = 1;
    private const uint FT_PURGE_TX = 2;

    [DllImport("ftd2xx.dll", CallingConvention = CallingConvention.StdCall)]
    private static extern uint FT_CreateDeviceInfoList(out uint lpdwNumDevs);

    [DllImport("ftd2xx.dll", CallingConvention = CallingConvention.StdCall)]
    private static extern uint FT_GetDeviceInfoDetail(
        uint dwIndex,
        out uint lpdwFlags,
        out uint lpdwType,
        out uint lpdwID,
        out uint lpdwLocId,
        [Out] byte[] lpSerialNumber,
        [Out] byte[] lpDescription,
        out IntPtr pftHandle);

    [DllImport("ftd2xx.dll", CallingConvention = CallingConvention.StdCall, CharSet = CharSet.Ansi)]
    private static extern uint FT_OpenEx(string pvArg1, uint dwFlags, out IntPtr pftHandle);

    [DllImport("ftd2xx.dll", CallingConvention = CallingConvention.StdCall)]
    private static extern uint FT_Close(IntPtr ftHandle);

    [DllImport("ftd2xx.dll", CallingConvention = CallingConvention.StdCall)]
    private static extern uint FT_ResetDevice(IntPtr ftHandle);

    [DllImport("ftd2xx.dll", CallingConvention = CallingConvention.StdCall)]
    private static extern uint FT_SetTimeouts(IntPtr ftHandle, uint dwReadTimeout, uint dwWriteTimeout);

    [DllImport("ftd2xx.dll", CallingConvention = CallingConvention.StdCall)]
    private static extern uint FT_SetLatencyTimer(IntPtr ftHandle, byte ucTimer);

    [DllImport("ftd2xx.dll", CallingConvention = CallingConvention.StdCall)]
    private static extern uint FT_SetBitMode(IntPtr ftHandle, byte ucMask, byte ucMode);

    [DllImport("ftd2xx.dll", CallingConvention = CallingConvention.StdCall)]
    private static extern uint FT_Purge(IntPtr ftHandle, uint dwMask);

    [DllImport("ftd2xx.dll", CallingConvention = CallingConvention.StdCall)]
    private static extern uint FT_Write(IntPtr ftHandle, byte[] lpBuffer, uint dwBytesToWrite, out uint lpdwBytesWritten);

    [DllImport("ftd2xx.dll", CallingConvention = CallingConvention.StdCall)]
    private static extern uint FT_Read(IntPtr ftHandle, byte[] lpBuffer, uint dwBytesToRead, out uint lpdwBytesReturned);

    [DllImport("ftd2xx.dll", CallingConvention = CallingConvention.StdCall)]
    private static extern uint FT_GetQueueStatus(IntPtr ftHandle, out uint lpdwAmountInRxQueue);

    [DllImport("ftd2xx.dll", CallingConvention = CallingConvention.StdCall)]
    private static extern uint FT_ReadEE(IntPtr ftHandle, uint dwWordOffset, out ushort lpwValue);

    [DllImport("ftd2xx.dll", CallingConvention = CallingConvention.StdCall)]
    private static extern uint FT_WriteEE(IntPtr ftHandle, uint dwWordOffset, ushort wValue);

    private const uint XLINK_EE_INFO_BASE_WORD = 0x5A00;
    private const int XLINK_EE_INFO_WORD_COUNT = 8;
    private const uint XLINK_EE_JUMP_BL_WORD = 0x5AA5;
    private const ushort XLINK_EE_JUMP_BL_VAL = 0xB007;

    public static List<FtdiDeviceItem> ListDevices()
    {
        var result = new List<FtdiDeviceItem>();
        try
        {
            if (FT_CreateDeviceInfoList(out uint count) != FT_OK || count == 0)
                return result;

            for (uint i = 0; i < count; i++)
            {
                var snBuf = new byte[64];
                var descBuf = new byte[64];
                if (FT_GetDeviceInfoDetail(i, out uint flags, out uint type, out uint id, out uint locId, snBuf, descBuf, out _) == FT_OK)
                {
                    string sn = ReadCString(snBuf);
                    string desc = ReadCString(descBuf);
                    result.Add(new FtdiDeviceItem(i, flags, type, id, locId, sn, desc));
                }
            }
        }
        catch (DllNotFoundException)
        {
            // ftd2xx.dll not installed; caller still has native WinUSB IAP available.
        }
        return result;
    }

    public static AppDeviceInfo? QueryAppInfo(string serialNumber, out string error)
    {
        error = string.Empty;
        // 优先使用 D2XX 官方公开 API FT_ReadEE (bRequest=0x90, 超越界地址 0x5A00..0x5A07)，无需切入 MPSSE 模式
        try
        {
            uint st = FT_OpenEx(serialNumber, FT_OPEN_BY_SERIAL_NUMBER, out IntPtr vHandle);
            if (st == FT_OK && vHandle != IntPtr.Zero)
            {
                try
                {
                    var vResp = new byte[XLINK_EE_INFO_WORD_COUNT * 2];
                    bool ok = true;
                    for (uint i = 0; i < XLINK_EE_INFO_WORD_COUNT; i++)
                    {
                        if (FT_ReadEE(vHandle, XLINK_EE_INFO_BASE_WORD + i, out ushort word) != FT_OK)
                        {
                            ok = false;
                            break;
                        }
                        vResp[i * 2] = (byte)(word & 0xFF);
                        vResp[i * 2 + 1] = (byte)(word >> 8);
                    }
                    if (ok && vResp[0] == 0xAC && vResp[1] == 0xF0 && vResp[15] == 0x55)
                    {
                        return ParseAppDeviceInfo(vResp);
                    }
                }
                finally
                {
                    FT_Close(vHandle);
                }
            }
        }
        catch (DllNotFoundException)
        {
            error = "未找到 ftd2xx.dll，请确认已安装 FTDI D2XX 驱动";
            return null;
        }

        // 向后兼容旧版固件（开启了 FTDI_ENABLE_MPSSE_CUSTOM_F0=1 的历史版本）
        if (!OpenMpsse(serialNumber, out IntPtr handle, out error))
            return null;

        try
        {
            byte[] cmd = [0xF0, 0x5A, 0xA5, 0x1F, 0x00, 0x87];
            if (FT_Write(handle, cmd, (uint)cmd.Length, out uint written) != FT_OK || written != cmd.Length)
            {
                error = "D2XX 写入版本查询指令失败";
                return null;
            }

            byte[] resp = ReadExact(handle, 16, 800);
            if (resp.Length < 16)
            {
                error = $"设备未返回有效的 XLink 版本包 (收到 {resp.Length} B)";
                return null;
            }

            if (resp[0] != 0xAC || resp[1] != 0xF0 || resp[15] != 0x55)
            {
                error = $"版本响应帧校验失败: {BitConverter.ToString(resp)}";
                return null;
            }

            return ParseAppDeviceInfo(resp);
        }
        finally
        {
            FT_Close(handle);
        }
    }

    private static AppDeviceInfo ParseAppDeviceInfo(byte[] resp)
    {
        string appVer = $"V{resp[2]}.{resp[3]}.{resp[4]}";
        string blVer = (resp[5] == 0 && resp[6] == 0 && resp[7] == 0)
            ? "Legacy/None"
            : $"V{resp[5]}.{resp[6]}.{resp[7]}";
        byte hwFlags = resp[8];
        byte extraIntf = resp[9];
        uint uid32 = (uint)((resp[10] << 24) | (resp[11] << 16) | (resp[12] << 8) | resp[13]);
        bool isHs = resp[14] != 0;
        return new AppDeviceInfo(appVer, blVer, hwFlags, extraIntf, $"0x{uid32:X8}", isHs);
    }

    public static bool TriggerBootloader(string serialNumber, out string error)
    {
        error = string.Empty;
        // 优先使用 D2XX 官方公开 API FT_WriteEE (bRequest=0x91, wIndex=0x5AA5, wValue=0xB007)
        // 先探针读取 0x5A00 确认固件支持 EEPROM 扩展通道 (0xF0AC)，旧固件自动回退到 MPSSE 0xF0
        try
        {
            uint st = FT_OpenEx(serialNumber, FT_OPEN_BY_SERIAL_NUMBER, out IntPtr vHandle);
            if (st == FT_OK && vHandle != IntPtr.Zero)
            {
                try
                {
                    if (FT_ReadEE(vHandle, XLINK_EE_INFO_BASE_WORD, out ushort hdr) == FT_OK &&
                        hdr == 0xF0AC &&
                        FT_WriteEE(vHandle, XLINK_EE_JUMP_BL_WORD, XLINK_EE_JUMP_BL_VAL) == FT_OK)
                    {
                        return true;
                    }
                }
                finally
                {
                    FT_Close(vHandle);
                }
            }
        }
        catch (DllNotFoundException)
        {
            error = "未找到 ftd2xx.dll，请确认已安装 FTDI D2XX 驱动";
            return false;
        }

        // 向后兼容旧版固件 (MPSSE 0xF0)
        if (!OpenMpsse(serialNumber, out IntPtr handle, out error))
            return false;

        try
        {
            byte[] cmd = [0xF0, 0x5A, 0xA5, 0xB0, 0x07, 0x87];
            if (FT_Write(handle, cmd, (uint)cmd.Length, out uint written) != FT_OK || written != cmd.Length)
            {
                error = "D2XX 发送软触发 Bootloader 指令失败";
                return false;
            }

            byte[] ack = ReadExact(handle, 4, 800);
            if (ack.Length < 4 || ack[0] != 0xAC || ack[1] != 0xB0 || ack[2] != 0x07 || ack[3] != 0x55)
            {
                error = $"Bootloader 软触发 ACK 异常 (收到 {ack.Length} B: {BitConverter.ToString(ack)})";
                return false;
            }
            return true;
        }
        finally
        {
            FT_Close(handle);
        }
    }

    private static bool OpenMpsse(string serialNumber, out IntPtr handle, out string error)
    {
        handle = IntPtr.Zero;
        error = string.Empty;
        try
        {
            uint st = FT_OpenEx(serialNumber, FT_OPEN_BY_SERIAL_NUMBER, out handle);
            if (st != FT_OK || handle == IntPtr.Zero)
            {
                error = $"FT_OpenEx({serialNumber}) 失败 (status={st})，请确认未被 Vivado/OpenOCD 占用";
                return false;
            }

            FT_ResetDevice(handle);
            FT_SetTimeouts(handle, 500, 500);
            FT_SetLatencyTimer(handle, 2);
            FT_SetBitMode(handle, 0x00, FT_BITMODE_RESET);
            Thread.Sleep(10);
            FT_SetBitMode(handle, 0x00, FT_BITMODE_MPSSE);
            Thread.Sleep(15);
            FT_Purge(handle, FT_PURGE_RX | FT_PURGE_TX);
            return true;
        }
        catch (DllNotFoundException)
        {
            error = "未找到 ftd2xx.dll，请确认已安装 FTDI D2XX 驱动";
            return false;
        }
    }

    private static byte[] ReadExact(IntPtr handle, int expected, int timeoutMs)
    {
        var acc = new List<byte>(expected);
        var buf = new byte[64];
        int deadline = Environment.TickCount + timeoutMs;

        while (acc.Count < expected && Environment.TickCount < deadline)
        {
            if (FT_GetQueueStatus(handle, out uint queued) == FT_OK && queued > 0)
            {
                uint toRead = (uint)Math.Min(queued, (uint)Math.Min(buf.Length, expected - acc.Count));
                if (FT_Read(handle, buf, toRead, out uint got) == FT_OK && got > 0)
                {
                    for (int i = 0; i < got; i++) acc.Add(buf[i]);
                }
            }
            else
            {
                Thread.Sleep(5);
            }
        }
        return acc.ToArray();
    }

    private static string ReadCString(byte[] bytes)
    {
        int len = Array.IndexOf(bytes, (byte)0);
        if (len < 0) len = bytes.Length;
        return Encoding.ASCII.GetString(bytes, 0, len).Trim();
    }
}
