using System;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text.Json;
using System.Threading;
using System.Windows;
using XLinkStudio.Services;

namespace XLinkStudio;

public partial class App : Application
{
    [DllImport("kernel32.dll")]
    private static extern bool AttachConsole(int dwProcessId);

    private const int ATTACH_PARENT_PROCESS = -1;
    private static readonly JsonSerializerOptions JsonOpts = new() { WriteIndented = false };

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
        bool jsonMode = args.Any(a => a.Equals("--json", StringComparison.OrdinalIgnoreCase));
        try
        {
            string cmd = args[0].ToLowerInvariant();
            string? GetOpt(string name)
            {
                int idx = Array.FindIndex(args, a => a.Equals(name, StringComparison.OrdinalIgnoreCase));
                return (idx >= 0 && idx + 1 < args.Length) ? args[idx + 1] : null;
            }

            void EmitJson(object payload) => Console.WriteLine(JsonSerializer.Serialize(payload, JsonOpts));
            int Fail(int code, string msg)
            {
                if (jsonMode) EmitJson(new { ok = false, code, error = msg });
                else Console.Error.WriteLine($"ERROR: {msg}");
                return code;
            }

            if (cmd is "--help" or "-h")
            {
                Console.WriteLine("XLinkStudio CLI / Agent API (add --json for machine-readable output):");
                Console.WriteLine("  --list [--json]                      List FTDI D2XX & WinUSB Bootloader (4348:55E1) devices");
                Console.WriteLine("  --info [--sn <SN>] [--json]          Query App/BL version via D2XX 0xF0");
                Console.WriteLine("  --bl-info [--json]                   Query Bootloader metadata via native WinUSB");
                Console.WriteLine("  --enter-bl [--sn <SN>] [--json]      Soft-trigger Bootloader via D2XX 0xF0");
                Console.WriteLine("  --flash <hex|bin> [--sn SN] [--json] Trigger BL (if App present) & flash via native WinUSB");
                return 0;
            }

            if (cmd == "--list")
            {
                var ftdi = D2xxNative.ListDevices();
                var bl = WinUsbIapClient.FindBootloaderDevicePaths();
                if (jsonMode)
                {
                    EmitJson(new { ok = true, ftdi, bootloaders = bl });
                }
                else
                {
                    Console.WriteLine($"[FTDI D2XX] {ftdi.Count} device(s):");
                    foreach (var d in ftdi) Console.WriteLine($"  {d.DisplayText}");
                    Console.WriteLine($"[WinUSB Bootloader 4348:55E1] {bl.Count} device(s):");
                    foreach (var p in bl) Console.WriteLine($"  {p}");
                }
                return 0;
            }

            if (cmd == "--bl-info")
            {
                var bl = WinUsbIapClient.FindBootloaderDevicePaths();
                if (bl.Count == 0) return Fail(2, "No WinUSB Bootloader (4348:55E1) found.");
                using var client = new WinUsbIapClient();
                client.Open(bl[0]);
                var info = client.QueryInfo();
                if (jsonMode) EmitJson(new { ok = true, bootloader = info });
                else Console.WriteLine($"BL_NAME={info.Name} BL_VER={info.Version} FLAGS=0x{info.Flags:X2} APP_BASE=0x{info.AppBase:X8} FLASH_END=0x{info.FlashEnd:X8}");
                return 0;
            }

            if (cmd is "--info" or "--enter-bl")
            {
                string? sn = GetOpt("--sn") ?? FindDefaultChannelASn();
                if (string.IsNullOrWhiteSpace(sn)) return Fail(2, "No FT2232H Channel A device found (use --sn <SN>).");

                if (cmd == "--info")
                {
                    var info = D2xxNative.QueryAppInfo(sn, out string err);
                    if (info is null) return Fail(3, err);
                    if (jsonMode) EmitJson(new { ok = true, serial = sn, info });
                    else Console.WriteLine($"SN={sn} APP={info.AppVersion} BL={info.BootloaderVersion} USB={(info.IsUsbHighSpeed ? "HS" : "FS")} EXTRA={info.ExtraIntfName} UID={info.Uid32Hex} FLAGS={info.HwFlagsSummary}");
                    return 0;
                }
                else
                {
                    if (!D2xxNative.TriggerBootloader(sn, out string err)) return Fail(3, err);
                    if (jsonMode) EmitJson(new { ok = true, serial = sn, action = "enter-bl" });
                    else Console.WriteLine($"OK: Triggered Bootloader on SN={sn}");
                    return 0;
                }
            }

            if (cmd == "--flash")
            {
                if (args.Length < 2) return Fail(1, "Missing firmware path for --flash <file.hex|file.bin>");
                string fwPath = Path.GetFullPath(args[1]);
                var img = HexParser.LoadFirmware(fwPath);
                if (!jsonMode) Console.WriteLine($"Loaded {img.FormatName}: {img.Data.Length} bytes @ 0x{img.BaseAddress:X8}");

                var blPaths = WinUsbIapClient.FindBootloaderDevicePaths();
                string? targetSn = GetOpt("--sn");

                if (blPaths.Count == 0)
                {
                    targetSn ??= FindDefaultChannelASn();
                    if (string.IsNullOrWhiteSpace(targetSn)) return Fail(2, "Neither WinUSB Bootloader nor FT2232H App found.");
                    if (!jsonMode) Console.WriteLine($"Triggering Bootloader on FTDI SN={targetSn}...");
                    if (!D2xxNative.TriggerBootloader(targetSn, out string err)) return Fail(3, err);
                    string? found = WinUsbIapClient.WaitForBootloader(8000);
                    if (found is null) return Fail(4, "Timed out waiting for WinUSB Bootloader (4348:55E1).");
                    blPaths.Add(found);
                }

                BootloaderDeviceInfo blInfo;
                using (var client = new WinUsbIapClient())
                {
                    client.Open(blPaths[0]);
                    blInfo = client.QueryInfo();
                    if (!jsonMode) Console.WriteLine($"Connected WinUSB BL: {blInfo.Name} {blInfo.Version} (0x{blInfo.AppBase:X8}..0x{blInfo.FlashEnd:X8})");
                    int lastPct = -10;
                    client.FlashAndVerify(img, (ratio, msg) =>
                    {
                        if (jsonMode) return;
                        int pct = (int)(ratio * 100);
                        if (pct >= lastPct + 20 || pct >= 100)
                        {
                            Console.WriteLine($"[{pct,3}%] {msg}");
                            lastPct = pct;
                        }
                    });
                }

                if (!jsonMode) Console.WriteLine("Waiting for App re-enumeration...");
                Thread.Sleep(2500);
                string? verifySn = targetSn ?? FindDefaultChannelASn();
                AppDeviceInfo? postInfo = !string.IsNullOrWhiteSpace(verifySn) ? D2xxNative.QueryAppInfo(verifySn, out _) : null;

                if (jsonMode)
                {
                    EmitJson(new { ok = true, bytes = img.Data.Length, bootloader = blInfo, verified_serial = verifySn, post_info = postInfo });
                }
                else if (postInfo is not null)
                {
                    Console.WriteLine($"VERIFIED: SN={verifySn} APP={postInfo.AppVersion} BL={postInfo.BootloaderVersion} USB={(postInfo.IsUsbHighSpeed ? "HS" : "FS")}");
                }
                return 0;
            }

            return Fail(1, $"Unknown option: {args[0]} (use --help)");
        }
        catch (Exception ex)
        {
            if (jsonMode) Console.WriteLine(JsonSerializer.Serialize(new { ok = false, code = 9, error = ex.Message }, JsonOpts));
            else Console.Error.WriteLine($"FATAL: {ex.Message}");
            return 9;
        }
    }

    private static string? FindDefaultChannelASn()
    {
        var devs = D2xxNative.ListDevices();
        var match = devs.FirstOrDefault(d => d.Vid == 0x0403 && d.Pid == 0x6010 && d.IsChannelA);
        return match?.SerialNumber;
    }
}

