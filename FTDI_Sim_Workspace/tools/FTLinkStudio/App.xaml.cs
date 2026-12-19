using System;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows;
using FTLinkStudio.Services;

namespace FTLinkStudio;

public partial class App : Application
{
    [DllImport("kernel32.dll")]
    private static extern bool AttachConsole(int dwProcessId);

    private const int ATTACH_PARENT_PROCESS = -1;

    protected override void OnStartup(StartupEventArgs e)
    {
        base.OnStartup(e);

        if (e.Args.Length > 0)
        {
            AttachConsole(ATTACH_PARENT_PROCESS);
            int code = RunCli(e.Args);
            Environment.Exit(code);
            return;
        }

        var win = new MainWindow();
        MainWindow = win;
        win.Show();
    }

    private static int RunCli(string[] args)
    {
        try
        {
            string cmd = args[0].ToLowerInvariant();
            string? GetOpt(string name)
            {
                int idx = Array.FindIndex(args, a => a.Equals(name, StringComparison.OrdinalIgnoreCase));
                return (idx >= 0 && idx + 1 < args.Length) ? args[idx + 1] : null;
            }

            if (cmd is "--help" or "-h")
            {
                Console.WriteLine("FTLinkStudio CLI:");
                Console.WriteLine("  --list                      List FTDI D2XX & WinUSB Bootloader (4348:55E1) devices");
                Console.WriteLine("  --info [--sn <SN>]          Query App/BL version via D2XX 0xF0");
                Console.WriteLine("  --bl-info                   Query Bootloader metadata via native WinUSB");
                Console.WriteLine("  --enter-bl [--sn <SN>]      Soft-trigger Bootloader via D2XX 0xF0");
                Console.WriteLine("  --flash <hex|bin> [--sn SN] Trigger BL (if App present) & flash via native WinUSB");
                return 0;
            }

            if (cmd == "--list")
            {
                var ftdi = D2xxNative.ListDevices();
                Console.WriteLine($"[FTDI D2XX] {ftdi.Count} device(s):");
                foreach (var d in ftdi)
                    Console.WriteLine($"  {d.DisplayText}");

                var bl = WinUsbIapClient.FindBootloaderDevicePaths();
                Console.WriteLine($"[WinUSB Bootloader 4348:55E1] {bl.Count} device(s):");
                foreach (var p in bl)
                    Console.WriteLine($"  {p}");
                return 0;
            }

            if (cmd == "--bl-info")
            {
                var bl = WinUsbIapClient.FindBootloaderDevicePaths();
                if (bl.Count == 0)
                {
                    Console.Error.WriteLine("ERROR: No WinUSB Bootloader (4348:55E1) found.");
                    return 2;
                }
                using var client = new WinUsbIapClient();
                client.Open(bl[0]);
                var info = client.QueryInfo();
                Console.WriteLine($"BL_NAME={info.Name} BL_VER={info.Version} FLAGS=0x{info.Flags:X2} APP_BASE=0x{info.AppBase:X8} FLASH_END=0x{info.FlashEnd:X8}");
                return 0;
            }

            if (cmd is "--info" or "--enter-bl")
            {
                string? sn = GetOpt("--sn") ?? FindDefaultChannelASn();
                if (string.IsNullOrWhiteSpace(sn))
                {
                    Console.Error.WriteLine("ERROR: No FT2232H Channel A device found (use --sn <SN>).");
                    return 2;
                }

                if (cmd == "--info")
                {
                    var info = D2xxNative.QueryAppInfo(sn, out string err);
                    if (info is null)
                    {
                        Console.Error.WriteLine($"ERROR: {err}");
                        return 3;
                    }
                    Console.WriteLine($"SN={sn} APP={info.AppVersion} BL={info.BootloaderVersion} USB={(info.IsUsbHighSpeed ? "HS" : "FS")} EXTRA={info.ExtraIntfName} UID={info.Uid32Hex} FLAGS={info.HwFlagsSummary}");
                    return 0;
                }
                else
                {
                    if (!D2xxNative.TriggerBootloader(sn, out string err))
                    {
                        Console.Error.WriteLine($"ERROR: {err}");
                        return 3;
                    }
                    Console.WriteLine($"OK: Triggered Bootloader on SN={sn}");
                    return 0;
                }
            }

            if (cmd == "--flash")
            {
                if (args.Length < 2)
                {
                    Console.Error.WriteLine("ERROR: Missing firmware path for --flash <file.hex|file.bin>");
                    return 1;
                }

                string fwPath = Path.GetFullPath(args[1]);
                var img = HexParser.LoadFirmware(fwPath);
                Console.WriteLine($"Loaded {img.FormatName}: {img.Data.Length} bytes @ 0x{img.BaseAddress:X8}");

                var blPaths = WinUsbIapClient.FindBootloaderDevicePaths();
                string? targetSn = GetOpt("--sn");

                if (blPaths.Count == 0)
                {
                    targetSn ??= FindDefaultChannelASn();
                    if (string.IsNullOrWhiteSpace(targetSn))
                    {
                        Console.Error.WriteLine("ERROR: Neither WinUSB Bootloader nor FT2232H App found.");
                        return 2;
                    }
                    Console.WriteLine($"Triggering Bootloader on FTDI SN={targetSn}...");
                    if (!D2xxNative.TriggerBootloader(targetSn, out string err))
                    {
                        Console.Error.WriteLine($"ERROR: {err}");
                        return 3;
                    }
                    string? found = WinUsbIapClient.WaitForBootloader(8000);
                    if (found is null)
                    {
                        Console.Error.WriteLine("ERROR: Timed out waiting for WinUSB Bootloader (4348:55E1).");
                        return 4;
                    }
                    blPaths.Add(found);
                }

                using (var client = new WinUsbIapClient())
                {
                    client.Open(blPaths[0]);
                    var blInfo = client.QueryInfo();
                    Console.WriteLine($"Connected WinUSB BL: {blInfo.Name} {blInfo.Version} (0x{blInfo.AppBase:X8}..0x{blInfo.FlashEnd:X8})");
                    int lastPct = -10;
                    client.FlashAndVerify(img, (ratio, msg) =>
                    {
                        int pct = (int)(ratio * 100);
                        if (pct >= lastPct + 20 || pct >= 100)
                        {
                            Console.WriteLine($"[{pct,3}%] {msg}");
                            lastPct = pct;
                        }
                    });
                }

                Console.WriteLine("Waiting for App re-enumeration...");
                Thread.Sleep(2500);
                string? verifySn = targetSn ?? FindDefaultChannelASn();
                if (!string.IsNullOrWhiteSpace(verifySn))
                {
                    var postInfo = D2xxNative.QueryAppInfo(verifySn, out _);
                    if (postInfo is not null)
                    {
                        Console.WriteLine($"VERIFIED: SN={verifySn} APP={postInfo.AppVersion} BL={postInfo.BootloaderVersion} USB={(postInfo.IsUsbHighSpeed ? "HS" : "FS")}");
                    }
                }
                return 0;
            }

            Console.Error.WriteLine($"Unknown option: {args[0]} (use --help)");
            return 1;
        }
        catch (Exception ex)
        {
            Console.Error.WriteLine($"FATAL: {ex.Message}");
            return 9;
        }
    }

    private static string? FindDefaultChannelASn()
    {
        var devs = D2xxNative.ListDevices();
        // Prefer PID 0x6010 (FT2232H) Channel A so co-resident PID 0x6014 boards are untouched by default.
        var match = devs.FirstOrDefault(d => d.Vid == 0x0403 && d.Pid == 0x6010 && d.IsChannelA);
        return match?.SerialNumber;
    }
}
