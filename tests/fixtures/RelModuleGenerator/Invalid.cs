using System;
using Dolphin.Modules;

[RelocatableModule("../x")]
internal static class BadStem { [ModuleExport] internal static void Go() {} }

[RelocatableModule("reserved")]
internal static class Reserved { [ModuleExport] public static void Dispose() {} }

[RelocatableModule("unsafe")]
internal static class UnsafeExports
{
    [ModuleExport] public static void Ref(ref int value) { }
    [ModuleExport] public static void Generic<T>() { }
    [ModuleExport] private static void Hidden() { }
    [ModuleExport] public static ulong Wide() => 0;
    [ModuleExport] public static void Visit(Callbacks callbacks) { }
    [ModuleExport] internal static int Test() => 1;
    [ModuleExport] internal static int Test(int value) => value;
}

internal sealed class Callbacks { public Action? OnReturn; }

[RelocatableModule("repeat")]
internal static class First { [ModuleExport] internal static void Go() {} }
[RelocatableModule("repeat")]
internal static class Second { [ModuleExport] internal static void Go() {} }

[RelocatableModule("collision")]
internal static class Name { [ModuleExport] internal static void Go() {} }
internal sealed class NameModule {}

[RelocatableModule("direct")]
internal static class Direct
{
    [ModuleExport] internal static void Go() { }
    internal static void Invalid() => Go();
}

internal static class Program
{
    [ModuleExport] internal static void Orphan() { }
    private static void Main()
    {
        Direct.Go();
        Action action = Direct.Go;
    }
}
