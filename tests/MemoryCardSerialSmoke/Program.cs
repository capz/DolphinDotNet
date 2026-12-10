using System;
using Dolphin.Storage;

internal static class Program
{
    private static int Main()
    {
        var bytes = new byte[14];
        for (int i = 0; i < 12; i++) bytes[i + 1] = (byte)(i * 19);
        var flash = MemoryCardFlashId.FromBytes(bytes, 1);
        string hex = flash.ToString();
        if (hex != "001326394C5F728598ABBED1") return 1;
        if (!MemoryCardFlashId.TryParse("001326394c5f728598abbed1", out var parsed) || parsed != flash) return 2;
        if (!flash.Equals((object)parsed) || flash.GetHashCode() != parsed.GetHashCode()) return 3;
        if (MemoryCardFlashId.TryParse("001326394C5F728598ABBEDG", out parsed) || parsed != default(MemoryCardFlashId)) return 4;
        if (MemoryCardFlashId.Parse(hex) != flash) return 5;
        var copy = flash.ToByteArray(); copy[0] = 1;
        if (flash.ToString() != hex) return 6;
        flash.CopyTo(bytes, 1);
        if (bytes[12] != 0xd1 || bytes[0] != 0 || bytes[13] != 0) return 7;
        try { MemoryCardFlashId.Parse("bad"); return 8; } catch (FormatException) { }

        // POSIX storage can model card files, but must never manufacture
        // device or container serials from its directory path or save data.
        var identity = new MemoryCardIdentity("DSRL", "01");
        var card = MemoryCard.Mount(StorageDevice.MemoryCardSlotA, identity);
        using (var shared = MemoryCard.Mount(StorageDevice.MemoryCardSlotA, identity))
        {
            try { shared.ReadDeviceSerial(); return 9; } catch (PlatformNotSupportedException) { }
            try { shared.ReadContainerSerial(); return 10; } catch (PlatformNotSupportedException) { }
            try { shared.ReadSerials(); return 11; } catch (PlatformNotSupportedException) { }
        }
        if (!Storage.IsMounted(StorageDevice.MemoryCardSlotA)) return 12;
        // Explicit unmount/remount changes the generation. Disposal of the
        // old managed handle must not release the replacement's reference.
        Storage.Unmount(StorageDevice.MemoryCardSlotA);
        using (var replacement = MemoryCard.Mount(StorageDevice.MemoryCardSlotA, identity))
        {
            try { card.ReadAllBytes("old-generation"); return 19; } catch (InvalidOperationException) { }
            try { card.WriteAllBytes("old-generation", new byte[1]); return 20; } catch (InvalidOperationException) { }
            if (replacement.GetEntries().Length != 0) return 21;
            card.Dispose(); card.Dispose();
            if (!Storage.IsMounted(StorageDevice.MemoryCardSlotA)) return 13;
            try { card.ReadSerials(); return 14; } catch (ObjectDisposedException) { }
            try { replacement.ReadSerials(); return 15; } catch (PlatformNotSupportedException) { }
        }
        if (Storage.IsMounted(StorageDevice.MemoryCardSlotA)) return 16;

        // Keep every manager reader reachable through the real managed API.
        // The ordinary host reports unsupported when opening the manager.
        try
        {
            using (var manager = MemoryCardManager.Open(StorageDevice.MemoryCardSlotA))
            {
                var device = manager.ReadDeviceSerial();
                ulong container = manager.ReadContainerSerial();
                var both = manager.ReadSerials();
                if (both.DeviceSerial != device || both.ContainerSerial != container) return 17;
            }
            return 18;
        }
        catch (PlatformNotSupportedException) { }
        Console.WriteLine("Memory card serial AOT value semantics, host unsupported reads and session-bound release passed.");
        return 0;
    }
}
