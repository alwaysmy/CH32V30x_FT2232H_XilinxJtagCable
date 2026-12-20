using System;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using Microsoft.Win32;
using XLinkStudio.Services;

namespace XLinkStudio;

public partial class MainWindow : Window
{
    private readonly BoardBuildConfig _config = new();
    private bool _uiReady;

    public MainWindow()
    {
        InitializeComponent();
        InitConfiguratorUi();
        AutoFillDefaultFirmwarePath();
        RefreshDevices();
        UpdateConfigPreview();
        _uiReady = true;
    }

    private void InitConfiguratorUi()
    {
        CmbFtdiDev.ItemsSource = new[] { "FT2232H", "FT232H" };
        CmbFtdiDev.SelectedItem = _config.FtdiDev;

        CmbExtraIntf.ItemsSource = new[] { "NONE", "HID", "WINUSB" };
        CmbExtraIntf.SelectedItem = _config.ExtraIntf;

        CmbLedPort.ItemsSource = CodeGenerator.AvailablePorts;
        CmbLedPort.SelectedItem = _config.LedPort;
        CmbLedPin.ItemsSource = CodeGenerator.AvailablePins;
        CmbLedPin.SelectedItem = _config.LedPin;

        CmbBtnPort.ItemsSource = CodeGenerator.AvailablePorts;
        CmbBtnPort.SelectedItem = _config.BootBtnPort;
        CmbBtnPin.ItemsSource = CodeGenerator.AvailablePins;
        CmbBtnPin.SelectedItem = _config.BootBtnPin;

        ColPort.ItemsSource = CodeGenerator.AvailablePorts;
        ColPin.ItemsSource = CodeGenerator.AvailablePins;
        ColInMode.ItemsSource = CodeGenerator.AvailableInputModes;
        GridMpssePins.ItemsSource = _config.MpssePins;

        TxtUsbManuf.Text = _config.UsbManufStr;
        TxtUsbProd.Text = _config.UsbProdStr;
        TxtUsbUart.Text = _config.UsbUartStr;
        TxtUsbDap.Text = _config.UsbDapStr;
        TxtDapVendor.Text = _config.DapVendorStr;
        TxtSnPrefix.Text = _config.UsbSnPrefix;
        ChkSwdDualWire.IsChecked = _config.SwdDualWire;
    }

    private void AutoFillDefaultFirmwarePath()
    {
        string? ws = FindWorkspaceRoot();
        if (ws is null) return;
        string candidate = Path.Combine(ws, "App", "build", "CH32V30x_JtagCable.hex");
        if (File.Exists(candidate))
            TxtFirmwarePath.Text = candidate;
    }

    private static string? FindWorkspaceRoot()
    {
        var dir = new DirectoryInfo(AppContext.BaseDirectory);
        while (dir is not null)
        {
            if (Directory.Exists(Path.Combine(dir.FullName, "App")) &&
                Directory.Exists(Path.Combine(dir.FullName, "Bootloader")))
                return dir.FullName;
            dir = dir.Parent;
        }
        return null;
    }

    private void Log(string msg)
    {
        Dispatcher.Invoke(() =>
        {
            TxtLog.AppendText($"[{DateTime.Now:HH:mm:ss}] {msg}{Environment.NewLine}");
            TxtLog.ScrollToEnd();
        });
    }

    private void SetBusy(bool busy)
    {
        Dispatcher.Invoke(() =>
        {
            BtnRefresh.IsEnabled = !busy;
            BtnQueryInfo.IsEnabled = !busy;
            BtnEnterBl.IsEnabled = !busy;
            BtnOneClickFlash.IsEnabled = !busy;
            BtnFlashBlOnly.IsEnabled = !busy;
        });
    }

