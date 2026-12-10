using System;
using System.IO;
using Dolphin.Formats;

internal static class BtiTextureChecks
{
    private static int assertions;
    private static void Check(bool condition, string message)
    {
        assertions++;
        if (!condition) throw new Exception("BTI regression: " + message);
    }

    private static void Reject(Action action, string message)
    {
        bool rejected = false;
        try { action(); } catch (InvalidDataException) { rejected = true; }
        Check(rejected, message);
    }

    private static void W16(byte[] data, int offset, int value)
    { data[offset] = (byte)(value >> 8); data[offset + 1] = (byte)value; }

    private static void W32(byte[] data, int offset, int value)
    {
        data[offset] = (byte)(value >> 24); data[offset + 1] = (byte)(value >> 16);
        data[offset + 2] = (byte)(value >> 8); data[offset + 3] = (byte)value;
    }

    private static int LevelBytes(int format, int width, int height)
    {
        int tileWidth = format == 0 || format == 1 || format == 2 || format == 8 ||
            format == 9 || format == 14 ? 8 : 4;
        int tileHeight = format == 0 || format == 8 || format == 14 ? 8 : 4;
        return ((width + tileWidth - 1) / tileWidth) *
            ((height + tileHeight - 1) / tileHeight) * (format == 6 ? 64 : 32);
    }

    private static byte[] Fixture(int format, int width, int height, int mips)
    {
        int payload = 0, w = width, h = height;
        for (int level = 0; level < mips; level++)
        { payload += LevelBytes(format, w, h); w = Math.Max(1, w / 2); h = Math.Max(1, h / 2); }
        var source = new byte[64 + payload];
        source[0] = (byte)format; W16(source, 2, width); W16(source, 4, height);
        source[6] = 2; source[7] = 1; source[0x14] = 5; source[0x15] = 1;
        source[0x18] = (byte)mips; W32(source, 0x1C, 64);
        for (int i = 64; i < source.Length; i++) source[i] = (byte)(i * 13 + 7);
        return source;
    }

