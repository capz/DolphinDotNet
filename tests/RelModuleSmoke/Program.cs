using System;
using Dolphin.IO;
using Dolphin.Modules;
using Dolphin.Storage;

internal static class Program
{
    internal static int Visits;
    internal static int Shared(int value) => value + 1;

    private static int Main()
    {
        var mount = LaunchContent.Mount("", new LaunchContentOptions {
            Fallbacks = new[] { new LaunchContentLocation(MountConfiguration.Disc()) }
        });
        if (!mount.Succeeded) throw new InvalidOperationException("Mount failed");
        using var content = mount.Content!;
        using var binding = ModuleLoader.UseContent(content);
        Console.WriteLine("REL V3 / DISC");
        Choice first;
        using (var title = TitleModule.Load())
        {
            var stats = title.Info;
            if (stats.CodeSize <= 0 || stats.BssSize < 0 || stats.MemoryUsage < stats.FileSize ||
                stats.FormatVersion != 3 || stats.Name != "title") return 1;
            Console.WriteLine("CODE  " + stats.CodeSize + "  DATA  " + stats.DataSize);
            Console.WriteLine("BSS   " + stats.BssSize + "  MEM1  " + stats.MemoryUsage);
            using (var second = OtherModule.Load())
            {
                if (second.Info.ModuleId == stats.ModuleId || second.Double(7) != 14) return 2;
                first = title.Run(new Choice(20));
                if (first.Value != 42) return 3;
            }
            try { title.Fail(); return 4; }
            catch (InvalidOperationException) { }
            try { TitleModule.Load().Dispose(); return 5; }
            catch (InvalidOperationException) { }
            Console.WriteLine("TWO MODULES / EXCEPTION OK");
        }
        var stale = TitleModule.Load();
        stale.Dispose();
        stale.Dispose();
        for (int i = 0; i < 100; ++i)
        {
            using var next = TitleModule.Load();
            if (i == 0)
            {
                try { stale.Run(new Choice(1)); return 6; }
                catch (ObjectDisposedException) { }
            }
            if (next.Run(new Choice(i)).Value != Shared(i) * 2) return 7;
        }
        if (Visits != 101 || stale.Info.CodeSize == 0) return 8;
        Console.WriteLine("100 RELOADS / STALE OWNER OK");
        if (first.Payload == null || first.Payload[0] != 20 || first.Value != 42) return 9;
        Console.WriteLine("RESULT SURVIVED GC / UNLOAD");
        return 0;
    }
}

internal sealed class Choice
{
    internal readonly int Value;
    internal byte[]? Payload;
    internal Choice(int value) { Value = value; }
}

[RelocatableModule("title")]
internal static class Title
{
    private static int Transform(int n) => Program.Shared(n) * 2;

    [ModuleExport]
    internal static Choice Run(Choice choice)
    {
        Program.Visits++;
        // Across 100 visits this exceeds the default 256 KiB heap several
        // times. The first result stays rooted after its module is gone.
        var result = new Choice(Transform(choice.Value));
        result.Payload = new byte[8192];
        result.Payload[0] = (byte)choice.Value;
        return result;
    }

    [ModuleExport]
    internal static void Fail() => throw new InvalidOperationException("test unwind");
}

[RelocatableModule("other")]
internal static class Other
{
    [ModuleExport]
    internal static int Double(int value) => value * 2;
}