    private void RefreshDevices()
    {
        var ftdiList = D2xxNative.ListDevices();
        CmbFtdiDevices.ItemsSource = ftdiList;
        var preferred = ftdiList.FirstOrDefault(d => d.Vid == 0x0403 && d.Pid == 0x6010 && d.IsChannelA)
                        ?? ftdiList.FirstOrDefault();
        CmbFtdiDevices.SelectedItem = preferred;

        var blList = WinUsbIapClient.FindBootloaderDevicePaths();
        if (blList.Count > 0)
        {
            TxtBlStatus.Text = $"已就绪 ({blList.Count} 台 WinUSB 4348:55E1)";
            TxtBlStatus.Foreground = new SolidColorBrush(Color.FromRgb(0x11, 0x63, 0x29));
            Log($"检测到 {blList.Count} 台 WinUSB Bootloader 设备 (4348:55E1)");
        }
        else
        {
            TxtBlStatus.Text = "未检测到 Bootloader 设备 (App 运行中属正常)";
            TxtBlStatus.Foreground = new SolidColorBrush(Color.FromRgb(0x59, 0x63, 0x6E));
        }

        Log($"刷新完成：FTDI D2XX={ftdiList.Count}，WinUSB BL={blList.Count}");
    }

    private void BtnRefresh_Click(object sender, RoutedEventArgs e) => RefreshDevices();

    private void BtnQueryInfo_Click(object sender, RoutedEventArgs e)
    {
        if (CmbFtdiDevices.SelectedItem is not FtdiDeviceItem dev)
        {
            Log("请先选择一个 FTDI 设备");
            return;
        }

        var info = D2xxNative.QueryAppInfo(dev.SerialNumber, out string err);
        if (info is null)
        {
            TxtAppStatus.Text = $"查询失败: {err}";
            Log($"[WARN] 查询 {dev.SerialNumber} 失败: {err}");
            return;
        }

        string summary = $"App {info.AppVersion}  |  BL {info.BootloaderVersion}  |  USB {(info.IsUsbHighSpeed ? "HS" : "FS")}  |  {info.ExtraIntfName}  |  UID {info.Uid32Hex}  |  [{info.HwFlagsSummary}]";
        TxtAppStatus.Text = summary;
        Log($"诊断成功 ({dev.SerialNumber}): {summary}");
    }

    private async void BtnEnterBl_Click(object sender, RoutedEventArgs e)
    {
        if (CmbFtdiDevices.SelectedItem is not FtdiDeviceItem dev)
        {
            Log("请先选择一个 FTDI 设备");
            return;
        }

        SetBusy(true);
        try
        {
            Log($"正在向 {dev.SerialNumber} 发送 0xF0 软触发 Bootloader 指令...");
            bool ok = await Task.Run(() => D2xxNative.TriggerBootloader(dev.SerialNumber, out string err)
                ? true
                : throw new InvalidOperationException(err));
            if (ok)
            {
                Log("ACK 收到，等待 WinUSB Bootloader (4348:55E1) 枚举...");
                string? blPath = await Task.Run(() => WinUsbIapClient.WaitForBootloader(6000));
                if (blPath is not null)
                    Log($"Bootloader 已上线: {blPath}");
                else
                    Log("[WARN] 6 秒内未检测到 WinUSB Bootloader，请检查驱动状态");
            }
            RefreshDevices();
        }
        catch (Exception ex)
        {
            Log($"[ERROR] {ex.Message}");
        }
        finally
        {
            SetBusy(false);
        }
    }

    private void BtnBrowseFirmware_Click(object sender, RoutedEventArgs e)
    {
        var dlg = new OpenFileDialog
        {
            Title = "选择 CH32V30x App 固件",
            Filter = "固件文件 (*.hex;*.bin)|*.hex;*.bin|Intel HEX (*.hex)|*.hex|RAW BIN (*.bin)|*.bin|所有文件 (*.*)|*.*"
        };
        if (dlg.ShowDialog() == true)
            TxtFirmwarePath.Text = dlg.FileName;
    }

    private async void BtnOneClickFlash_Click(object sender, RoutedEventArgs e) => await RunFlashAsync(triggerAppFirst: true);
    private async void BtnFlashBlOnly_Click(object sender, RoutedEventArgs e) => await RunFlashAsync(triggerAppFirst: false);

