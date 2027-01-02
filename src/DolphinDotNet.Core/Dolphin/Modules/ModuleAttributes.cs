using System;
using System.ComponentModel;

namespace Dolphin.Modules;

/// <summary>Defines a GameCube module. The lowercase file stem names modules/&lt;name&gt;.rel.</summary>
[AttributeUsage(AttributeTargets.Class, Inherited = false)]
public sealed class RelocatableModuleAttribute : Attribute
{
    public string Name { get; }
    public RelocatableModuleAttribute(string name) { Name = name; }
}

/// <summary>Exposes a synchronous method through the generated module owner.</summary>
[AttributeUsage(AttributeTargets.Method, Inherited = false)]
public sealed class ModuleExportAttribute : Attribute { }

/// <summary>Identifies the generated resident entry point to the AOT compiler.</summary>
[EditorBrowsable(EditorBrowsableState.Never)]
[AttributeUsage(AttributeTargets.Method, Inherited = false)]
public sealed class ModuleGateAttribute : Attribute
{
    public string Name { get; }
    public int Ordinal { get; }
    public ModuleGateAttribute(string name, int ordinal) { Name = name; Ordinal = ordinal; }
}
