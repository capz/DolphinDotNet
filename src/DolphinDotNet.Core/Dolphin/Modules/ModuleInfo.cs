namespace Dolphin.Modules;

/// <summary>Immutable snapshot of a linked REL. All sizes and alignments are in bytes.
/// The snapshot stays readable after the owner has been disposed.</summary>
public sealed class ModuleInfo
{
    public string Name { get; }
    public uint ModuleId { get; }
    public int FormatVersion { get; }
    /// <summary>Number of section table entries, including empty entries.</summary>
    public int SectionCount { get; }
    public int Alignment { get; }
    public int BssAlignment { get; }
    /// <summary>Initialized executable sections.</summary>
    public int CodeSize { get; }
    /// <summary>Other initialized sections, including read-only constants.</summary>
    public int DataSize { get; }
    /// <summary>Storage zeroed on every load. These bytes have no file payload.</summary>
    public int BssSize { get; }
    /// <summary>Exact on-disk length including tables, relocations and padding.</summary>
    public int FileSize { get; }
    /// <summary>Offset of potentially reclaimable relocation data in the v3 image.</summary>
    public int FixSize { get; }
    /// <summary>Aligned native image and BSS allocations, excluding temporary scratch,
    /// allocator overhead, managed memory and resources created by the module.</summary>
    public int MemoryUsage { get; }

    internal ModuleInfo(string name, int token)
    {
        Name = name;
        ModuleId = (uint)NativeModule.ModuleInfo(token, 0);
        FormatVersion = NativeModule.ModuleInfo(token, 1);
        SectionCount = NativeModule.ModuleInfo(token, 2);
        Alignment = NativeModule.ModuleInfo(token, 3);
        BssAlignment = NativeModule.ModuleInfo(token, 4);
        CodeSize = NativeModule.ModuleInfo(token, 5);
        DataSize = NativeModule.ModuleInfo(token, 6);
        BssSize = NativeModule.ModuleInfo(token, 7);
        FileSize = NativeModule.ModuleInfo(token, 8);
        FixSize = NativeModule.ModuleInfo(token, 9);
        MemoryUsage = NativeModule.ModuleInfo(token, 10);
    }
}
