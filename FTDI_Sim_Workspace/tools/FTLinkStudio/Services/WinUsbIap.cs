using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

namespace FTLinkStudio.Services;

public sealed record BootloaderDeviceInfo(
    string DevicePath,
    string Magic,
    string Version,
    byte Flags,
    uint AppBase,
    uint FlashEnd,
    string Name);

public sealed class WinUsbIapClient : IDisposable
{
    public const ushort BootloaderVid = 0x4348;
    public const ushort BootloaderPid = 0x55E1;
    public static readonly Guid BootloaderInterfaceGuid = new("F710B007-4348-55E1-9A2B-1C3D5E7F9012");
    public static readonly Guid UsbDeviceInterfaceGuid = new("A5DCBF10-6530-11D2-901F-00C04FB951ED");

    private const byte EP2_OUT = 0x02;
    private const byte EP2_IN = 0x82;

    private const byte CMD_IAP_PROM = 0x80;
    private const byte CMD_IAP_ERASE = 0x81;
    private const byte CMD_IAP_VERIFY = 0x82;
    private const byte CMD_IAP_END = 0x83;
    private const byte CMD_IAP_INFO = 0x85;

    private const uint DIGCF_PRESENT = 0x00000002;
    private const uint DIGCF_DEVICEINTERFACE = 0x00000010;
    private const uint GENERIC_READ = 0x80000000;
    private const uint GENERIC_WRITE = 0x40000000;
    private const uint FILE_SHARE_READ = 0x00000001;
    private const uint FILE_SHARE_WRITE = 0x00000002;
    private const uint OPEN_EXISTING = 3;
    private const uint FILE_FLAG_OVERLAPPED = 0x40000000;
    private const uint PIPE_TRANSFER_TIMEOUT = 0x03;

    private static readonly IntPtr INVALID_HANDLE_VALUE = new(-1);

    private IntPtr _fileHandle = INVALID_HANDLE_VALUE;
    private IntPtr _winUsbHandle = IntPtr.Zero;
    public string DevicePath { get; private set; } = string.Empty;

    [StructLayout(LayoutKind.Sequential)]
    private struct SP_DEVICE_INTERFACE_DATA
    {
        public uint cbSize;
        public Guid InterfaceClassGuid;
        public uint Flags;
        public IntPtr Reserved;
    }

