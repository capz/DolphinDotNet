# GameCube relocatable modules

**GameCube · REL v3 · Experimental**

A game can load the code for a screen, use it, and give the memory back before
starting the next screen. The GameCube executable (`.dol`) keeps running. Each
relocatable module (`.rel`) can load at a different address in main memory
(MEM1) on every visit.

The first use case is AnimalTown. The title menu needs to return the town the
player chose. The game needs that choice after the menu's code is gone.

[Implementation handoff](gamecube-rel-handoff.md) · [Memory accounting](#reading-moduleinfo) · [AnimalTown migration](gamecube-rel-handoff.md#animaltown-pilot)

## Using a module

```csharp
TitleResult choice;
using (var title = TitleModule.Load())
{
    choice = title.Run(request);
}

HandleTitleChoice(choice);
```

Read this block in execution order.

1. `Load()` reads `modules/title.rel`, allocates MEM1, links the module to the running game and initializes it. All of this happens synchronously.
2. `Run` is an ordinary typed method. The IDE knows its parameters and return type. Other exported methods can be called within the same block.
3. The closing brace calls `Dispose()`. It unloads the module even on an early return or an exception. The game can reuse the released native memory.
4. `HandleTitleChoice` runs in the main executable. The result remains valid there.

**The braces matter.** A `using var title` at the top of a game loop keeps the
module loaded until the end of that iteration. Put the closing brace before
town loading, cloud restore or staging an updater.

### Selecting where modules come from

At startup, bind the game's already validated [content mount](launch-context.md)
for the lifetime of the game loop.

```csharp
using Dolphin.Modules;

// content is the LaunchContent already selected by the game.
using (ModuleLoader.UseContent(content))
{
    RunGameLoop();
}
```

The binding borrows the mount. Dispose it before disposing the mount. Only
one binding can be active on the application executor. A second binding,
loading without a binding or ending a binding with live modules is an error.
The loader resolves paths through that mount and checks its generation. It
never searches another device for a missing file. This lets a game use the
same `TitleModule.Load()` call on disc and SD.

## Declaring a module

Keep the implementation in the game project. Mark a static class with the
module's file name stem. Mark each method the game should be able to call.

```csharp
using Dolphin.Modules;

[RelocatableModule("title")]
internal static class Title
{
    [ModuleExport]
    internal static TitleResult Run(TitleRequest request)
    {
        return TitleScreen.RunMenu(request);
    }
}
```

The SDK generates the owner in the same namespace as the class.

| Developer writes | SDK supplies |
| --- | --- |
| `[RelocatableModule("title")] static class Title` | A sealed `TitleModule` owner implementing `IDisposable`, with a private constructor |
| `[ModuleExport] static TitleResult Run(TitleRequest request)` | An instance method `TitleResult Run(TitleRequest request)` |
| A call to `TitleModule.Load()` | A new, fully initialized owner or an exception with the failing module and stage |
| `title.Info` | An immutable `Dolphin.Modules.ModuleInfo` snapshot for this load |
| A `using` block | The call to `Dispose()` that releases the owner |

The class name gives the C# name. The attribute gives the stable content path.
Renaming `Title` to `MainMenu` changes the generated type to `MainMenuModule`
while keeping `modules/title.rel`. Pick a class name without a `Module` suffix.
The two attributes, binding and info type live in `Dolphin.Modules`. There is
no project per screen, runtime symbol lookup by string or public pointer API.

### What belongs on each side?

| Keep in the main executable | Eligible for the title REL |
| --- | --- |
| The game loop, loader, renderer, save system and shared helpers | The menu's input, drawing and options logic |
| `TitleRequest`, `TitleResult`, configuration and selected town data | Private helper methods reached only through the menu |
| Type information, GC roots, managed statics, string literals and dispatch tables | Native code, its private compiler constants and zero-initialized native storage |

An export is an entry point for the compiler's ownership analysis. It does
not move a complete C# assembly. For example, AnimalTown's loading screen also
draws the dotted title backdrop. The shared drawing code stays resident.

For the first version use synchronous, non-generic static exports on a
top-level, non-generic static class. Reserve `Load`, `Info` and `Dispose` for the
generated owner. Use simple values or resident data objects
for arguments and results. The [handoff](gamecube-rel-handoff.md#managed-boundary)
defines the supported types. Keep menu state in local objects. Managed static
fields persist across loads and their type initializers run under normal
process-wide rules. Native BSS starts at zero on every load.

## Building and deploying

Use the DolphinDotNet SDK and reference `DolphinDotNet.GameCube`. The generator
runs even with `DndBuildNative=false`, so code completion and diagnostics work
before a PowerPC build. Call the generated owner from game code. A direct call
to `Title.Run` or a delegate to that method produces diagnostic `DNDREL003`.

Run `dotnet build -c Release`. Deploy the DOL and its matching `modules/`
directory together. For a disc, include the directory in the filesystem
table under the game's content root. For SD, copy the same directory under
the bound content root. A bare DOL cannot supply the files. Rebuild and ship
the pair together whenever the host changes. The loader verifies the exact
file length and digest before executing any module code.

For manual builds use `--bundle` and Make. The native directory contains
`Game.dol`, `modules/*.rel` and `Game.dnd-report.txt`. Read `DEPENDENCIES.txt`
to check which methods actually moved. See the [bootable two-module example](gamecube-rel-handoff.md#reproduce-the-smoke-test)
for a working disc layout and failure checks.

## Reading ModuleInfo

Every generated owner has the same `Info` property. A developer who only wants
to run a screen can ignore it. A developer investigating memory can save the
snapshot and inspect it after disposing the module.

```csharp
ModuleInfo info;
TitleResult choice;
using (var title = TitleModule.Load())
{
    info = title.Info;
    choice = title.Run(request);
}

Console.WriteLine("Code bytes " + info.CodeSize);
Console.WriteLine("Data bytes " + info.DataSize);
Console.WriteLine("Zero-initialized bytes " + info.BssSize);
Console.WriteLine("MEM1 reserved while loaded " + info.MemoryUsage);
HandleTitleChoice(choice);
```

All sizes and alignments are **bytes**. All properties are read-only.
`Info` returns the same snapshot on every read, including after disposal.
It retains no references into the module. Its measurements describe the
successful load and stay unchanged after release.

| Property | C# type | Meaning |
| --- | --- | --- |
| `Name` | `string` | File name stem, such as `"title"` |
| `ModuleId` | `uint` | Nonzero REL identifier unique within the game. ID 0 belongs to the main executable. |
| `FormatVersion` | `int` | REL header version. The first release reads and writes version 3. |
| `SectionCount` | `int` | Number of section table entries, including empty entries |
| `Alignment` | `int` | Image alignment required by the REL header |
| `BssAlignment` | `int` | BSS alignment required by the REL header |
| `CodeSize` | `int` | Sum of initialized sections marked executable |
| `DataSize` | `int` | Sum of other initialized sections, including read-only constants |
| `BssSize` | `int` | Validated header size of storage zeroed on load. These bytes have no file payload. |
| `FileSize` | `int` | Exact REL file length, including tables, relocations and padding |
| `FixSize` | `int` | REL v3 header offset where potentially reclaimable relocation data starts. The first loader retains those bytes. |
| `MemoryUsage` | `int` | Native MEM1 bytes reserved exclusively for this loaded module, including retained tables and allocation rounding |

`BssSize` comes from the REL header. The loader derives `CodeSize` and
`DataSize` from the section table and measures `MemoryUsage` from its own
allocation requests. Section sizes include padding inside each declared
section. Gaps between sections and REL bookkeeping belong only in the file
and allocation totals.

### Worked example

Suppose a REL contains 4,096 bytes of code, 640 bytes of initialized data
and 96 bytes of BSS. The file measures 5,016 bytes including 280 bytes of
tables and padding. The first loader keeps the whole file in memory.

| Allocation | Size requested from the native allocator |
| --- | ---: |
| Image, rounded up to 32 bytes | 5,024 B |
| BSS, rounded up to 64 bytes | 128 B |
| **MemoryUsage** | **5,152 B** |

Adding `CodeSize` to `FileSize` would count the instructions twice.
`MemoryUsage` excludes temporary loader scratch, allocator-private headers,
the resident registry, managed heap objects and resources created by the
screen. Measure peak usage and actual free memory separately.
A released block can help a later native
allocation without increasing the managed heap's capacity.

## Lifetime and failures

- A successful load has one owner. A second load of the same live module fails. Up to 16 different modules may coexist if memory permits. Reload after disposal creates a fresh owner.
- You can call another loaded module through its owner. Reentering a module while one of its exports is active throws `InvalidOperationException`.
- All loading, calls and disposal happen on the application executor. The first version rejects unloading during an active call. The owner stays valid so the caller can retry after the call returns.
- Disposing a released owner again is harmless. Calling an export through it throws `ObjectDisposedException`, even if another instance has since reused the address.
- Missing files, invalid contents, incompatible builds and insufficient memory fail before the game receives an owner. The loader unwinds partial work. A menu error propagates through the normal managed exception path.
- Keep error handling in resident code. A diagnostic should read like `Cannot load title from modules/title.rel. This file belongs to a different game build. Reinstall the matching game and modules.`

| Failure | Exception |
| --- | --- |
| File missing, read failed or mount changed | `IOException` |
| Invalid REL, wrong build or unsupported relocation | `InvalidDataException` |
| Native allocation failed | `OutOfMemoryException` |
| Wrong executor, missing binding, duplicate load, failed initialization or busy owner | `InvalidOperationException` |
| Export called after release | `ObjectDisposedException` |

The first release targets modules built with their matching DolphinDotNet
executable. Files follow the public GameCube REL layout. A game still needs
the right host functions, addresses and calling conventions. Arbitrary retail
modules and dynamic CLR assembly loading are outside this scope.