    private static byte[] IndexedFixture(int format, int paletteFormat, int width, int height, int mips)
    {
        var source = Fixture(format, width, height, mips);
        source[9] = (byte)paletteFormat; W16(source, 0xA, 4); W32(source, 0xC, 32);
        int[] palette = paletteFormat == 0 ? new[] { 0x1020, 0x4050, 0x8090, 0xC0F0 } :
            paletteFormat == 1 ? new[] { 0xF800, 0x07E0, 0x001F, 0xFFFF } :
            new[] { 0xFC00, 0x83E0, 0x801F, 0x4F0A };
        for (int i = 0; i < palette.Length; i++) W16(source, 32 + i * 2, palette[i]);
        // Padding deliberately contains invalid indices. Only actual image
        // pixels may be sampled when the final mips are smaller than a GX tile.
        for (int i = 64; i < source.Length; i++) source[i] = 255;
        int start = 64, w = width, h = height;
        int tw = format == 10 ? 4 : 8, th = format == 8 ? 8 : 4;
        for (int level = 0; level < mips; level++)
        {
            for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                int block = start + (y / th * ((w + tw - 1) / tw) + x / tw) * 32;
                int pixel = y % th * tw + x % tw, color = (x + y + level) % 4;
                if (format == 8)
                {
                    int shift = (1 - pixel % 2) * 4;
                    source[block + pixel / 2] = (byte)((source[block + pixel / 2] & ~(15 << shift)) | color << shift);
                }
                else if (format == 9) source[block + pixel] = (byte)color;
                else W16(source, block + pixel * 2, 0xC000 | color);
            }
            start += LevelBytes(format, w, h); w = Math.Max(1, w / 2); h = Math.Max(1, h / 2);
        }
        return source;
    }

    private static void CheckIndexedPixels(byte[] source, int paletteFormat, int width, int height, int mips)
    {
        byte[][] colors = paletteFormat == 0 ? new[] {
            new byte[] { 32, 32, 32, 16 }, new byte[] { 80, 80, 80, 64 },
            new byte[] { 144, 144, 144, 128 }, new byte[] { 240, 240, 240, 192 } } :
            paletteFormat == 1 ? new[] {
            new byte[] { 255, 0, 0, 255 }, new byte[] { 0, 255, 0, 255 },
            new byte[] { 0, 0, 255, 255 }, new byte[] { 255, 255, 255, 255 } } : new[] {
            new byte[] { 255, 0, 0, 255 }, new byte[] { 0, 255, 0, 255 },
            new byte[] { 0, 0, 255, 255 }, new byte[] { 255, 0, 170, 145 } };
        var original = (byte[])source.Clone();
        var linear = BtiTexture.Read(source).Rgba;
        for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
        {
            byte[] color = colors[(x + y) % 4];
            int p = (y * width + x) * 4;
            Check(linear[p] == color[0] && linear[p + 1] == color[1] &&
                linear[p + 2] == color[2] && linear[p + 3] == color[3], "indexed linear fallback texel color");
        }
        var package = BtiTexture.CreateNativePackage(source)!;
        Check(package[8] == 6 && package[24] == mips, "indexed package format and mip count");
        Check(source.AsSpan().SequenceEqual(original), "indexed source remains immutable");
        int offset = 32, w = width, h = height;
        for (int level = 0; level < mips; level++)
        {
            for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                byte[] color = colors[(x + y + level) % 4];
                int tile = offset + (y / 4 * ((w + 3) / 4) + x / 4) * 64;
                int p = (y % 4 * 4 + x % 4) * 2;
                Check(package[tile + p] == color[3] && package[tile + p + 1] == color[0] &&
                    package[tile + 32 + p] == color[1] && package[tile + 33 + p] == color[2],
                    "indexed GX mip texel color");
            }
            // GX padding is deterministic transparent black, not source tile padding.
            if (w < 4 || h < 4)
                Check(package[offset + 30] == 0 && package[offset + 31] == 0 &&
                    package[offset + 62] == 0 && package[offset + 63] == 0, "indexed mip padding");
            offset += ((w + 3) / 4) * ((h + 3) / 4) * 64;
            w = Math.Max(1, w / 2); h = Math.Max(1, h / 2);
        }
        Check(offset == package.Length, "complete indexed mip payload");
    }

    private static long PackageAllocation(byte[] source, out int bytes)
    {
        BtiTexture.CreateNativePackage(source); // Warm the same path before measurement.
        long start = GC.GetAllocatedBytesForCurrentThread();
        byte[] package = BtiTexture.CreateNativePackage(source)!;
        long allocated = GC.GetAllocatedBytesForCurrentThread() - start;
        bytes = package.Length; GC.KeepAlive(package);
        return allocated;
    }

    public static int Run()
    {
        assertions = 0;
        foreach (int format in new[] { 0, 1, 2, 3, 4, 5, 6, 14 })
        {
            var source = Fixture(format, 16, 8, 5);
            var original = (byte[])source.Clone();
            var info = BtiTexture.ReadInfo(source);
            Check(info.Width == 16 && info.Height == 8 && info.ImageFormat == format &&
                info.MipCount == 5 && info.WrapS == 2 && info.WrapT == 1 &&
                info.MinFilter == 5 && info.MagFilter == 1, "metadata includes sampler fields");
            byte[] package = BtiTexture.CreateNativePackage(source)!;
            Check(package[8] == format && package[24] == 5, "native format and mips retained");
            Check(package.AsSpan(32).SequenceEqual(source.AsSpan(64)), "native tiled bytes copied exactly");
            Check(source.AsSpan().SequenceEqual(original), "native source remains immutable");
            Reject(() => BtiTexture.CreateNativePackage(source.AsSpan(0, source.Length - 1).ToArray()),
                "truncated native mip rejected");
        }
        foreach (int format in new[] { 8, 9, 10 })
        foreach (int palette in new[] { 0, 1, 2 })
        {
            var source = IndexedFixture(format, palette, 16, 8, 5);
            CheckIndexedPixels(source, palette, 16, 8, 5);
            var bad = (byte[])source.Clone(); W16(bad, 0xA, 0);
            Reject(() => BtiTexture.ReadInfo(bad), "empty palette rejected by metadata");
            bad = (byte[])source.Clone(); W32(bad, 0xC, bad.Length - 1);
            Reject(() => BtiTexture.ReadInfo(bad), "truncated palette rejected by metadata");
            bad = (byte[])source.Clone(); bad[64] = 0xFF; bad[65] = 0xFF;
            Reject(() => BtiTexture.CreateNativePackage(bad), "invalid indexed base texel rejected");
            bad = source.AsSpan(0, source.Length - 1).ToArray();
            Reject(() => BtiTexture.CreateNativePackage(bad), "truncated indexed mip rejected");
            int last = source.Length - 32;
            bad = (byte[])source.Clone(); bad[last] = 0xFF; bad[last + 1] = 0xFF;
            Reject(() => BtiTexture.CreateNativePackage(bad), "invalid indexed final mip rejected");
            var odd = IndexedFixture(format, palette, 3, 3, 1);
            Check(BtiTexture.Read(odd).Rgba.Length == 36 && BtiTexture.CreateNativePackage(odd) == null,
                "indexed non-power-of-two fallback");
            odd[64] = 0xFF; odd[65] = 0xFF;
            Reject(() => BtiTexture.CreateNativePackage(odd), "non-power-of-two invalid indices rejected");
        }

        var cmpr = Fixture(14, 1024, 1024, 1);
        long nativeAllocated = PackageAllocation(cmpr, out int nativeBytes);
        Check(nativeAllocated <= nativeBytes + 256, "CMPR packaging avoids RGBA image allocations");
        var indexed = IndexedFixture(9, 2, 128, 128, 8);
        long indexedAllocated = PackageAllocation(indexed, out int indexedBytes);
        Check(indexedAllocated <= indexedBytes + 256, "indexed packaging allocates only its final mip payload");
        BtiTexture.ReadInfo(cmpr);
        long beforeInfo = GC.GetAllocatedBytesForCurrentThread();
        var metadata = BtiTexture.ReadInfo(cmpr);
        long infoAllocated = GC.GetAllocatedBytesForCurrentThread() - beforeInfo;
        Check(infoAllocated == 0 && metadata.Width == 1024, "metadata parsing is allocation-free");
        Console.WriteLine("BTI allocation checks: CMPR=" + nativeAllocated + " B, indexed=" +
            indexedAllocated + " B, metadata=" + infoAllocated + " B");
        return assertions;
    }
}
