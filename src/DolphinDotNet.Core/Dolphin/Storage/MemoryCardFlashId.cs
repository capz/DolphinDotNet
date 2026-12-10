using System;

namespace Dolphin.Storage;

/// <summary>The twelve device flash-ID bytes, excluding their checksum.
/// This immutable value preserves the device byte order. It is an identifier,
/// not proof of authenticity or a guarantee of uniqueness on every device.</summary>
public readonly struct MemoryCardFlashId : IEquatable<MemoryCardFlashId>
{
    public const int ByteLength = 12;
    private readonly uint first, second, third;

    private MemoryCardFlashId(uint first, uint second, uint third)
    { this.first = first; this.second = second; this.third = third; }

    /// <summary>Copy twelve bytes beginning at offset into an immutable value.</summary>
    public static MemoryCardFlashId FromBytes(byte[] bytes, int offset = 0)
    {
        if (bytes == null) throw new ArgumentNullException("bytes");
        if (offset < 0 || offset > bytes.Length) throw new ArgumentOutOfRangeException("offset");
        if (bytes.Length - offset < ByteLength) throw new ArgumentException("A memory card flash ID requires twelve bytes.", "bytes");
        return new MemoryCardFlashId(ReadWord(bytes, offset), ReadWord(bytes, offset + 4), ReadWord(bytes, offset + 8));
    }

    /// <summary>Copy the twelve bytes in their original device order.</summary>
    public void CopyTo(byte[] destination, int offset = 0)
    {
        if (destination == null) throw new ArgumentNullException("destination");
        if (offset < 0 || offset > destination.Length) throw new ArgumentOutOfRangeException("offset");
        if (destination.Length - offset < ByteLength) throw new ArgumentException("The destination must have room for twelve bytes.", "destination");
        WriteWord(destination, offset, first);
        WriteWord(destination, offset + 4, second);
        WriteWord(destination, offset + 8, third);
    }

    /// <summary>Return a new array containing the twelve device bytes.</summary>
    public byte[] ToByteArray()
    {
        var result = new byte[ByteLength];
        CopyTo(result);
        return result;
    }

    /// <summary>Parse exactly twenty-four hexadecimal digits, case-insensitively.
    /// Separators, prefixes and surrounding whitespace are not accepted.</summary>
    public static MemoryCardFlashId Parse(string value)
    {
        if (value == null) throw new ArgumentNullException("value");
        if (!TryParse(value, out var result)) throw new FormatException("A memory card flash ID requires exactly twenty-four hexadecimal digits.");
        return result;
    }

    /// <summary>Parse exactly twenty-four hexadecimal digits. Failure returns
    /// false and sets the result to default; zero is also a valid parsed value.</summary>
    public static bool TryParse(string? value, out MemoryCardFlashId result)
    {
        result = default;
        if (value == null || value.Length != ByteLength * 2) return false;
        uint a = 0, b = 0, c = 0;
        for (int i = 0; i < value.Length; i++)
        {
            int digit = HexDigit(value[i]);
            if (digit < 0) return false;
            if (i < 8) a = (a << 4) | (uint)digit;
            else if (i < 16) b = (b << 4) | (uint)digit;
            else c = (c << 4) | (uint)digit;
        }
        result = new MemoryCardFlashId(a, b, c);
        return true;
    }

    /// <summary>Exactly twenty-four uppercase hexadecimal digits, including
    /// leading zeroes, in the original device byte order.</summary>
    public override string ToString()
    {
        var text = new char[ByteLength * 2];
        WriteHex(text, 0, first);
        WriteHex(text, 8, second);
        WriteHex(text, 16, third);
        return new string(text);
    }

    public bool Equals(MemoryCardFlashId other) =>
        first == other.first && second == other.second && third == other.third;
    public override bool Equals(object? other) => other is MemoryCardFlashId && Equals((MemoryCardFlashId)other);
    public override int GetHashCode()
    {
        unchecked
        {
            uint hash = (2166136261u ^ first) * 16777619u;
            hash = (hash ^ second) * 16777619u;
            return (int)((hash ^ third) * 16777619u);
        }
    }
    public static bool operator ==(MemoryCardFlashId left, MemoryCardFlashId right) => left.Equals(right);
    public static bool operator !=(MemoryCardFlashId left, MemoryCardFlashId right) => !left.Equals(right);

    private static uint ReadWord(byte[] bytes, int offset) =>
        (uint)bytes[offset] << 24 | (uint)bytes[offset + 1] << 16 | (uint)bytes[offset + 2] << 8 | bytes[offset + 3];
    private static void WriteWord(byte[] bytes, int offset, uint word)
    {
        bytes[offset] = (byte)(word >> 24);
        bytes[offset + 1] = (byte)(word >> 16);
        bytes[offset + 2] = (byte)(word >> 8);
        bytes[offset + 3] = (byte)word;
    }
    private static int HexDigit(char value)
    {
        if (value >= '0' && value <= '9') return value - '0';
        if (value >= 'A' && value <= 'F') return value - 'A' + 10;
        if (value >= 'a' && value <= 'f') return value - 'a' + 10;
        return -1;
    }
    private static void WriteHex(char[] text, int offset, uint word)
    {
        const string digits = "0123456789ABCDEF";
        for (int i = 0; i < 8; i++) text[offset + i] = digits[(int)((word >> ((7 - i) * 4)) & 15)];
    }
}
