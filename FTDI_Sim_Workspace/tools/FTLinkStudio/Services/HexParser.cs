using System;
using System.Collections.Generic;
using System.IO;

namespace FTLinkStudio.Services;

public sealed record FirmwareImage(
    uint BaseAddress,
    byte[] Data,
    string SourcePath,
    string FormatName);

public static class HexParser
{
    public const uint AppFlashBase = 0x08005000;
    public const uint AppFlashEnd = 0x08040000;
    private const uint AliasBase = 0x00005000;

    public static FirmwareImage LoadFirmware(string filePath)
    {
        if (!File.Exists(filePath))
            throw new FileNotFoundException("固件文件不存在", filePath);

        string ext = Path.GetExtension(filePath).ToLowerInvariant();
        if (ext == ".bin")
        {
            byte[] raw = File.ReadAllBytes(filePath);
            if (raw.Length == 0)
                throw new InvalidDataException("BIN 文件为空");
            if (AppFlashBase + (uint)raw.Length > AppFlashEnd)
                throw new InvalidDataException($"固件大小 {raw.Length} B 超出 App Flash 上限 ({AppFlashEnd - AppFlashBase} B)");
            return new FirmwareImage(AppFlashBase, raw, filePath, "RAW BIN");
        }

        if (ext == ".hex" || ext == ".ihex")
        {
            return ParseIntelHex(filePath);
        }

        throw new NotSupportedException($"不支持的固件格式 '{ext}'，请选择 .hex 或 .bin 文件");
    }

    private static FirmwareImage ParseIntelHex(string filePath)
    {
        var mem = new SortedDictionary<uint, byte>();
        uint upperLinear = 0;
        uint upperSegment = 0;
        int lineNo = 0;

        foreach (string rawLine in File.ReadLines(filePath))
        {
            lineNo++;
            string line = rawLine.Trim();
            if (string.IsNullOrEmpty(line)) continue;
            if (!line.StartsWith(':'))
                throw new InvalidDataException($"HEX 第 {lineNo} 行缺少 ':' 前缀");

            int byteCount = Convert.ToInt32(line.Substring(1, 2), 16);
            uint addr16 = Convert.ToUInt32(line.Substring(3, 4), 16);
            int recType = Convert.ToInt32(line.Substring(7, 2), 16);

            int expectedLen = 1 + (byteCount + 5) * 2;
            if (line.Length < expectedLen)
                throw new InvalidDataException($"HEX 第 {lineNo} 行长度不足");

            byte sum = 0;
            for (int i = 0; i < byteCount + 5; i++)
                sum += Convert.ToByte(line.Substring(1 + i * 2, 2), 16);
            if (sum != 0)
                throw new InvalidDataException($"HEX 第 {lineNo} 行校验和错误");

            switch (recType)
            {
                case 0x00: // Data
                    uint baseAddr = upperLinear + upperSegment + addr16;
                    for (int i = 0; i < byteCount; i++)
                    {
                        byte b = Convert.ToByte(line.Substring(9 + i * 2, 2), 16);
                        mem[baseAddr + (uint)i] = b;
                    }
                    break;
                case 0x01: // EOF
                    break;
                case 0x02: // Extended Segment Address
                    upperSegment = Convert.ToUInt32(line.Substring(9, 4), 16) << 4;
                    upperLinear = 0;
                    break;
                case 0x04: // Extended Linear Address
                    upperLinear = Convert.ToUInt32(line.Substring(9, 4), 16) << 16;
                    upperSegment = 0;
                    break;
                case 0x03:
                case 0x05:
                    break;
                default:
                    throw new InvalidDataException($"HEX 第 {lineNo} 行包含未知记录类型 0x{recType:X2}");
            }
        }

        if (mem.Count == 0)
            throw new InvalidDataException("HEX 文件不包含任何有效数据段");

        uint minAddr = uint.MaxValue;
        uint maxAddr = 0;
        foreach (uint k in mem.Keys)
        {
            if (k < minAddr) minAddr = k;
            if (k > maxAddr) maxAddr = k;
        }

        // CH32V30x App Link.ld maps FLASH origin to 0x00005000 (aliased to 0x08005000).
        uint remapOffset = 0;
        if (minAddr >= AliasBase && maxAddr < 0x00040000)
        {
            remapOffset = 0x08000000;
            minAddr += remapOffset;
            maxAddr += remapOffset;
        }

        if (minAddr < AppFlashBase || maxAddr >= AppFlashEnd)
        {
            throw new InvalidDataException(
                $"HEX 地址范围 0x{minAddr:X8}..0x{maxAddr:X8} 超出 App 区域 [0x{AppFlashBase:X8}, 0x{AppFlashEnd:X8})，请确认选择了 App 固件而非 Bootloader");
        }

        int imageLen = (int)(maxAddr - AppFlashBase + 1);
        var buf = new byte[imageLen];
        Array.Fill(buf, (byte)0xFF);

        foreach (var kv in mem)
        {
            uint mapped = kv.Key + remapOffset;
            buf[mapped - AppFlashBase] = kv.Value;
        }

        return new FirmwareImage(AppFlashBase, buf, filePath, "Intel HEX");
    }
}
