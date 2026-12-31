using System;
using System.IO;
using static Dolphin.Formats.GameCubeBinary;

namespace Dolphin.Formats;

/// <summary>BTI dimensions, format and sampler metadata without decoded pixels.</summary>
public readonly struct BtiTextureInfo
{
    public int Width { get; }
    public int Height { get; }
    public int ImageFormat { get; }
    public int PaletteFormat { get; }
    public int MipCount { get; }
    public byte WrapS { get; }
    public byte WrapT { get; }
    public byte MinFilter { get; }
    public byte MagFilter { get; }
    internal readonly int TileWidth, TileHeight, TileBytes, PaletteCount;
    internal readonly int ImageStart, PaletteStart;

    internal BtiTextureInfo(byte[] data, int tileWidth, int tileHeight, int tileBytes,
        int imageStart, int paletteStart)
    {
        Width = U16(data, 2); Height = U16(data, 4); ImageFormat = data[0];
        PaletteFormat = data[9]; PaletteCount = U16(data, 0xA);
        MipCount = data[0x18] == 0 ? 1 : data[0x18];
        WrapS = data[6]; WrapT = data[7]; MinFilter = data[0x14]; MagFilter = data[0x15];
        TileWidth = tileWidth; TileHeight = tileHeight; TileBytes = tileBytes;
        ImageStart = imageStart; PaletteStart = paletteStart;
    }
}

/// <summary>Standalone Nintendo BTI image decoder, including indexed and CMPR GX tiles.</summary>
public sealed class BtiTexture
{
    public int Width { get; }
    public int Height { get; }
    public int ImageFormat { get; }
    public int PaletteFormat { get; }
    public int MipCount { get; }
    public byte WrapS { get; }
    public byte WrapT { get; }
    public byte MinFilter { get; }
    public byte MagFilter { get; }
    public byte[] Rgba { get; }

    private BtiTexture(BtiTextureInfo info, byte[] rgba)
    {
        Width = info.Width; Height = info.Height; ImageFormat = info.ImageFormat;
        PaletteFormat = info.PaletteFormat; MipCount = info.MipCount;
        WrapS = info.WrapS; WrapT = info.WrapT; MinFilter = info.MinFilter;
        MagFilter = info.MagFilter; Rgba = rgba;
    }

    /// <summary>Validate the header, base image range and palette range without
    /// allocating pixel storage. Palette indices and mip ranges are checked by
    /// Read and CreateNativePackage when their pixels are consumed.</summary>
    public static BtiTextureInfo ReadInfo(byte[] data)
    {
        Check(data, 0, 0x20);
        if (data.Length > MaxAssetBytes) throw new InvalidDataException("BTI exceeds asset limit.");
        int fmt = data[0], width = U16(data, 2), height = U16(data, 4);
        int palFmt = data[9], palCount = U16(data, 0xA);
        if (width < 1 || height < 1 || width > 1024 || height > 1024)
            throw new InvalidDataException("BTI dimensions must be between 1 and 1024.");
        int tileW, tileH, tileBytes;
        switch (fmt)
        {
            case 0: case 8: tileW = 8; tileH = 8; tileBytes = 32; break;
            case 1: case 2: case 9: tileW = 8; tileH = 4; tileBytes = 32; break;
            case 3: case 4: case 5: case 10: tileW = 4; tileH = 4; tileBytes = 32; break;
            case 6: tileW = 4; tileH = 4; tileBytes = 64; break;
            case 14: tileW = 8; tileH = 8; tileBytes = 32; break;
            default: throw new NotSupportedException("Unsupported Nintendo GX texel format " + fmt);
        }
        long blocksWide = (width + tileW - 1) / tileW;
        long blocksHigh = (height + tileH - 1) / tileH;
        long imageBytes = blocksWide * blocksHigh * tileBytes;
        long imageStart = U32(data, 0x1C);
        Check(data, imageStart, imageBytes);
        bool indexed = fmt == 8 || fmt == 9 || fmt == 10;
        long paletteStart = U32(data, 0xC);
        if (indexed)
        {
            if (palFmt > 2 || palCount == 0 || palCount > 16384)
                throw new InvalidDataException("Invalid BTI palette.");
            Check(data, paletteStart, palCount * 2L);
        }
        // A non-indexed BTI need not have a meaningful palette offset.
        return new BtiTextureInfo(data, tileW, tileH, tileBytes, (int)imageStart,
            indexed ? (int)paletteStart : 0);
    }

    public static BtiTexture Read(byte[] data)
    {
        var info = ReadInfo(data);
        // Dimensions are bounded to 1024, so this product fits in Int32.
        var rgba = new byte[info.Width * info.Height * 4];
        DecodeLevel(data, info, info.Width, info.Height, info.ImageStart, rgba, 0, false);
        return new BtiTexture(info, rgba);
    }

