using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using Dolphin.Storage;

internal static class Program
{
    private static void Check(bool condition, string message)
    { if (!condition) throw new Exception(message); }

    private static void Throws<T>(Action action, string message) where T : Exception
    {
        try { action(); }
        catch (T) { return; }
        throw new Exception(message);
    }

    private static void Main()
    {
        const string expected = "0011223389ABCDEF80FFFE7F";
        byte[] raw = { 0x00, 0x11, 0x22, 0x33, 0x89, 0xab, 0xcd, 0xef, 0x80, 0xff, 0xfe, 0x7f };
        var source = new byte[19];
        for (int i = 0; i < source.Length; i++) source[i] = 0xa5;
        Array.Copy(raw, 0, source, 3, raw.Length);
        var value = MemoryCardFlashId.FromBytes(source, 3);
        Check(MemoryCardFlashId.ByteLength == 12 && Marshal.SizeOf<MemoryCardFlashId>() == 12, "The flash ID occupies twelve bytes without a referenced array.");
        Check(value.ToString() == expected, "Device order, leading zero and high bits must survive hexadecimal formatting.");
        source[3] = 0xff;
        Check(value.ToString() == expected, "An input array cannot mutate an existing identifier.");

        var copy = new byte[18];
        for (int i = 0; i < copy.Length; i++) copy[i] = 0x55;
        value.CopyTo(copy, 2);
        for (int i = 0; i < raw.Length; i++) Check(copy[i + 2] == raw[i], "CopyTo must retain all twelve bytes in device order.");
        Check(copy[0] == 0x55 && copy[1] == 0x55 && copy[14] == 0x55 && copy[17] == 0x55, "CopyTo must preserve bytes outside the selected range.");
        var firstCopy = value.ToByteArray();
        var secondCopy = value.ToByteArray();
        Check(!ReferenceEquals(firstCopy, secondCopy), "ToByteArray returns an independent copy.");
        firstCopy[0] = 0xff;
        Check(secondCopy[0] == 0 && value.ToString() == expected, "Mutating returned bytes cannot change the identifier.");

        var parsed = MemoryCardFlashId.Parse("0011223389abcdef80FfFe7f");
        Check(parsed == value && !(parsed != value) && parsed.Equals(value), "Hexadecimal parsing accepts mixed ASCII case.");
        Check(parsed.Equals((object)value) && !parsed.Equals(null) && !parsed.Equals(expected), "Boxed equality only accepts the same identifier type.");
        Check(parsed.GetHashCode() == value.GetHashCode(), "Equal IDs from different representations have equal hash codes.");
        var keyed = new Dictionary<MemoryCardFlashId, string> { [value] = "card" };
        Check(keyed[parsed] == "card", "Flash IDs work as value keys.");
        for (int i = 0; i < raw.Length; i++)
        {
            byte[] different = value.ToByteArray(); different[i] ^= 0x80;
            Check(MemoryCardFlashId.FromBytes(different) != value, "Equality must compare byte " + i + ".");
        }

        Check(default(MemoryCardFlashId).ToString() == "000000000000000000000000", "Default has an exact twenty-four-digit zero representation.");
        Check(MemoryCardFlashId.TryParse("000000000000000000000000", out var zero) && zero == default, "A zero-valued ID is not a failed read sentinel.");
        Check(MemoryCardFlashId.Parse("FFFFFFFFFFFFFFFFFFFFFFFF").ToString() == "FFFFFFFFFFFFFFFFFFFFFFFF", "All bits, including the unsigned high bits, survive parsing.");
        string?[] malformed = {
            null, "", "0011223389ABCDEF80FFFE7", "0011223389ABCDEF80FFFE7FF",
            "0011223389ABCDEF80FFFE7G", " 0011223389ABCDEF80FFFE7F", "0011223389ABCDEF80FFFE7F ",
            "0x0011223389ABCDEF80FFFE7F", "00112233-89ABCDEF80FFFE7F", "0011223389ABCDEF80FFFE7\n",
            "０011223389ABCDEF80FFFE7F"
        };
        foreach (string? invalid in malformed)
        {
            var result = value;
            Check(!MemoryCardFlashId.TryParse(invalid, out result) && result == default, "Malformed text must fail without a partially parsed result.");
            if (invalid != null) Throws<FormatException>(() => MemoryCardFlashId.Parse(invalid), "Parse must reject malformed hexadecimal text.");
        }
        Throws<ArgumentNullException>(() => MemoryCardFlashId.Parse(null!), "Parse must reject null.");
        Throws<ArgumentNullException>(() => MemoryCardFlashId.FromBytes(null!), "FromBytes must reject null.");
        Throws<ArgumentException>(() => MemoryCardFlashId.FromBytes(new byte[11]), "FromBytes must reject a truncated value.");
        Throws<ArgumentOutOfRangeException>(() => MemoryCardFlashId.FromBytes(raw, -1), "FromBytes must reject negative offsets.");
        Throws<ArgumentOutOfRangeException>(() => MemoryCardFlashId.FromBytes(raw, int.MaxValue), "FromBytes must validate offsets without overflow.");
        Throws<ArgumentException>(() => MemoryCardFlashId.FromBytes(raw, 1), "A partial range cannot supply a complete ID.");
        Throws<ArgumentNullException>(() => value.CopyTo(null!), "CopyTo must reject null.");
        Throws<ArgumentException>(() => value.CopyTo(new byte[11]), "CopyTo must reject a short destination.");
        Throws<ArgumentOutOfRangeException>(() => value.CopyTo(new byte[12], -1), "CopyTo must reject negative offsets.");
        Throws<ArgumentOutOfRangeException>(() => value.CopyTo(new byte[12], int.MaxValue), "CopyTo must validate offsets without overflow.");
        Throws<ArgumentException>(() => value.CopyTo(new byte[12], 1), "CopyTo cannot overrun the selected range.");

        // This is the native contract, with deliberately asymmetric words and
        // high bits set so host byte order or signed widening cannot pass.
        var native = new byte[20];
        Array.Copy(raw, native, raw.Length);
        native[12] = 0xfe; native[13] = 0xdc; native[14] = 0xba; native[15] = 0x98;
        native[16] = 0x87; native[17] = 0x65; native[18] = 0x43; native[19] = 0x21;
        var serials = MemoryCardSerials.FromNative(native);
        Check(serials.DeviceSerial == value && serials.ContainerSerial == 0xfedcba9887654321UL, "The snapshot decodes twelve device bytes followed by serial1 high and serial2 low, both big-endian.");
        Check(MemoryCardSerials.ContainerFromNative(native) == serials.ContainerSerial, "Independent and combined container reads agree.");
        Array.Clear(native, 0, native.Length);
        Check(serials.DeviceSerial == value && serials.ContainerSerial == 0xfedcba9887654321UL, "The snapshot must not retain its mutable native result buffer.");
        var zeroSnapshot = MemoryCardSerials.FromNative(native);
        Check(zeroSnapshot.DeviceSerial == default && zeroSnapshot.ContainerSerial == 0, "Zero serials remain valid snapshot data.");
        Console.WriteLine("Memory card serials: immutable 12-byte IDs, byte order, high bits, parsing, equality, range validation and native snapshot decoding passed.");
    }
}
