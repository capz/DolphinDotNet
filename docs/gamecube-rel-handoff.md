# GameCube REL implementation handoff

The [typed API](gamecube-rel-modules.md), GameCube AOT partition, v3 packer
and native loader are implemented. The SDK ships the generator, analyzer,
build rules and runtime sources. The AnimalTown rollout and physical hardware
validation are separate work.

## Reproduce the smoke test

Run these commands from the repository root with .NET 8, Python 3 and the
[GameCube native toolchain](standalone-native-builds.md) available.

```sh
make -C tests rel-check
python3 tests/rel_module_generator.py
dotnet build tests/RelModuleSmoke -c Release -p:DndBuildNative=true
python3 tests/RelModuleSmoke/disc.py tests/RelModuleSmoke/obj/Release/net8.0/native out-rel.iso
```

Open `out-rel.iso` in Dolphin. The [smoke program](../tests/RelModuleSmoke/Program.cs)
mounts the disc, calls two owners, throws through a gate, checks duplicate
and stale handles, and reloads the same module 100 times. Look for
`100 RELOADS / STALE OWNER OK`, `RESULT SURVIVED GC / UNLOAD` and
`MANAGED MAIN: OK`. Compare the displayed counts with
`tests/RelModuleSmoke/bin/Release/net8.0/RelModuleSmoke.dnd-report.txt`.
The [disc builder](../tests/RelModuleSmoke/disc.py) is a minimal fixture
for these two files. It uses the SDK's own apploader.

In the release smoke test under Dolphin, the title REL contained 696 bytes
of executable code, no data or BSS, and 1,144 bytes on disk. Its rounded
image occupied 1,152 bytes. The second REL occupied 160 bytes. These are
measurements from one toolchain build. The synthetic host fixtures
also exercise nonzero BSS. A one-byte change in the disc's title REL
produced `InvalidDataException` before the first export could execute.

For an isolated package check use
`python3 tests/rel_module_generator.py --feed out/packages` after
`python3 eng/pack.py --include-tools --version <version>`.
The [compiler suite](../tools/DolphinDotNet.Compiler.Tests/Program.cs)
also checks that a regular game omits the loader, that the two RELs own
different methods and that shared code stays in the DOL.

### Where to look

| Component | Responsibility |
| --- | --- |
| [Managed runtime](../src/DolphinDotNet.Core/Dolphin/Modules/) and [generator](../tools/DolphinDotNet.ModuleGenerator/) | Attribute validation, typed owners, content binding, errors and snapshots |
| [RelModulePlan](../tools/DolphinDotNet.Compiler/RelModulePlan.cs) and [ValueCBackend](../tools/DolphinDotNet.Compiler/ValueCBackend.cs) | Method ownership, shared declarations and checked calls |
| [GameCubeBundle](../tools/DolphinDotNet.Compiler/GameCubeBundle.cs) and [packer](../scripts/dnd_rel.py) | Object compilation, import retention, final link, catalog verification and size report |
| [Reader and linker](../source/rel.c), [GameCube adapter](../source/rel_gamecube.c) and [native interface](../include/dnd_rel.h) | Bounded validation, relocation, MEM1 allocation, cache synchronization and owner lifetime |
| [Driver](../tools/DolphinDotNet.Build/Program.cs) and [SDK targets](../sdk/DolphinDotNet.Sdk/Sdk/Sdk.targets) | Build, publish and clean files owned by each game |

## Compatibility and provenance

The implementation uses public descriptions of the file format, the PowerPC
ABI and original homebrew fixtures. It requires no Nintendo SDK files or
extracted game data. Inspect the emitted file independently with
`dtk rel info -r path/to/modules/title.rel`. The inspector is optional.

The first profile emits **big-endian GameCube REL v3**. Each module imports
only itself and the matching DOL. Different modules communicate through the
host. Reject foreign imports at build time and load time. Cross-module linking,
late resolution, older REL versions, external plugins, asynchronous loading and
ARAM caching can follow separately. No fixed executable slot is required.