    // Both linear fallback decoding and indexed GX conversion write directly
    // into the caller's final allocation. Null output validates indexed pixels
    // on the unsupported non-power-of-two package path without allocating RGBA.
    private static void DecodeLevel(byte[] data, BtiTextureInfo info, int width, int height,
        int imageStart, byte[]? output, int outputStart, bool tiled)
    {
        int fmt = info.ImageFormat, palFmt = info.PaletteFormat, palCount = info.PaletteCount;
        int tileW = info.TileWidth, tileH = info.TileHeight, tileBytes = info.TileBytes;
        int paletteStart = info.PaletteStart;
        int blocksWide = (width + tileW - 1) / tileW;
        int blocksHigh = (height + tileH - 1) / tileH;
        int outputColumns = (width + 3) / 4;
        for (int by = 0; by < blocksHigh; by++)
        for (int bx = 0; bx < blocksWide; bx++)
        {
            int block = (int)(imageStart + (by * blocksWide + bx) * tileBytes);
            for (int y = 0; y < tileH; y++)
            for (int x = 0; x < tileW; x++)
            {
                int px = bx * tileW + x, py = by * tileH + y;
                if (px >= width || py >= height) continue;
                int t = y * tileW + x;
                int r = 0, g = 0, b = 0, a = 255, color = 0;
                switch (fmt)
                {
                    case 0:
                        color = (t & 1) == 0 ? data[block + t / 2] >> 4 : data[block + t / 2] & 15;
                        r = Expand4(color); g = r; b = r;
                        break;
                    case 1: r = data[block + t]; g = r; b = r; break;
                    case 2:
                        color = data[block + t]; a = Expand4(color >> 4); r = Expand4(color & 15); g = r; b = r; break;
                    case 3:
                        a = data[block + t * 2]; r = data[block + t * 2 + 1]; g = r; b = r; break;
                    case 4:
                        Decode565(U16(data, block + t * 2), out r, out g, out b); break;
                    case 5:
                        Decode5A3(U16(data, block + t * 2), out r, out g, out b, out a); break;
                    case 6:
                        a = data[block + t * 2]; r = data[block + t * 2 + 1];
                        g = data[block + 32 + t * 2]; b = data[block + 32 + t * 2 + 1]; break;
                    case 8:
                    case 9:
                    case 10:
                        if (fmt == 8)
                            color = (t & 1) == 0 ? data[block + t / 2] >> 4 : data[block + t / 2] & 15;
                        else if (fmt == 9)
                            color = data[block + t];
                        else
                            color = U16(data, block + t * 2) & 0x3FFF;
                        if (color >= palCount) throw new InvalidDataException("BTI palette index outside table.");
                        int raw = U16(data, paletteStart + color * 2L);
                        if (palFmt == 0) { a = raw >> 8; r = raw & 255; g = r; b = r; }
                        else if (palFmt == 1) Decode565(raw, out r, out g, out b);
                        else Decode5A3(raw, out r, out g, out b, out a);
                        break;
                    case 14:
                        int quad = (y / 4 * 2 + x / 4) * 8;
                        int sub = block + quad;
                        int c0 = U16(data, sub), c1 = U16(data, sub + 2);
                        int code = (data[sub + 4 + y % 4] >> (6 - (x % 4) * 2)) & 3;
                        int r0, g0, b0, r1, g1, b1;
                        Decode565(c0, out r0, out g0, out b0);
                        Decode565(c1, out r1, out g1, out b1);
                        if (code == 0) { r = r0; g = g0; b = b0; }
                        else if (code == 1) { r = r1; g = g1; b = b1; }
                        else if (code == 2)
                        {
                            int w = c0 > c1 ? 2 : 1, d = c0 > c1 ? 3 : 2;
                            r = (r0 * w + r1) / d; g = (g0 * w + g1) / d; b = (b0 * w + b1) / d;
                        }
                        else if (c0 > c1) { r = (r0 + 2 * r1) / 3; g = (g0 + 2 * g1) / 3; b = (b0 + 2 * b1) / 3; }
                        else { a = 0; }
                        break;
                }
                if (output == null) continue;
                if (tiled)
                {
                    int tile = outputStart + (py / 4 * outputColumns + px / 4) * 64;
                    int element = (py % 4 * 4 + px % 4) * 2;
                    output[tile + element] = (byte)a;
                    output[tile + element + 1] = (byte)r;
                    output[tile + 32 + element] = (byte)g;
                    output[tile + 32 + element + 1] = (byte)b;
                }
                else
                {
                    int dst = outputStart + (py * width + px) * 4;
                    output[dst] = (byte)r; output[dst + 1] = (byte)g;
                    output[dst + 2] = (byte)b; output[dst + 3] = (byte)a;
                }
            }
        }
    }

