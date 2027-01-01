# GameCube REL implementation handoff

**Status** · Proposed work for DolphinDotNet. No loader ships with this plan.
Read the [selected C# API and size definitions](gamecube-rel-modules.md) first.

**Goal** · Load the same GameCube REL at two different MEM1 addresses,
invoke it through a typed C# owner, unload it and reuse the memory. Demonstrate
this first with a tiny sample, then with AnimalTown's title menu.

**Start here** · Build a host fixture that describes one module with executable
code, initialized data and BSS. Prove the loader can validate it and compute
`Info` without executing PowerPC code. Use the [worked example](gamecube-rel-modules.md#worked-example)
as a test oracle. Do this before moving any AnimalTown code.

## Delivery sequence

Each row is a separately reviewable change. Keep incomplete capabilities out
of published SDK examples until the end-to-end sample passes.

| Step | Work | Evidence required to move on |
| --- | --- | --- |
| 1. File reader and sizes | Write a bounded, portable C reader, test data builder and allocation calculator. | Valid and malformed fixtures, exact `Info` values and no out-of-bounds reads under host sanitizers. |
| 2. Native linker | Implement relocations, BSS, cache synchronization and a private owner registry. Use a hand-authored homebrew PowerPC fixture. | At two addresses the same file calls a host function, reads its own data, writes BSS and returns the expected value. Reload resets BSS. |
| 3. C# surface | Package attributes, generator, diagnostics and the resident owner. This can start alongside step 1. | IDE completion and ordinary C# builds expose exactly the selected methods and `Info`. Invalid declarations fail at their source location. |
| 4. Compiler and packer | Split the closed program, retain host imports, convert relocations and bind each REL to the final executable. | One game builds with and without modules. Independent inspection agrees with the writer. Link maps prove the chosen bodies left the DOL. |
| 5. Runtime and distribution | Connect the managed gates, content mount and cleanup paths. Deliver the SDK files, reports, sample and tests. | A clean NuGet consumer boots on Dolphin, exercises failures and passes the repeated load test. Record physical GameCube results separately. |
| 6. AnimalTown pilot | Move the title menu under a build option and measure both deployment profiles. | Show usable memory recovered, load latency, successful returns to title and no save, restore or updater regressions. |

## Compatibility and provenance

Write original reader, writer and loader code from public format information,
the PowerPC ABI and independent tests. Use homebrew inputs that can be shared.
Keep a provenance note for each reference, tool version and fixture, including
its license and how to reproduce it. Exclude Nintendo SDK code, headers,
libraries, leaked documentation and extracted game binaries. Verify behavior
with independent tools. Do not copy their implementation into the SDK.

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

### Generate the API before C# compilation

- Add the attributes, content binding, `ModuleInfo` and internal runtime
  bridge under `src/DolphinDotNet.Core/Dolphin/Modules/`. Follow the token and
  disposal conventions of [PreparedDol](../src/DolphinDotNet.Core/Dolphin/IO/DolLauncher.cs).
  A module links into the live game. Never use the DOL shutdown trampoline.
- Deliver a Roslyn incremental generator and analyzer via the SDK for both
  project and packaged use. Register the analyzer before `CoreCompile` in
  [Sdk.targets](../sdk/DolphinDotNet.Sdk/Sdk/Sdk.targets), including IDE
  builds and `DndBuildNative=false`. Generate source once per compilation.
  Do not depend on the post-build `BuildDol` target for managed declarations.
- Reserve a normalized lowercase ASCII stem using letters, digits, hyphens
  and underscores. Reject traversal, separators, empty names, duplicate stems,
  generated type collisions, overloads and export names that collide with the
  owner name, `Load`, `Info` or `Dispose`. Allow public or internal declarations
  whose signatures are accessible from the generated owner. Keep its APIs
  within those accessibility limits. Reject direct calls to export implementations
  even from the declaring class. Extract a private helper for shared logic.
  Example diagnostic — `Title.Run belongs to title.rel. Load TitleModule and call title.Run(request).`
- Initially allow `void` returns, `bool`, `int`, `uint`, 32-bit enums and
  references to resident strings and sealed data classes at the call boundary.
  Resident fields keep their supported managed layout, including 64-bit values,
  arrays and nullable fields. Walk their types with cycle detection and reject
  any reachable module behavior or callback that could outlive the owner.
  Reject generics on exports, by-reference values, pointers, delegates, tasks,
  iterators and escaping module-owned values. Use ordinary managed references
  inside this one runtime. Do not serialize configuration objects on each call.
  Keep a primitive-only sample until reference tracing is verified.

### Preserve one runtime

At [AotCompiler](../tools/DolphinDotNet.Compiler/AotCompiler.cs), discover module
entry points from compiled metadata even when no ordinary call reaches them.
Associate each generated owner method with a full assembly, type, method and
signature identity. Lower its invocation to a checked resident call gate. A
gate validates ownership and dispatches to a linked export. Only the loader
knows the address. Reject direct calls or method references that bypass a gate,
including from another managed assembly.

Extend [DependencyGraph](../tools/DolphinDotNet.Compiler/DependencyGraph.cs)
with edges and reasons. Trace from Main and from each module independently,
stopping at gates. Include virtual and interface dispatch, generic sharing,
type initializers, exception handlers, delegate targets and runtime callbacks.
Assign an eligible body to a REL only if exactly one module reaches it and
the host cannot reach it outside a gate. Keep shared or uncertain bodies
resident and report why. Reject any unresolved unsafe boundary.

[ValueCBackend](../tools/DolphinDotNet.Compiler/ValueCBackend.cs) currently
emits a single program. Split method emission from resident metadata emission.
Keep one heap pointer, literal pool, GC root set, static storage, initializer
guards, exception machinery, type descriptors and dispatch tables in the DOL.
Give RELs a generated, narrow import header. Keep address-taken methods and
their transitive dependencies resident initially. A resident table must never
contain a released function pointer. Report the cost if this pins a menu draw
method. A later optimization can route proven synchronous callbacks through
checked gates.

Protect arguments, results and exceptions using the existing shadow stack
and [runtime frames](../include/dnd_managed.h). Restore the active-call count
and roots on both normal return and the runtime's nonlocal exception path.
Exercise a collection inside an export and immediately after release. Forbid
work that can resume in a module after its owner exits, including escaping
continuations, event handlers, native callbacks and background jobs. Allow
resident services only when their lifetime is independent of the REL.

## Build and packaging

1. Run [GameCubeFeatures](../tools/DolphinDotNet.Compiler/GameCubeFeatures.cs)
   on the union of reachable operations before partitioning. Select loader
   and storage support only for module games. A feature used exclusively in
   a REL must survive pruning. Preserve ordinary builds without loader cost.
2. In [GameCubeBundle](../tools/DolphinDotNet.Compiler/GameCubeBundle.cs),
   emit the resident program, a distinct source and object list per module and
   the import declarations. Keep module sources out of the resident wildcard.
   Compile REL objects for the same 32-bit big-endian PowerPC ABI with explicit
   relocations, no cross-boundary LTO and no module small-data assumptions.
   Inspect actual object files for compiler helpers, jump tables, SDA and GOT
   references. Resolve or reject every unsupported form before packaging.
3. Link the host with all required imports retained and a fixed-size, initialized
   catalog section. Preserve symbols needed only by modules through Release LTO.
   Resolve module-to-host references against this final ELF. Convert partially
   linked PowerPC objects into RELs. Use deterministic nonzero module IDs and
   stable export ordering by full signature within the build.
4. Record each name, ID, ABI revision, profile, length, digest, allowed imports
   and export section offsets in the reserved host catalog. Reuse the existing
   [SHA-256 implementation](../include/dnd_verified_copy.h) for integrity.
   Fill the reserved bytes in place before DOL conversion.
   Verify the ELF addresses have not moved and the DOL contains the final catalog.
   This avoids a circular link. The catalog pairs a game with its payload.
   It does not sandbox foreign code.
5. Produce `modules/<stem>.rel` beside the DOL under the content root. Include
   compiler inputs and profile in incremental build keys. Remove stale outputs
   through the generated file list. Update [the build driver](../tools/DolphinDotNet.Build/Program.cs),
   native and Docker backends, SDK packaging, clean targets and publish paths.
   Keep the same outputs for direct `--bundle` plus Make and normal SDK builds.
6. Extend `DEPENDENCIES.txt` with ownership and retention reasons. Extend
   `Game.dnd-report.txt` with per-REL section totals, BSS, file bytes, estimated
   aligned allocations, resident overhead and any shared symbols. Preserve
   host-only symbol maps by module and section. Use actual load bases when
   resolving debug addresses. Retire those mappings on unload.

## Runtime transaction

| State | Action and failure rule |
| --- | --- |
| Loading | Reserve a registry slot with a fresh generation. Validate the mount, expected length and fixed header first. Read directly into native memory with bounded scratch. Verify exact bytes against the resident catalog before executable use. |
| Linking | Validate all tables, allocate and clear BSS, apply relocations, flush written data, invalidate the instruction cache for executable ranges and complete the required PowerPC synchronization. |
| Initializing | Prepare the resident owner and snapshot before entering the generated prolog. Run it once behind closed gates. Publish the owner only on success. A failure at any stage releases partial allocations, streams and slots in reverse order. |
| Ready | Check application executor, module ID, generation and state on every call. Count active calls. Reject duplicate loads and reentrant disposal. |
| Unloading | When idle, close gates, run the generated no-throw epilog once, remove export targets and debug mappings, invalidate the generation and free both allocations. Invalidate stale tokens even if an address is reused. |

Keep prolog and epilog separate from relocation and unlinking. For this profile
generate a small synchronous initialization routine with a success result,
a no-throw cleanup routine and a resident failure path for unresolved calls.
Never publish unresolved imports. Define and test the precise generated C
signatures before freezing the module ABI. Managed screen disposal remains
the game's responsibility. No background drain or finalizer may silently
release executing code.

Log the module, load stage and actionable cause on failure. Preserve the
original exception on unwind. If cleanup cannot establish that execution has
stopped, close the gates and quarantine the allocation for diagnosis. Freeing
live instructions is unsafe.

## AnimalTown pilot

Baseline this work against [DolphinDotNet 1d1ff97](https://github.com/capz/DolphinDotNet/commit/1d1ff97673ed4338f51817b82cd9bf57e4b22fb5)
and [AnimalTown 9f8b60d](https://github.com/capz/AnimalTown/commit/9f8b60d0ef90b533ec57fea5486666f1c45577f1).
Recheck both branches when implementation starts. Use the same game commit,
SDK, profile, cooked data and optimization flags for each pair of measurements.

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

## Acceptance checklist

- [ ] **Reader and packer.** Hand-built and independently inspected RELs agree on sizes, executable flags, BSS and imports. Cover zero BSS, different alignments, long deltas, all supported relocations, signed limits and invalid halfword or branch sites. Reject truncated files, overlapping tables, missing terminators, arithmetic overflow and unexpected imports without executable side effects.
- [ ] **Per-module accounting.** Load two modules with different section layouts. Compare every `Info` field with the build report, independent file inspection and recorded native allocation requests. Dispose one, reuse its memory, then read both snapshots. Neither snapshot may change or require a native lookup.
- [ ] **Compiler.** Test typed method completion, direct-call rejection, duplicate names, shared helpers, generic specialization, virtual dispatch, escaping callbacks, module-only native dependencies and Release LTO. Verify an unmodified game builds with no module catalog, files or loader functions. Show the generated source and link map for a tiny game.
- [ ] **Lifetime.** Force a failed read, wrong profile, wrong digest, allocation failure, failed initialization and thrown export. Test duplicate loads, two distinct live modules, calls after disposal, reentrant disposal, double disposal, mount replacement and a retained `Info` snapshot. Normal failures restore the original counters. A stale owner never reaches a new instance.
- [ ] **Console.** At two controlled load addresses check self references, DOL calls, zeroed BSS, callback safety and cache coherence. Replace the code at one address with a fixture returning a different value. Run at least 100 load/call/unload cycles with GC stress and no upward drift after warm-up. Record Dolphin and physical hardware results independently.
- [ ] **Packaging.** Build a clean external NuGet consumer, exercise direct bundle and SDK builds, validate ELF/DOL agreement, remove a module and rebuild without stale payloads. Archive inspection output, logs, peak memory and transition times. Check real hardware before claiming hardware compatibility.
- [ ] **Game.** Test existing and new towns, card errors, save and quit, repeated title visits, options, linking, restore, updater success and retry, missing and swapped files. Capture in-game evidence on both disc and standalone profiles. Verify that title resources have retired before the updater or town allocates.

Add tests beside [compiler integration tests](../tools/DolphinDotNet.Compiler.Tests/Program.cs),
[portable native tests](../tests/Makefile) and the [SDK consumer](../tests/sdk_consumer.py).
Extend [DOL validation](../scripts/dol_sections.py) and [ELF checks](../scripts/verify_dol_elf.py)
only where the new catalog affects them. Keep host checks, target builds,
emulator runs and physical hardware evidence distinct in every handoff. The
current [CI workflow](../.github/workflows/build.yml) pauses several jobs.
A green Windows launch check alone cannot establish PowerPC behavior.
