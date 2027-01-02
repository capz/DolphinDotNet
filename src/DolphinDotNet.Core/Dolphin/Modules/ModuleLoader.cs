using System;
using System.IO;
using Dolphin.IO;

namespace Dolphin.Modules;

/// <summary>Selects the installation used by generated GameCube module owners.</summary>
public static class ModuleLoader
{
    private static ModuleContentBinding? current;

    /// <summary>Borrow the validated mount on the application thread. Close all module
    /// owners before disposing this binding. The game still owns the mount.</summary>
    public static ModuleContentBinding UseContent(LaunchContent content)
    {
        if (content == null) throw new ArgumentNullException("content");
        CheckThread();
        if (current != null) throw new InvalidOperationException("The module content mount is already selected.");
        if (!content.IsValid) throw new IOException("Cannot bind an inactive module content mount.");
        current = new ModuleContentBinding(content);
        return current;
    }

    internal static ModuleContentBinding Current()
    {
        CheckThread();
        if (current == null) throw new InvalidOperationException("Call ModuleLoader.UseContent before loading modules.");
        return current;
    }

    internal static void Release(ModuleContentBinding binding)
    {
        CheckThread();
        if (current != binding) return;
        if (binding.Owners != 0) throw new InvalidOperationException("Dispose every loaded module before releasing its content binding.");
        current = null;
    }

    private static void CheckThread()
    {
        if (NativeModule.ModuleCheckThread() != 0)
            throw new InvalidOperationException("Use GameCube modules on the application thread.");
    }
}

/// <summary>Lifetime of the selected module content root.</summary>
public sealed class ModuleContentBinding : IDisposable
{
    internal readonly LaunchContent Content;
    internal int Owners;
    internal ModuleContentBinding(LaunchContent content) { Content = content; }
    public void Dispose() => ModuleLoader.Release(this);
}
