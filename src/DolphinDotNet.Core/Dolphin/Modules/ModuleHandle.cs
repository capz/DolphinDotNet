using System;
using System.ComponentModel;
using System.IO;

namespace Dolphin.Modules;

/// <summary>Runtime support for SDK-generated owners. Use the generated Load method in game code.</summary>
[EditorBrowsable(EditorBrowsableState.Never)]
public sealed class ModuleHandle : IDisposable
{
    private readonly ModuleContentBinding binding;
    private int token;
    public ModuleInfo Info { get; }

    private ModuleHandle(string name)
    {
        binding = ModuleLoader.Current();
        if (!binding.Content.IsValid) throw new IOException("Content mount changed before loading " + name);
        string path = binding.Content.GetPath("modules/" + name + ".rel");
        token = NativeModule.ModuleLoad(name, path);
        if (token <= 0) Fail(name, token);
        try
        {
            if (!binding.Content.IsValid) throw new IOException("Content mount changed while loading " + name);
            Info = new ModuleInfo(name, token);
            binding.Owners++;
        }
        catch
        {
            NativeModule.ModuleDispose(token);
            throw;
        }
    }

    public static ModuleHandle Load(string name) => new ModuleHandle(name);

    public void Enter(int ordinal)
    {
        if (token == 0) throw new ObjectDisposedException(Info.Name);
        int result = NativeModule.ModuleEnter(token, ordinal);
        if (result != 0) Fail(Info.Name, result);
    }

    public void Leave()
    {
        int result = NativeModule.ModuleLeave(token);
        if (result != 0) Fail(Info.Name, result);
    }

    public void Dispose()
    {
        if (token == 0) return;
        int result = NativeModule.ModuleDispose(token);
        if (result != 0) Fail(Info.Name, result);
        token = 0;
        binding.Owners--;
    }

    private static void Fail(string name, int status)
    {
        if (status == -1) throw new IOException("Cannot read modules/" + name + ".rel from the selected content mount.");
        if (status == -2) throw new InvalidDataException("Invalid or incompatible module " + name + ". Reinstall the matching game and modules.");
        if (status == -3) throw new OutOfMemoryException("Insufficient MEM1 to load " + name);
        if (status == -4) throw new InvalidOperationException("Module is already loaded: " + name);
        if (status == -5) throw new ObjectDisposedException(name);
        if (status == -6) throw new InvalidOperationException("Module is busy: " + name);
        if (status == -7) throw new InvalidOperationException("Use the application thread for module " + name);
        if (status == -8) throw new InvalidOperationException("Initialization failed for module " + name);
        if (status == -9) throw new InvalidOperationException("No free module slot to load " + name);
        if (status == -10) throw new PlatformNotSupportedException("GameCube module loading is unavailable.");
        throw new InvalidDataException("Invalid export or module status for " + name);
    }
}