    private async Task RunFlashAsync(bool triggerAppFirst)
    {
        string fwPath = TxtFirmwarePath.Text.Trim();
        if (string.IsNullOrWhiteSpace(fwPath) || !File.Exists(fwPath))
        {
            MessageBox.Show("请先选择有效的 .hex 或 .bin 固件文件。", "FTLink Studio", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }

        FtdiDeviceItem? selectedFtdi = CmbFtdiDevices.SelectedItem as FtdiDeviceItem;

        SetBusy(true);
        PrgFlash.Value = 0;
        try
        {
            FirmwareImage img = await Task.Run(() => HexParser.LoadFirmware(fwPath));
            Log($"已加载 {img.FormatName} 固件: {img.Data.Length} B @ 0x{img.BaseAddress:X8}");

            string? blPath = WinUsbIapClient.FindBootloaderDevicePaths().FirstOrDefault();
            if (blPath is null && triggerAppFirst)
            {
                if (selectedFtdi is null)
                    throw new InvalidOperationException("未找到 Bootloader 设备，且未选择 FTDI App 设备用于软触发");

                Log($"通过 D2XX ({selectedFtdi.SerialNumber}) 软触发进入 Bootloader...");
                await Task.Run(() =>
                {
                    if (!D2xxNative.TriggerBootloader(selectedFtdi.SerialNumber, out string err))
                        throw new InvalidOperationException(err);
                });

                Log("等待 WinUSB Bootloader (4348:55E1) 枚举...");
                blPath = await Task.Run(() => WinUsbIapClient.WaitForBootloader(8000));
            }

            if (blPath is null)
                throw new InvalidOperationException("未检测到 WinUSB Bootloader 设备 (VID 4348 : PID 55E1)");

            await Task.Run(() =>
            {
                using var client = new WinUsbIapClient();
                client.Open(blPath);
                var blInfo = client.QueryInfo();
                Log($"已连接 WinUSB Bootloader: {blInfo.Name} {blInfo.Version} (0x{blInfo.AppBase:X8}..0x{blInfo.FlashEnd:X8})");

                client.FlashAndVerify(img, (ratio, msg) =>
                {
                    Dispatcher.Invoke(() =>
                    {
                        PrgFlash.Value = Math.Clamp(ratio * 100.0, 0, 100);
                        TxtProgressState.Text = msg;
                    });
                });
            });

            Log("刷写与全片校验通过！等待新 App 重枚举...");
            await Task.Delay(2500);
            RefreshDevices();
            if (selectedFtdi is not null)
            {
                var post = D2xxNative.QueryAppInfo(selectedFtdi.SerialNumber, out _);
                if (post is not null)
                {
                    TxtAppStatus.Text = $"App {post.AppVersion}  |  BL {post.BootloaderVersion}  |  USB {(post.IsUsbHighSpeed ? "HS" : "FS")}  |  {post.ExtraIntfName}  |  UID {post.Uid32Hex}";
                    Log($"升级闭环验证通过: App {post.AppVersion} | BL {post.BootloaderVersion}");
                }
            }
        }
        catch (Exception ex)
        {
            Log($"[ERROR] 升级失败: {ex.Message}");
            MessageBox.Show($"升级失败：\n{ex.Message}", "FTLink Studio", MessageBoxButton.OK, MessageBoxImage.Error);
        }
        finally
        {
            SetBusy(false);
        }
    }

    private void BtnClearLog_Click(object sender, RoutedEventArgs e) => TxtLog.Clear();

    // =========================================================================
    // Tab 2: Pin & Build Configurator
    // =========================================================================
    private void SyncConfigFromUi()
    {
        if (CmbFtdiDev.SelectedItem is string dev) _config.FtdiDev = dev;
        if (CmbExtraIntf.SelectedItem is string ext) _config.ExtraIntf = ext;
        _config.LedEnable = ChkLedEnable.IsChecked == true;
        if (CmbLedPort.SelectedItem is string lp) _config.LedPort = lp;
        if (CmbLedPin.SelectedItem is int lpin) _config.LedPin = lpin;
        _config.LedActiveHigh = ChkLedHigh.IsChecked == true;

        _config.BootBtnEnable = ChkBootBtn.IsChecked == true;
        if (CmbBtnPort.SelectedItem is string bp) _config.BootBtnPort = bp;
        if (CmbBtnPin.SelectedItem is int bpin) _config.BootBtnPin = bpin;

        _config.UseHwSpi = ChkHwSpi.IsChecked == true;
        _config.UidSerial = ChkUidSn.IsChecked == true;
        _config.SwdDualWire = ChkSwdDualWire.IsChecked == true;
        _config.ForceUsbFs = ChkForceFs.IsChecked == true;
        _config.DebugPrint = ChkDebugPrint.IsChecked == true;

        _config.UsbManufStr = TxtUsbManuf.Text.Trim();
        _config.UsbProdStr = TxtUsbProd.Text.Trim();
        _config.UsbUartStr = TxtUsbUart.Text.Trim();
        _config.UsbDapStr = TxtUsbDap.Text.Trim();
        _config.DapVendorStr = TxtDapVendor.Text.Trim();
        _config.UsbSnPrefix = TxtSnPrefix.Text.Trim();
    }

    private void UpdateConfigPreview()
    {
        SyncConfigFromUi();
        var conflicts = CodeGenerator.ValidatePinConflicts(_config);
        if (conflicts.Count == 0)
        {
            BdrConflict.Background = new SolidColorBrush(Color.FromRgb(0xDA, 0xFB, 0xE1));
            BdrConflict.BorderBrush = new SolidColorBrush(Color.FromRgb(0x4A, 0xC2, 0x6B));
            TxtConflictSummary.Foreground = new SolidColorBrush(Color.FromRgb(0x11, 0x63, 0x29));
            TxtConflictSummary.Text = "引脚检查通过：与 JTAG (PA4~7)、UART (PA2~3)、USB、SWD 预留均无冲突";
        }
        else
        {
            BdrConflict.Background = new SolidColorBrush(Color.FromRgb(0xFF, 0xF8, 0xC5));
            BdrConflict.BorderBrush = new SolidColorBrush(Color.FromRgb(0xD4, 0xA7, 0x2C));
            TxtConflictSummary.Foreground = new SolidColorBrush(Color.FromRgb(0x9A, 0x67, 0x00));
            TxtConflictSummary.Text = string.Join(Environment.NewLine, conflicts);
        }

        TxtPreviewHeader.Text = CodeGenerator.GenerateBoardCfgHeader(_config);
        TxtPreviewCmake.Text = CodeGenerator.GenerateBuildOptionsCmake(_config);
    }

    private void ConfigControl_Changed(object sender, RoutedEventArgs e)
    {
        if (_uiReady) UpdateConfigPreview();
    }

    private void GridMpssePins_CellEditEnding(object sender, DataGridCellEditEndingEventArgs e)
    {
        Dispatcher.BeginInvoke(UpdateConfigPreview);
    }

    private void BtnRefreshPreview_Click(object sender, RoutedEventArgs e) => UpdateConfigPreview();

    private void BtnWriteConfigFiles_Click(object sender, RoutedEventArgs e)
    {
        UpdateConfigPreview();
        string? ws = FindWorkspaceRoot();
        if (ws is null)
        {
            MessageBox.Show("未能自动定位 FTDI_Sim_Workspace 根目录（需包含 App 与 Bootloader 目录）。", "FTLink Studio", MessageBoxButton.OK, MessageBoxImage.Warning);
            return;
        }

        var conflicts = CodeGenerator.ValidatePinConflicts(_config);
        if (conflicts.Any(c => c.StartsWith("[冲突]")))
        {
            var r = MessageBox.Show($"检测到引脚冲突：\n{string.Join("\n", conflicts)}\n\n仍要写入文件吗？",
                "引脚冲突警告", MessageBoxButton.YesNo, MessageBoxImage.Warning);
            if (r != MessageBoxResult.Yes) return;
        }

        string hdrPath = Path.Combine(ws, "App", "User", "board_cfg.h");
        string cmakePath = Path.Combine(ws, "App", "build_options.cmake");
        File.WriteAllText(hdrPath, TxtPreviewHeader.Text);
        File.WriteAllText(cmakePath, TxtPreviewCmake.Text);

        MessageBox.Show($"已写入配置文件：\n- {hdrPath}\n- {cmakePath}\n\n重新编译 App 即可生效。",
            "写入成功", MessageBoxButton.OK, MessageBoxImage.Information);
    }
}