The public REL format describes sections, imports and relocations. The
generated C# owner, named export contract, build catalog and ownership rules
belong to DolphinDotNet. Keep these out of the standard REL header. An
independent inspector must be able to read the file without our SDK.

| Public reference | Use |
| --- | --- |
| [REL structures and records in decomp-toolkit](https://github.com/encounter/decomp-toolkit/blob/3eb731496df4166bd26a0fe7979645f9262757ba/src/util/rel.rs#L24-L353) | Confirm layout, field widths and control records. |
| [Import order and v3 boundaries](https://github.com/encounter/decomp-toolkit/blob/3eb731496df4166bd26a0fe7979645f9262757ba/src/util/rel.rs#L768-L1020) | Check emitted import lists and `fixSize`. |
| [PowerPC relocation identifiers](https://github.com/llvm/llvm-project/blob/llvmorg-20.1.8/llvm/include/llvm/BinaryFormat/ELFRelocs/PowerPC.def#L84-L96) and [LLVM's PowerPC linker](https://github.com/llvm/llvm-project/blob/llvmorg-20.1.8/lld/ELF/Arch/PPC.cpp#L338-L386) | Cross-check encodings, field preservation and arithmetic. |
| [Independent REL inspector](https://github.com/encounter/decomp-toolkit/blob/3eb731496df4166bd26a0fe7979645f9262757ba/README.md#rel-info) | Run `dtk rel info -r modules/title.rel`. Compare sections and relocation targets against the build report. |

### File and allocation contract

- Parse fields from bytes with checked arithmetic. The v3 header is 0x4C bytes.
  Section, import and relocation records are each eight bytes. The section
  count counts entries. The import size counts bytes. Reject truncated records,
  overflow, overlapping ranges, duplicate IDs, invalid flags and unsupported
  versions before applying any write.
- Reserve section zero as an empty slot. Mask the executable bit from each
  section's file offset. Ignore empty slots.
  A nonempty section at offset zero denotes BSS. Permit at most one, require
  its size to match the header and reject executable BSS. Validate entry points
  and generated exports against executable, word-aligned, in-range addresses.
  Ignore any file-supplied runtime list pointers. Keep registry links in the host.
- Keep the original file layout in an aligned native allocation. Allocate BSS
  separately and zero it on every load. Require positive power-of-two alignments
  within the target allocator's limits. Round each request up to the larger of
  32 and its validated alignment. Skip the allocation for empty BSS. Check all
  totals against the catalog, MEM1 limits and the managed integer range before
  converting. Charge each rounded request once to `MemoryUsage`.
- Emit the import table before relocation lists, self before DOL. For this
  profile `fixSize` points to the first self or DOL relocation stream. Validate
  it and retain the complete image in the first release. With no imports,
  emit empty tables and set `fixSize` to the aligned end of the image.
  Expose the validated offset as `Info.FixSize`. It marks a possible
  post-link reclamation boundary. It gives neither an address nor the BSS size.

### Relocation rules

Decode each import stream completely before patching. Use a bounded second
pass over the validated records. A patch must stay inside its selected section
and must never change metadata used by the next record.

| Record | Required behavior |
| --- | --- |
| `R_DOLPHIN_SECTION` (202) | Select the section to patch and reset the byte cursor. |
| `R_DOLPHIN_NOP` (201) | Advance by the unsigned 16-bit delta without writing. Split distances over 65,535 bytes this way. |
| `R_DOLPHIN_END` (203) | Terminate the current list within its declared bounds. Require termination. |
| `R_PPC_ADDR32` | Add the delta, then write the full target address at the patch site. |
| `R_PPC_ADDR16_LO`, `HI`, `HA` | After the delta, write the low half, high half or carry-adjusted high half. Test targets ending in 0x7FFF, 0x8000 and 0xFFFF. |
| `R_PPC_REL24`, `REL14` | After the delta, encode target minus instruction address. Require four-byte alignment and signed 26-bit or 16-bit byte range respectively. Preserve opcode, condition and link bits. Reject absolute branches and incompatible instructions. |

Module ID 0 uses the absolute address from the final DOL link. Check that the
target is an allowed host import for that build. A self import uses the loaded
section base plus the section-relative addend. Check section indices, offsets,
write width, alignment, overflow and target kind. Use wider arithmetic for
intermediate results. Fail closed on unknown records or unreachable branches.
The packer must report the input object, symbol, section, offset and relocation
kind. Keep a test where truncating the displacement would jump to the wrong code.

## Managed boundary

The Roslyn generator runs at managed compilation time, including in an IDE
and with native builds disabled. The analyzer rejects direct calls and
method references to an export. The AOT compiler checks ownership again
across the closed program, including calls from other assemblies.

- Declare a public or internal top-level static class with a unique lowercase
  ASCII stem containing letters, digits, hyphens or underscores. Use unique
  method names. Reserve `Load`, `Info`, `Dispose` and the generated type name.
- Export synchronous non-generic public or internal static methods. Pass
  `bool`, `int`, `uint`, 32-bit enums, strings or references to sealed data
  classes. Returns also support `void`. Parameters are required and passed by
  value. Pointers, callbacks, tasks, iterators and by-reference parameters
  cannot cross the gate.
- The generator walks data fields with cycle detection. It permits ordinary
  scalar fields including 64-bit identifiers, one-dimensional arrays, nested
  data objects, supported structs and nullable values. The object stays on
  the resident managed heap. Only its reference crosses the ABI.

### Preserve one runtime

[AotCompiler](../tools/DolphinDotNet.Compiler/AotCompiler.cs) roots all
declared exports, even if a game never calls their owners. After ordinary
reachability analysis, the partitioner walks the compiled calls and
constructors from each export. A call through a generated gate stops the
walk. Only methods exclusive to one module in an assembly declaring modules
are eligible. Virtual methods, delegate targets, generic specializations,
type initializers, state machine entry points and host dependencies stay
resident. Residency propagates to callees. See `DEPENDENCIES.txt` for the
result, including retention reasons.

The DOL owns all metadata, string literals, static fields, initialization
guards, GC state, dispatch tables and exception handling. The normal shadow
stack protects live arguments, results and exceptions. Each generated
owner method enters the native registry, calls the checked address for its
module and ordinal, then leaves from a managed `finally`. Avoid retaining
screen resources through statics and callbacks. Resident callbacks remain
callable after unload and can keep data alive.

## Build and packaging

1. Select features across the whole program including operations used only by
   a module. Emit `source/generated_program.c`, shared `rel/program.h`,
   `rel/modules.json` and one translation unit per stem. Assign IDs in ordinal
   stem order starting at 1. Order exports by method name. These numbers
   belong to one build.
2. Compile each module for big-endian 32-bit PowerPC with explicit
   relocations, no LTO and no small-data assumptions. A module remains
   separate from the resident link. The packer rejects unsupported objects
   or relocation types.
3. Read the objects before linking the DOL. Retain all host imports through
   the final LTO link and reserve initialized catalog space. Resolve imported
   addresses against the final ELF, then fill the reserved bytes in place.
   Each catalog entry contains the name, ID, length, SHA-256 digest, allowed
   imports and export section offsets. Verify those bytes after DOL conversion.
   This pairs the file with the host and provides no isolation for foreign code.
4. Copy `modules/<stem>.rel` beside the DOL. The build, clean and publish
   steps use generated file lists. Keep the lists with the build outputs.
   Deploy just the DOL, matching module directory and game content.
5. The native `Game.dnd-report.txt` records section totals, alignments,
   file and allocation sizes, and the resident catalog size. Section-relative
   symbol maps are under `build/dnd-rel-<stem>.map.json`. The debugger's
   static DOL address map excludes relocated code. Resolving live REL
   breakpoints remains future work.

## Runtime transaction

| State | Behavior |
| --- | --- |
| Loading | Check the selected mount, reserve a slot and issue a new token. Validate the length and fixed header first. Read into a native allocation and check the digest before executable use. |
| Linking | Validate all tables, allocate and clear BSS, check every patch before writing, relocate, flush the data cache and invalidate the instruction cache. |
| Initializing | Run the generated `int _prolog(void)` once. Success is 1. Create the managed snapshot before returning the owner. Roll back allocations, streams and slots on failure. |
| Ready | Validate the application executor, token, state and export. Up to 16 different modules may be live. Separate modules can nest. Reject duplicate loading, same-module reentry and disposal during calls. |
| Unloading | Close the gate and call `void _epilog(void)` once. Free both allocations and invalidate the token. If the epilog unexpectedly exits nonlocally, leave the slot closed and the memory quarantined. |

The hooks are generated no-op routines in this profile. Managed initialization
and resource cleanup remain the responsibility of the screen and its caller.
The registry never recycles a token, even when the allocator reuses an address.

## AnimalTown pilot

The SDK implementation starts from [DolphinDotNet a1bb4a8](https://github.com/capz/DolphinDotNet/commit/a1bb4a879a812a249e009daab0083f1ded2dcf0f)
and [AnimalTown 9f8b60d](https://github.com/capz/AnimalTown/commit/9f8b60d0ef90b533ec57fea5486666f1c45577f1).
The Hypercube dependency pins GameCube 0.3.0. Update that dependency before
shipping. Use the same game commit, SDK, profile, cooked data and optimization
flags for each pair of measurements.

### What the prototype established

A scratch build wrapped `RunMenu` in a single typed export. The request
held `DevConfig`, `UserOptions` and the launch error. The result retained a
`StartupTown` reference and the action flags. The managed build succeeded
with a local SDK override. For this large game, the experiment also used
a separate compiler build with indexed lookups and batched virtual method
discovery. Those traversal changes are outside the SDK implementation.

The resulting PowerPC module object contained 54 methods, 65,304 bytes of
code, four bytes of data and zero BSS. The packer accepted 2,617 relocations
and identified 268 host imports. Of the methods on `TitleScreen`, 24 moved
and 33 remained resident, including interface dispatch and disposal. A
final game link, an identical resident control and a boot test are still
needed to measure the net memory benefit. The object's code size alone
cannot establish that benefit.

### Steps for the game

1. **Start with the menu.** Extract the current private `RunMenu` in
   [TitleScreen.cs](https://github.com/capz/AnimalTown/blob/9f8b60d0ef90b533ec57fea5486666f1c45577f1/game/AnimalTown.GameCube/TitleScreen.cs#L109-L138)
   into an accessible entry behind `Title.Run`. Keep the retry loop in the
   DOL. Pass configuration, options and any previous launch error in a resident
   `TitleRequest`. Validate the actual data types against the managed boundary.
   Use resident adapters for complex service references.
2. **Return a decision.** Replace the boolean, out parameters and later reads
   of `TitleScreen.LinkRequested` and `RestoreRequested` with a resident
   `TitleResult`. Give it `Action`, `SelectedTown` and `SaveConfig`. Actions
   are `StartTown`, `LinkTown`, `Restore`, `Update` and `Exit`. Preserve the
   selected town's full identity, including its 64-bit identifiers. The managed
   reference crosses the gate as one rooted object. Test two identifiers that
   differ only in the upper 32 bits.
3. **Release before acting.** In [Program.cs](https://github.com/capz/AnimalTown/blob/9f8b60d0ef90b533ec57fea5486666f1c45577f1/game/AnimalTown.GameCube/Program.cs#L35-L66),
   dispatch the action after the scoped owner closes. Preserve card checks,
   save timing and the existing online build conditions. Finish the updater
   presentation inside the menu, release UI resources and unload the REL before
   staging the updater DOL. If staging fails, reload the menu with the error.
   If the REL itself fails to load, use resident diagnostics and a resident
   retry or exit path that never calls the missing menu.
   Check that stale flags, callbacks and texture leases never survive a visit.
4. **Package both profiles.** Bind the validated mount from `ContentBootstrap`.
   [build-game.ps1](https://github.com/capz/AnimalTown/blob/9f8b60d0ef90b533ec57fea5486666f1c45577f1/tools/build-game.ps1)
   calls `--bundle` separately for disc and Depot. Adapt the exact source and
   Makefile checks in `patch-native.ps1` deliberately. Audit patched methods
   that moved out of `generated_program.c`. Place the disc REL at
   `modules/title.rel` in the FST. Update [DepotPackage.cs](https://github.com/capz/AnimalTown/blob/9f8b60d0ef90b533ec57fea5486666f1c45577f1/tools/AnimalTown.Tools/DepotPackage.cs)
   to take `Games/AnimalTown/modules/title.rel` from the Depot bundle. Include
   the path in installation validation, hashes and updater delivery. Prove a
   standalone app without a disc cannot borrow a different profile's REL.
5. **Leave onboarding for later.** Its phase loop calls `Program.RunSession`
   during a town preview. That leaves a return address in the calling code.
   Move the loop and draft state into resident code before attempting to
   unload onboarding during a preview.

### What to measure

The earlier experiment on AnimalTown `48a0adc` moved the low arena boundary
by 214.1 KiB when the title entry was removed and by 531 KiB when a wider
set of calls was removed. It also saved 99.9 KiB by optimizing 96 functions
for size with the features present. These are historical static link deltas
from scratch builds using an adjusted compiler lookup. They overlap and do
not predict the net benefit of a working REL on current main.

Compare the ordinary game, a size-optimized resident control and the REL build.
Measure before loading, at peak load, during the menu, immediately after
unload, at town construction and on returning to title. Record the following
for each profile and keep the build report, linker map and runtime trace.

| Question | Evidence |
| --- | --- |
| What left the executable? | Loaded DOL sections and BSS, new resident loader and catalog bytes, retained helpers and REL `Info`. Compare the same feature set. |
| What can gameplay allocate? | Free native MEM1, largest successful aligned native allocation and a controlled allocation reusing released memory. Record temporary loader scratch separately. |
| Did the managed heap benefit? | Managed live spans after collection, largest eligible block, save reserve and collections. AnimalTown now reserves 6 MiB through startup `calloc`. Avoid counting that a second time in DOL BSS. See the [memory survey](https://github.com/capz/AnimalTown/blob/9f8b60d0ef90b533ec57fea5486666f1c45577f1/docs/performance/2026-12-18-memory-pressure/README.md). |
| What does the player wait for? | Cold and repeat read, validation, relocation, initialization, unload and time to first frame. Report median and worst values by storage device. |

Keep a resident fallback build until the pilot improves a named gameplay
allocation or budget compared with the best resident control. Agree on a
transition-time budget before the pilot. If the title already exhausts MEM1
during loading or the net gain disappears, keep it resident and use the
ownership report to choose the next candidate.

## Validation still needed before the game rollout

- On physical GameCube hardware, exercise repeated address reuse with
  distinct code, cache synchronization, low-memory failures, disc and SD
  reads. Record timings and native free memory before and after each load.
- Compare both AnimalTown profiles to the same game with resident code.
  Include existing and new towns, card errors, save and quit, repeated
  title visits, options, linking, restore, updater success and retry, and
  missing or swapped files.
- Verify that resources and outstanding callbacks have retired before
  allocating for the next screen. Measure the game's peak allocation and
  largest free block independently of the SDK's per-module accounting.
