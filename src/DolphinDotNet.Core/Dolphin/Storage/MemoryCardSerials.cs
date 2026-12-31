namespace Dolphin.Storage;

/// <summary>A snapshot of the device flash ID and formatted-container serial
/// read from the same mounted card. A format can change the container serial;
/// copied or emulated media can reproduce identifiers.</summary>
public readonly struct MemoryCardSerials
{
    public MemoryCardFlashId DeviceSerial { get; }
    /// <summary>The two header-derived serial words, first word in the high
    /// thirty-two bits. Format with X16 for a fixed-width hexadecimal value.</summary>
    public ulong ContainerSerial { get; }

    internal MemoryCardSerials(MemoryCardFlashId deviceSerial, ulong containerSerial)
    { DeviceSerial = deviceSerial; ContainerSerial = containerSerial; }

    internal const int NativeBytes = 20;
    internal static MemoryCardSerials FromNative(byte[] bytes) =>
        new MemoryCardSerials(MemoryCardFlashId.FromBytes(bytes), ContainerFromNative(bytes));
    internal static ulong ContainerFromNative(byte[] bytes)
    {
        // The native ABI uses device bytes followed by two big-endian words.
        ulong serial = 0;
        for (int i = 12; i < NativeBytes; i++) serial = (serial << 8) | bytes[i];
        return serial;
    }
}