    [DllImport("setupapi.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern IntPtr SetupDiGetClassDevs(
        ref Guid ClassGuid,
        string? Enumerator,
        IntPtr hwndParent,
        uint Flags);

    [DllImport("setupapi.dll", SetLastError = true)]
    private static extern bool SetupDiEnumDeviceInterfaces(
        IntPtr DeviceInfoSet,
        IntPtr DeviceInfoData,
        ref Guid InterfaceClassGuid,
        uint MemberIndex,
        ref SP_DEVICE_INTERFACE_DATA DeviceInterfaceData);

    [DllImport("setupapi.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern bool SetupDiGetDeviceInterfaceDetail(
        IntPtr DeviceInfoSet,
        ref SP_DEVICE_INTERFACE_DATA DeviceInterfaceData,
        IntPtr DeviceInterfaceDetailData,
        uint DeviceInterfaceDetailDataSize,
        out uint RequiredSize,
        IntPtr DeviceInfoData);

    [DllImport("setupapi.dll", SetLastError = true)]
    private static extern bool SetupDiDestroyDeviceInfoList(IntPtr DeviceInfoSet);

    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern IntPtr CreateFile(
        string lpFileName,
        uint dwDesiredAccess,
        uint dwShareMode,
        IntPtr lpSecurityAttributes,
        uint dwCreationDisposition,
        uint dwFlagsAndAttributes,
        IntPtr hTemplateFile);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool CloseHandle(IntPtr hObject);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern bool WinUsb_Initialize(IntPtr DeviceHandle, out IntPtr InterfaceHandle);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern bool WinUsb_Free(IntPtr InterfaceHandle);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern bool WinUsb_SetPipePolicy(
        IntPtr InterfaceHandle,
        byte PipeID,
        uint PolicyType,
        uint ValueLength,
        ref uint Value);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern bool WinUsb_WritePipe(
        IntPtr InterfaceHandle,
        byte PipeID,
        byte[] Buffer,
        uint BufferLength,
        out uint LengthTransferred,
        IntPtr Overlapped);

    [DllImport("winusb.dll", SetLastError = true)]
    private static extern bool WinUsb_ReadPipe(
        IntPtr InterfaceHandle,
        byte PipeID,
        byte[] Buffer,
        uint BufferLength,
        out uint LengthTransferred,
        IntPtr Overlapped);

    public static List<string> FindBootloaderDevicePaths()
    {
        var paths = new List<string>();
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);

        foreach (Guid searchGuid in new[] { BootloaderInterfaceGuid, UsbDeviceInterfaceGuid })
        {
            Guid guid = searchGuid;
            IntPtr infoSet = SetupDiGetClassDevs(ref guid, null, IntPtr.Zero, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
            if (infoSet == INVALID_HANDLE_VALUE)
                continue;

            try
            {
                uint index = 0;
                while (true)
                {
                    var ifData = new SP_DEVICE_INTERFACE_DATA
                    {
                        cbSize = (uint)Marshal.SizeOf<SP_DEVICE_INTERFACE_DATA>()
                    };
                    if (!SetupDiEnumDeviceInterfaces(infoSet, IntPtr.Zero, ref guid, index++, ref ifData))
                        break;

                    SetupDiGetDeviceInterfaceDetail(infoSet, ref ifData, IntPtr.Zero, 0, out uint reqSize, IntPtr.Zero);
                    if (reqSize == 0) continue;

                    IntPtr detailBuf = Marshal.AllocHGlobal((int)reqSize);
                    try
                    {
                        // cbSize for SP_DEVICE_INTERFACE_DETAIL_DATA_W is 8 on x64, 6 on x86
                        int structCbSize = IntPtr.Size == 8 ? 8 : 6;
                        Marshal.WriteInt32(detailBuf, structCbSize);
                        if (SetupDiGetDeviceInterfaceDetail(infoSet, ref ifData, detailBuf, reqSize, out _, IntPtr.Zero))
                        {
                            string? path = Marshal.PtrToStringUni(IntPtr.Add(detailBuf, 4));
                            if (!string.IsNullOrWhiteSpace(path) &&
                                path.Contains($"vid_{BootloaderVid:x4}", StringComparison.OrdinalIgnoreCase) &&
                                path.Contains($"pid_{BootloaderPid:x4}", StringComparison.OrdinalIgnoreCase) &&
                                seen.Add(path))
                            {
                                paths.Add(path);
                            }
                        }
                    }
                    finally
                    {
                        Marshal.FreeHGlobal(detailBuf);
                    }
                }
            }
            finally
            {
                SetupDiDestroyDeviceInfoList(infoSet);
            }
        }

        return paths;
    }

    public static string? WaitForBootloader(int timeoutMs, CancellationToken ct = default)
    {
        int deadline = Environment.TickCount + timeoutMs;
        while (Environment.TickCount < deadline)
        {
            ct.ThrowIfCancellationRequested();
            var list = FindBootloaderDevicePaths();
            if (list.Count > 0)
                return list[0];
            Thread.Sleep(150);
        }
        return null;
    }

    public void Open(string devicePath, uint pipeTimeoutMs = 3000)
    {
        Dispose();
        DevicePath = devicePath;
        _fileHandle = CreateFile(
            devicePath,
            GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            IntPtr.Zero,
            OPEN_EXISTING,
            FILE_FLAG_OVERLAPPED,
            IntPtr.Zero);

        if (_fileHandle == INVALID_HANDLE_VALUE)
            throw new Win32Exception(Marshal.GetLastWin32Error(), $"无法打开 WinUSB Bootloader 设备: {devicePath}");

        if (!WinUsb_Initialize(_fileHandle, out _winUsbHandle))
        {
            int err = Marshal.GetLastWin32Error();
            CloseHandle(_fileHandle);
            _fileHandle = INVALID_HANDLE_VALUE;
            throw new Win32Exception(err, "WinUsb_Initialize 失败");
        }

        uint timeout = pipeTimeoutMs;
        WinUsb_SetPipePolicy(_winUsbHandle, EP2_OUT, PIPE_TRANSFER_TIMEOUT, 4, ref timeout);
        WinUsb_SetPipePolicy(_winUsbHandle, EP2_IN, PIPE_TRANSFER_TIMEOUT, 4, ref timeout);
    }

    public BootloaderDeviceInfo QueryInfo()
    {
        var pkt = new byte[64];
        pkt[0] = CMD_IAP_INFO;
        WriteExact(pkt, 64);

        var resp = new byte[64];
        int got = ReadPacket(resp);
        if (got < 32)
            throw new InvalidOperationException($"CMD_IAP_INFO 响应长度不足 ({got} B)");

        uint magicVal = BitConverter.ToUInt32(resp, 0);
        if (magicVal != 0x4654424CU)
            throw new InvalidOperationException($"CMD_IAP_INFO Magic 异常: 0x{magicVal:X8} ({BitConverter.ToString(resp, 0, 4)})");
        string magic = "FTBL";

        string ver = $"V{resp[4]}.{resp[5]}.{resp[6]}";
        byte flags = resp[7];
        uint appBase = BitConverter.ToUInt32(resp, 8);
        uint flashEnd = BitConverter.ToUInt32(resp, 12);
        int nameEnd = Array.IndexOf(resp, (byte)0, 16, 16);
        int nameLen = nameEnd >= 16 ? nameEnd - 16 : 16;
        string name = Encoding.ASCII.GetString(resp, 16, nameLen);

        return new BootloaderDeviceInfo(DevicePath, magic, ver, flags, appBase, flashEnd, name);
    }

    public void FlashAndVerify(
        FirmwareImage image,
        Action<double, string>? progress = null,
        CancellationToken ct = default)
    {
        byte[] data = image.Data;
        int totalLen = data.Length;

        // 1. Erase / Reset IAP state machine
        progress?.Invoke(0.02, "发送 CMD_IAP_ERASE (初始化擦写状态机)...");
        SendStatusCommand(CMD_IAP_ERASE, Array.Empty<byte>());

        // 2. Program in 62-byte chunks
        const int promChunk = 62;
        int offset = 0;
        var pkt = new byte[64];
        while (offset < totalLen)
        {
            ct.ThrowIfCancellationRequested();
            int n = Math.Min(promChunk, totalLen - offset);
            Array.Clear(pkt, 0, pkt.Length);
            pkt[0] = CMD_IAP_PROM;
            pkt[1] = (byte)n;
            Buffer.BlockCopy(data, offset, pkt, 2, n);

            WriteExact(pkt, 64);
            ExpectStatusOk("CMD_IAP_PROM", offset);

            offset += n;
            double ratio = 0.05 + 0.55 * ((double)offset / totalLen);
            progress?.Invoke(ratio, $"烧录中 {offset}/{totalLen} B ({offset * 100 / totalLen}%)");
        }

        // 3. Verify in 56-byte chunks (first VERIFY flushes remaining <256B page)
        const int verifyChunk = 56;
        offset = 0;
        while (offset < totalLen)
        {
            ct.ThrowIfCancellationRequested();
            int n = Math.Min(verifyChunk, totalLen - offset);
            uint addr = image.BaseAddress + (uint)offset;
            Array.Clear(pkt, 0, pkt.Length);
            pkt[0] = CMD_IAP_VERIFY;
            pkt[1] = (byte)n;
            pkt[2] = (byte)(addr & 0xFF);
            pkt[3] = (byte)((addr >> 8) & 0xFF);
            pkt[4] = (byte)((addr >> 16) & 0xFF);
            pkt[5] = (byte)((addr >> 24) & 0xFF);
            Buffer.BlockCopy(data, offset, pkt, 6, n);

            WriteExact(pkt, 64);
            ExpectStatusOk("CMD_IAP_VERIFY", offset);

            offset += n;
            double ratio = 0.60 + 0.35 * ((double)offset / totalLen);
            progress?.Invoke(ratio, $"校验中 {offset}/{totalLen} B ({offset * 100 / totalLen}%)");
        }

        // 4. End & Boot new App (Bootloader handles ERR_End without an IN packet and jumps to App after 60ms)
        progress?.Invoke(0.96, "发送 CMD_IAP_END (置位试启动护卫并跳转新固件)...");
        Array.Clear(pkt, 0, pkt.Length);
        pkt[0] = CMD_IAP_END;
        WriteExact(pkt, 64);

        progress?.Invoke(1.0, "刷写与校验全部通过，设备正在启动新固件...");
    }

    private void SendStatusCommand(byte cmd, byte[] payload)
    {
        var pkt = new byte[64];
        pkt[0] = cmd;
        pkt[1] = (byte)payload.Length;
        if (payload.Length > 0)
            Buffer.BlockCopy(payload, 0, pkt, 2, payload.Length);

        WriteExact(pkt, 64);
        ExpectStatusOk($"CMD 0x{cmd:X2}", 0);
    }

    private void ExpectStatusOk(string opName, int offset)
    {
        var resp = new byte[64];
        int got = ReadPacket(resp);
        if (got < 2 || resp[0] != 0x00 || resp[1] != 0x00)
        {
            string hex = got > 0 ? BitConverter.ToString(resp, 0, Math.Min(got, 8)) : "(empty)";
            throw new InvalidOperationException($"{opName} @ 0x{offset:X} 失败: {hex}");
        }
    }

    private void WriteExact(byte[] buf, uint len)
    {
        if (!WinUsb_WritePipe(_winUsbHandle, EP2_OUT, buf, len, out uint transferred, IntPtr.Zero) || transferred != len)
            throw new Win32Exception(Marshal.GetLastWin32Error(), $"WinUsb_WritePipe(EP2_OUT) 失败 (written={transferred}/{len})");
    }

    private int ReadPacket(byte[] buf)
    {
        if (!WinUsb_ReadPipe(_winUsbHandle, EP2_IN, buf, (uint)buf.Length, out uint transferred, IntPtr.Zero))
            throw new Win32Exception(Marshal.GetLastWin32Error(), "WinUsb_ReadPipe(EP2_IN) 失败");
        return (int)transferred;
    }

    public void Dispose()
    {
        if (_winUsbHandle != IntPtr.Zero)
        {
            WinUsb_Free(_winUsbHandle);
            _winUsbHandle = IntPtr.Zero;
        }
        if (_fileHandle != INVALID_HANDLE_VALUE)
        {
            CloseHandle(_fileHandle);
            _fileHandle = INVALID_HANDLE_VALUE;
        }
    }
}
