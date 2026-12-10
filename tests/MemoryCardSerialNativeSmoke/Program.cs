using System;
using Dolphin.Storage;

internal static class Program
{
    private const string DeviceHex = "0011223389ABCDEF80FFFE7F";
    private const ulong Container = 0xE2A1C387F0D5B64FUL;

    private static bool Expected(MemoryCardSerials serials) =>
        serials.DeviceSerial.ToString() == DeviceHex &&
        serials.ContainerSerial == Container;

    private static int Main()
    {
        // This smoke links an explicit synthetic card bridge. Production
        // desktop storage still reports serial reads as unsupported.
        var identity = new MemoryCardIdentity("DSRL", "01");
        var card = MemoryCard.Mount(StorageDevice.MemoryCardSlotA, identity);
        var snapshot = card.ReadSerials();
        if (!Expected(snapshot)) return 1;
        if (card.ReadDeviceSerial() != snapshot.DeviceSerial) return 2;
        if (card.ReadContainerSerial() != Container) return 3;
        var mutable = snapshot.DeviceSerial.ToByteArray();
        mutable[0] = 0xff;
        if (!Expected(snapshot) || !Expected(card.ReadSerials())) return 4;

        using (var zero = MemoryCard.Mount(StorageDevice.MemoryCardSlotB, identity))
        {
            var both = zero.ReadSerials();
            if (both.DeviceSerial != default(MemoryCardFlashId) || both.ContainerSerial != 0) return 5;
            if (zero.ReadDeviceSerial() != default(MemoryCardFlashId) || zero.ReadContainerSerial() != 0) return 6;
        }

        Storage.Unmount(StorageDevice.MemoryCardSlotA);
        try { card.ReadDeviceSerial(); return 7; } catch (InvalidOperationException) { }
        try { card.ReadContainerSerial(); return 8; } catch (InvalidOperationException) { }
        try { card.ReadSerials(); return 9; } catch (InvalidOperationException) { }
        using (var replacement = MemoryCard.Mount(StorageDevice.MemoryCardSlotA, identity))
        {
            try { card.ReadSerials(); return 10; } catch (InvalidOperationException) { }
            card.Dispose();
            if (!Storage.IsMounted(StorageDevice.MemoryCardSlotA) || !Expected(replacement.ReadSerials())) return 11;
        }
        try { card.ReadSerials(); return 12; } catch (ObjectDisposedException) { }
        if (!Expected(snapshot)) return 13;

        using (var manager = MemoryCardManager.Open(StorageDevice.MemoryCardSlotA))
        {
            var both = manager.ReadSerials();
            if (!Expected(both)) return 14;
            if (manager.ReadDeviceSerial() != both.DeviceSerial || manager.ReadContainerSerial() != Container) return 15;
            // The fixture injects a detach when refreshing the manager.
            try { manager.Refresh(); return 16; } catch (InvalidOperationException) { }
            try { manager.ReadDeviceSerial(); return 17; } catch (InvalidOperationException) { }
            try { manager.ReadContainerSerial(); return 18; } catch (InvalidOperationException) { }
            try { manager.ReadSerials(); return 19; } catch (InvalidOperationException) { }
            if (!Expected(both)) return 20;
        }
        using (var manager = MemoryCardManager.Open(StorageDevice.MemoryCardSlotB))
        {
            var both = manager.ReadSerials();
            if (both.DeviceSerial != default(MemoryCardFlashId) || both.ContainerSerial != 0) return 21;
            if (manager.ReadDeviceSerial() != default(MemoryCardFlashId) || manager.ReadContainerSerial() != 0) return 22;
        }
        Console.WriteLine("Memory card serial successful AOT snapshots, high bits, zeros and stale sessions passed.");
        return 0;
    }
}
