// Exercise the real managed lifetime code on the host. Stub only the target's
// mount and native loader so failures can be injected between ownership steps.
using System;
using System.IO;
using Dolphin.IO;
using Dolphin.Modules;

namespace Dolphin.IO
{
    public sealed class LaunchContent
    {
        public bool IsValid = true;
        public string GetPath(string path) => "dvd:/" + path;
    }
}

namespace Dolphin.Modules
{
    internal static class NativeModule
    {
        internal static int ThreadStatus, LoadStatus, EnterStatus, Active, Unloads;
        internal static bool FailSnapshot;
        private static int token, next;
        internal static int ModuleCheckThread() => ThreadStatus;
        internal static int ModuleLoad(string name, string path)
        {
            if (path != "dvd:/modules/test.rel" || name != "test") throw new Exception("Unexpected module path");
            if (LoadStatus != 0) return LoadStatus;
            if (token != 0) return -4;
            return token = ++next;
        }
        internal static int ModuleInfo(int owner, int index)
        {
            if (owner != token || token == 0) throw new Exception("Invalid owner");
            if (FailSnapshot) throw new OutOfMemoryException();
            return new[] { -1, 3, 5, 32, 64, 4096, 640, 96, 5016, 4800, 5152 }[index];
        }
        internal static int ModuleEnter(int owner, int ordinal)
        {
            if (owner != token || token == 0 || ordinal != 0) throw new Exception("Invalid entry");
            if (EnterStatus != 0) return EnterStatus;
            if (Active != 0) return -6;
            Active++;
            return 0;
        }
        internal static int ModuleLeave(int owner)
        {
            if (owner != token || Active != 1) throw new Exception("Unbalanced managed leave");
            Active--;
            return 0;
        }
        internal static int ModuleDispose(int owner)
        {
            if (owner != token || token == 0) throw new Exception("Duplicate native release");
            if (Active != 0) return -6;
            token = 0;
            Unloads++;
            return 0;
        }
    }
}

[RelocatableModule("test")]
internal static class Test
{
    internal static TestModule? Current;
    [ModuleExport] internal static int Run(int action)
    {
        if (NativeModule.Active != 1) throw new Exception("Missing guard");
        if (action == 1) throw new ApplicationException();
        if (action == 2) Current!.Dispose();
        return 42;
    }
}

internal static class Program
{
    private static void Expect<T>(Action body) where T : Exception
    {
        try { body(); }
        catch (T) { return; }
        throw new Exception("Expected " + typeof(T));
    }

    private static void Main()
    {
        var mount = new LaunchContent();
        Expect<ArgumentNullException>(() => ModuleLoader.UseContent(null!));
        Expect<InvalidOperationException>(() => TestModule.Load());
        NativeModule.ThreadStatus = -7;
        Expect<InvalidOperationException>(() => ModuleLoader.UseContent(mount));
        NativeModule.ThreadStatus = 0;
        using var root = ModuleLoader.UseContent(mount);
        Expect<InvalidOperationException>(() => ModuleLoader.UseContent(mount));
        NativeModule.LoadStatus = -1;
        Expect<IOException>(() => TestModule.Load());
        NativeModule.LoadStatus = -2;
        Expect<InvalidDataException>(() => TestModule.Load());
        NativeModule.LoadStatus = -3;
        Expect<OutOfMemoryException>(() => TestModule.Load());
        NativeModule.LoadStatus = 0;
        NativeModule.FailSnapshot = true;
        Expect<OutOfMemoryException>(() => TestModule.Load());
        NativeModule.FailSnapshot = false;
        var owner = Test.Current = TestModule.Load();
        var info = owner.Info;
        Expect<InvalidOperationException>(() => TestModule.Load());
        Expect<InvalidOperationException>(root.Dispose);
        NativeModule.EnterStatus = -7;
        Expect<InvalidOperationException>(() => owner.Run(0));
        NativeModule.EnterStatus = 0;
        Expect<ApplicationException>(() => owner.Run(1));
        Expect<InvalidOperationException>(() => owner.Run(2));
        if (owner.Run(0) != 42 || NativeModule.Active != 0) throw new Exception("Stuck entry");
        owner.Dispose();
        owner.Dispose();
        using (var next = TestModule.Load())
        {
            Expect<ObjectDisposedException>(() => owner.Run(0));
            if (next.Run(0) != 42) throw new Exception("Reload failed");
        }
        if (NativeModule.Unloads != 3 || owner.Info != info || info.Name != "test" ||
            info.ModuleId != uint.MaxValue || info.CodeSize != 4096 || info.DataSize != 640 ||
            info.BssSize != 96 || info.MemoryUsage != 5152 || info.FileSize != 5016 ||
            info.FixSize != 4800 || info.SectionCount != 5 || info.Alignment != 32 ||
            info.BssAlignment != 64 || info.FormatVersion != 3) throw new Exception("Snapshot mismatch");
        mount.IsValid = false;
        Expect<IOException>(() => TestModule.Load());
    }
}
