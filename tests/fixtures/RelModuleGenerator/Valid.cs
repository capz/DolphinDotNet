using Dolphin.Modules;

namespace Game;

internal enum Choice : uint { Title, Town }

internal sealed class Request
{
    internal ulong Id;
    internal Request? Next;
    internal int[] Values = new int[1];
    internal bool? Option;
}

[RelocatableModule("title-screen_1")]
internal static class Title
{
    [ModuleExport] internal static Request? Run(Request? @event) => @event;
    [ModuleExport] internal static void Close() { }
    [ModuleExport] internal static bool Check(Choice choice, uint count) => choice == Choice.Town && count == 1;
    [ModuleExport] internal static string Name(string value) => value;
}

internal static class Program
{
    internal static void Visit(Dolphin.IO.LaunchContent content)
    {
        using (ModuleLoader.UseContent(content))
        {
            ModuleInfo snapshot;
            Request? answer;
            using (var title = TitleModule.Load())
            {
                snapshot = title.Info;
                answer = title.Run(new Request { Id = 0x1234567887654321, Next = null, Option = true });
                title.Close();
                if (!title.Check(Choice.Town, 1) || title.Name("title-screen_1") != snapshot.Name)
                    throw new System.Exception();
            }
            if (answer!.Id == 0 || snapshot.MemoryUsage < snapshot.FileSize) throw new System.Exception();
        }
    }

    private static void Main() { }
}
