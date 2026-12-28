using System.Buffers.Binary;

namespace DolphinDotNet.Imaging;

/// <summary>Offline conversion of a single big-endian DNMD texture record, including all GX mip levels.</summary>
public static class ModelTexture
{
    // Bit zero remains the filter. Zero in the format field is legacy RGBA8.
    public const int Cmpr = 14 << 8;
    public static int LevelBytes(int w, int h, bool cmpr) =>
        cmpr ? checked(((w + 7) / 8) * ((h + 7) / 8) * 32) : checked(w * h * 4);

    private static int Read(ReadOnlySpan<byte> data, int at) => BinaryPrimitives.ReadInt32BigEndian(data[at..]);

    /// <summary>Preserves the original record when any mip has fractional alpha or encoding cannot save space.</summary>
    public static byte[] Compress(ReadOnlySpan<byte> record)
    {
        if (record.Length < 28) throw new InvalidDataException("Short texture descriptor.");
        int w = Read(record, 0), h = Read(record, 4), levels = Read(record, 8), filter = Read(record, 20);
        if (w is < 4 or > 1024 || h is < 4 or > 1024 || levels is < 1 or > 9 ||
            Read(record, 12) is < 0 or > 2 || Read(record, 16) is < 0 or > 2 ||
            (filter & ~1) is not (0 or Cmpr) || Read(record, 24) != record.Length - 28)
            throw new InvalidDataException("Invalid texture descriptor.");
        int input = 28, output = 28;
        for (int i = 0; i < levels; i++)
        {
            int x = w >> i, y = h >> i;
            if (x < 4 || y < 4 || ((x | y) & 3) != 0)
                throw new InvalidDataException("Invalid RGBA8 tile dimensions.");
            input += LevelBytes(x, y, filter > 1);
            output += LevelBytes(x, y, true);
        }
        if (input != record.Length) throw new InvalidDataException("Invalid texture payload.");
        if (output >= input) return record.ToArray();
        for (int tile = 28; tile < input; tile += 64)
            for (int j = 0; j < 32; j += 2)
                if (record[tile + j] is not (0 or 255)) return record.ToArray();

        byte[] result = new byte[output];
        record[..20].CopyTo(result);
        BinaryPrimitives.WriteInt32BigEndian(result.AsSpan(20), filter | Cmpr);
        BinaryPrimitives.WriteInt32BigEndian(result.AsSpan(24), output - 28);
        int start = 28, dest = 28;
        for (int lod = 0; lod < levels; lod++, w >>= 1, h >>= 1)
        {
            // GX CMPR groups four 4x4 blocks into each 8x8 tile, TL/TR/BL/BR.
            for (int y = 0; y < h; y += 8)
            for (int x = 0; x < w; x += 8)
            for (int sub = 0; sub < 4; sub++)
            {
                int row = Math.Min(y / 4 + sub / 2, h / 4 - 1);
                int col = Math.Min(x / 4 + sub % 2, w / 4 - 1);
                Block(record.Slice(start + (row * (w / 4) + col) * 64, 64), result.AsSpan(dest, 8));
                dest += 8;
            }
            start += LevelBytes(w, h, false);
        }
        return result;
    }

    private readonly record struct Color(int R, int G, int B)
    {
        public int Packed => ((R >> 3) << 11) | ((G >> 2) << 5) | (B >> 3);
        public static Color Decode(int n) => new((n >> 11) * 255 / 31, ((n >> 5) & 63) * 255 / 63, (n & 31) * 255 / 31);
        public int Error(Color c) => (R-c.R)*(R-c.R) + (G-c.G)*(G-c.G) + (B-c.B)*(B-c.B);
        public Color Mix(Color c, int a) => new((R*a+c.R*(8-a))/8, (G*a+c.G*(8-a))/8, (B*a+c.B*(8-a))/8);
    }

    private static void Block(ReadOnlySpan<byte> src, Span<byte> dst)
    {
        Span<Color> pixels = stackalloc Color[16];
        // A farthest-pair fit turns orange fur grey when a block also
        // contains black padding and white highlights. Try the distinct
        // endpoint pairs and score the actual GX palette against every
        // covered texel, giving extra weight to saturated accents.
        Span<int> candidates = stackalloc int[16];
        Span<int> weights = stackalloc int[16];
        int count = 0;
        bool cutout = false;
        for (int i = 0; i < 16; i++)
        {
            if (src[i*2] == 0) { cutout = true; continue; }
            var p = new Color(src[i*2+1], src[32+i*2], src[33+i*2]);
            pixels[i] = p;
            int chroma = Math.Max(p.R, Math.Max(p.G,p.B)) - Math.Min(p.R, Math.Min(p.G,p.B));
            weights[i] = 1 + chroma / 48;
            if (!candidates[..count].Contains(p.Packed)) candidates[count++] = p.Packed;
        }
        int a = 0, b = 0, bestScore = int.MaxValue;
        for (int i = 0; i < count; i++)
        for (int j = 0; j <= i; j++)
        {
            int x = candidates[i], y = candidates[j];
            if (cutout ? x > y : x < y) (x,y) = (y,x);
            if (!cutout && x == y) { if (x == 65535) y--; else x++; }
            Color first = Color.Decode(x), last = Color.Decode(y);
            Color left = first.Mix(last, cutout ? 4 : 5), right = last.Mix(first, 5);
            int score = 0;
            for (int k = 0; k < 16 && score < bestScore; k++)
            {
                if (src[k*2] == 0) continue;
                Color p = pixels[k];
                int error = Math.Min(p.Error(first), Math.Min(p.Error(last), p.Error(left)));
                score += weights[k] * (cutout ? error : Math.Min(error, p.Error(right)));
            }
            if (score < bestScore) { bestScore = score; a = x; b = y; }
        }
        BinaryPrimitives.WriteUInt16BigEndian(dst, (ushort)a);
        BinaryPrimitives.WriteUInt16BigEndian(dst[2..], (ushort)b);
        Span<Color> palette = stackalloc Color[4];
        palette[0] = Color.Decode(a);
        palette[1] = Color.Decode(b);
        palette[2] = palette[0].Mix(palette[1], cutout ? 4 : 5);
        palette[3] = palette[1].Mix(palette[0], 5);
        uint bits = 0;
        for (int i = 0; i < 16; i++)
        {
            int best = 3, error = int.MaxValue;
            if (src[i*2] != 0)
                for (int j = 0; j < (cutout ? 3 : 4); j++)
                {
                    int d = pixels[i].Error(palette[j]);
                    if (d < error) { best = j; error = d; }
                }
            bits = (bits << 2) | (uint)best;
        }
        BinaryPrimitives.WriteUInt32BigEndian(dst[4..], bits);
    }
}