    /// <summary>Build an immutable DNTX v2 package from the source's GX tiled
    /// bytes, retaining all mip levels. Indexed mips expand directly into RGBA8
    /// tiles. Non-power-of-two images return null for the linear RGBA fallback.</summary>
    public static byte[]? CreateNativePackage(byte[] data)
    {
        var image = ReadInfo(data);
        int fmt = image.ImageFormat;
        bool indexed = fmt == 8 || fmt == 9 || fmt == 10;
        if (!PowerOfTwo(image.Width) || !PowerOfTwo(image.Height))
        {
            // Preserve rejection of invalid base-level palette indices even
            // when the package format cannot represent these dimensions.
            if (indexed)
                DecodeLevel(data, image, image.Width, image.Height, image.ImageStart, null, 0, false);
            return null;
        }
        int mips = image.MipCount;
        if (mips < 1 || mips > 11) throw new InvalidDataException("Invalid BTI mip count.");
        int tileW = image.TileWidth, tileH = image.TileHeight, tileBytes = image.TileBytes;
        int width = image.Width, height = image.Height;
        int sourceBytes = 0, payload = 0;
        for (int level = 0; level < mips; level++)
        {
            int byteCount = AssetInt((long)((width + tileW - 1) / tileW) *
                ((height + tileH - 1) / tileH) * tileBytes);
            Check(data, (long)image.ImageStart + sourceBytes, byteCount);
            sourceBytes = AssetInt((long)sourceBytes + byteCount);
            int nativeBytes = indexed ? AssetInt((long)((width + 3) / 4) *
                ((height + 3) / 4) * 64) : byteCount;
            payload = AssetInt((long)payload + nativeBytes);
            if (payload > MaxAssetBytes - 32)
                throw new InvalidDataException("BTI texture package exceeds budget.");
            if (level + 1 < mips && width == 1 && height == 1)
                throw new InvalidDataException("BTI has more mip levels than image dimensions allow.");
            width = Math.Max(1, width / 2);
            height = Math.Max(1, height / 2);
        }
        var output = new byte[payload + 32];
        output[0] = (byte)'D'; output[1] = (byte)'N';
        output[2] = (byte)'T'; output[3] = (byte)'X';
        WriteLittle32(output, 4, 2); WriteLittle32(output, 8, indexed ? 6 : fmt);
        WriteLittle32(output, 12, image.Width); WriteLittle32(output, 16, image.Height);
        WriteLittle32(output, 20, payload); WriteLittle32(output, 24, mips);
        if (!indexed)
        {
            Array.Copy(data, image.ImageStart, output, 32, payload);
            return output;
        }

        width = image.Width; height = image.Height;
        int srcOffset = image.ImageStart, dstOffset = 32;
        for (int level = 0; level < mips; level++)
        {
            DecodeLevel(data, image, width, height, srcOffset, output, dstOffset, true);
            dstOffset += ((width + 3) / 4) * ((height + 3) / 4) * 64;
            srcOffset += ((width + tileW - 1) / tileW) * ((height + tileH - 1) / tileH) * tileBytes;
            width = Math.Max(1, width / 2); height = Math.Max(1, height / 2);
        }
        return output;
    }

    private static bool PowerOfTwo(int value) => value > 0 && (value & (value - 1)) == 0;

    private static void WriteLittle32(byte[] destination, int offset, int value)
    {
        destination[offset] = (byte)value;
        destination[offset + 1] = (byte)(value >> 8);
        destination[offset + 2] = (byte)(value >> 16);
        destination[offset + 3] = (byte)(value >> 24);
    }

    private static int Expand4(int v) => (v << 4) | v;
    private static int Expand5(int v) => (v << 3) | (v >> 2);
    private static int Expand6(int v) => (v << 2) | (v >> 4);
    private static void Decode565(int raw, out int r, out int g, out int b)
    {
        r = Expand5((raw >> 11) & 31); g = Expand6((raw >> 5) & 63); b = Expand5(raw & 31);
    }
    private static void Decode5A3(int raw, out int r, out int g, out int b, out int a)
    {
        if ((raw & 0x8000) != 0)
        {
            a = 255; r = Expand5((raw >> 10) & 31);
            g = Expand5((raw >> 5) & 31); b = Expand5(raw & 31);
        }
        else
        {
            a = (raw >> 12 & 7) * 255 / 7;
            r = Expand4((raw >> 8) & 15); g = Expand4((raw >> 4) & 15); b = Expand4(raw & 15);
        }
    }
}
