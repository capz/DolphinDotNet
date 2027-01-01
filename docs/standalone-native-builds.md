# Standalone AOT build bundles

Run from the DolphinDotNet repository checkout:

```sh
dotnet run --project tools/DolphinDotNet.Compiler -- --bundle bin/Release/net8.0/MyGame.dll out/MyGame
cd out/MyGame
make
```

The **default is GameCube**; `--platform gamecube` produces exactly the same Makefile and output. The other accepted values are `--platform wii` and `--platform wiiu`.

The bundle contains generated managed C, copied native runtime sources and headers,
`scripts/dol_sections.py`, a devkitPPC Makefile, and `DEPENDENCIES.txt`.

**GameCube bundles also contain the verified EXI and VIDEO source corrections and build
scripts**. The first `make` clones the pinned libogc2 upstream source
(requires `git` and network access), verifies both corrections,
and builds a local `build/exi-overlay/libogc.a` used *before* the SDK library.
This fixes the EXI polling register and a 576p blanking overflow that can hang
resolution/scan changes in `VIDEO_WaitVSync`. The archive replaces both `exi.o`
and `video.o`; the installed toolchain is unchanged. The historical script and
archive names are retained for compatibility. Subsequent builds reuse the overlay
and rebuild it when either correction changes.

This applies to every generated GameCube app, including raw `VIDEO_*` use, and
the repository Makefile. The NuGet SDK includes the corrected sources and verifier.
Existing apps must update the SDK and rebuild their native DOL to receive the fix;
already-built executables and older packages are not changed.

At 576p, the original black timing placed 1218 half-lines in a 10-bit pre-blanking
field, truncating it to 194. Sharing the blank interval between the pre/post fields
keeps both within range and preserves field length. See the native regression in
`tests/display_switch_gamecube.c`: it holds output black before the first frame,
then exercises 480p/576p and 576i/576p changes. Build and run it with:

```sh
bash scripts/build_exi_overlay.sh
bash tests/build_display_switch.sh out/display-switch
python3 scripts/dolphin_smoke.py out/display-switch/display-switch.dol \
  --elf out/display-switch/display-switch.elf --gdb-port 2169 --seconds 60 --component-cable \
  --expect-word dnd_video_test_result=1 --expect-word dnd_video_test_phase=7 \
  --expect-word dnd_video_test_frames=16 --memory-after-symbol dnd_video_test_complete \
  --logs out/display-switch/dolphin
```

The host CI also compiles the actual vendored vertical-register function and
checks blank/unblank timing and register bounds for standard and cropped modes.
Emulator acceptance does not establish physical console/cable/display behavior.

## Platform contract

| Platform | Toolchain | Rules | Native output | Status |
|---|---|---|---|---|
| GameCube (default) | devkitPPC + libogc2 GameCube | `libogc2/gamecube_rules` | `.dol` | Uses repository-verified GameCube runtime |
| Wii | devkitPPC + libogc2 Wii | `libogc2/wii_rules` | `.dol` | Experimental: shared native code requires hardware-specific auditing |
| Wii U | devkitPPC + wut | `wut/share/wut_rules` | `.rpx` | Experimental: only minimal managed runtime; native feature adapters are not implemented |

The Wii U output never includes GameCube-specific native files. Wii U requests needing networking, storage, ARAM, graphics, or controller backends fail at generation rather than silently linking GameCube code. Wii builds use Wii headers and library directories but do not yet guarantee Wii-native compatibility for all shared backends.

Do **not** assume a bundle compiling implies hardware compatibility. Test against Dolphin (GameCube/Wii) and physical hardware. Wii U requires its own wut-native platform/graphics/input/network/storage implementations before general feature support can be claimed.

## GameCube feature selection

Keep one GameCube reference. The compiler traces managed methods from the entry
point, collects the native operations they call, then adds the native dependencies
of those operations. Two methods in the same namespace can have very different
costs. The selection applies to the whole game, including referenced libraries
and reachable error paths. A branch controlled by runtime data can keep both paths.

| Reachable operation | Included | Can stay out |
|---|---|---|
| Parse an IP address | Managed address helpers | Networking and TLS |
| Use a UDP socket | Adapter and socket backend | TLS |
| Use an HTTP client that can negotiate HTTPS | Networking, TLS and timing | File storage unless used separately |
| Read a synchronous in-memory stream | Managed stream methods | Filesystem and async service startup |
| Save through a game-scoped memory card | Card operations and shared mount state | Whole-card manager, FAT and disc libraries |
| Load a prebuilt model from bytes | Model package and animation code | Filesystems, live importers, ARAM |
| Load a prebuilt model from a path | Model package and file access | Live importers and ARAM |
| Play generated PCM | Audio playback | File readers and compressed audio decoders |

All GameCube builds retain the platform entry point, exception screen, controller
and graphics support, plus the verified EXI and VIDEO corrections. By default,
debug symbols also enable telemetry and its network backend. Pass
[`--no-telemetry`](nuget-sdk.md#gamecube-builds-without-telemetry) to keep
symbols while excluding instrumentation. Debugging alone does not request
automatic adapter setup. Release builds use link-time optimization by default.
The linker can discard code within a selected module.

Read `DEPENDENCIES.txt` for the selected features, the first reason for each
one, the runtime sources and the library list. After `make`, `Game.dnd-report.txt`
adds the padded DOL file size, loaded text and data, BSS, managed heap and the
largest sized ELF symbols. Static MEM1 counts overlaps once and excludes the DOL
header. The standard managed heap is already in BSS. Custom entry points that
allocate this heap dynamically should set `DND_HEAP_STORAGE=dynamic` in Make
to include it once in the combined figure. This setting only affects the report.
Framebuffers, worker stacks and allocator overhead still need additional memory.

Generated applications with automatic task scheduling share a GC-first polling
helper. Large frames can hold temporary references in a contiguous array while
retaining indirect roots for addressable storage. Rebuild generated C and native
extensions with matching SDK headers and runtime sources whenever the
`DndGcFrame` layout changes.

### Native extensions

The compiler cannot inspect calls made inside your own C code. Add the required
features to the managed selection when generating the bundle, then place your
additional C sources and local headers in `source/` before running Make.

```sh
dotnet run --project tools/DolphinDotNet.Compiler -- --bundle MyGame.dll out/MyGame --native-features aram,audio-files
```

Use distinct filenames that do not overlap SDK modules. New projects can also
[declare their native files in MSBuild](nuget-sdk.md#selecting-native-features).
The available feature names are grouped below. Dependencies are added automatically.

| Group | Feature names |
|---|---|
| Platform | `core`, `console`, `diagnostics`, `graphics`, `input`, `raw-gx`, `hardware`, `timing`, `firmware`, `aram` |
| Audio | `audio`, `audio-codecs`, `audio-files`, `platform-audio`, `aram-audio` |
| Models | `transform`, `models`, `model-files`, `model-draw`, `model-residency`, `model-import` |
| Devices and executables | `card`, `card-manager`, `storage`, `dol`, `dol-files`, `launch` |
| Network and utilities | `network`, `tls`, `entropy`, `asset-reports` |

For extensions that depend on the old source layout, `--native-features full`
restores the full native source set and legacy library defaults. Specify extra
requirements such as `full,tls,entropy` if native code alone uses those facilities.
Use `--debug-symbols` for debug instrumentation. Unknown feature names fail the build.
Feature selection is specific to GameCube. Wii and Wii U retain their existing
experimental build paths.

### Adding a native binding to the SDK

Check the operation's mapping in `NativeStorageBindings.Feature`. Declare any
new C sources and dependencies in `GameCubeFeatures`. A native call between
modules needs either a dependency or a guard that disables the call when its
target is absent. The generated Makefile defines `DND_SELECTIVE_RUNTIME` and
`DND_FEATURE_*` for selected modules. Keep defaults for standalone host builds
in `include/dnd_runtime_features.h`. The existing `DND_GAMECUBE_STORAGE` flag
identifies the platform backend even in games that never access storage.
Exercise both inclusion and omission in `tests/native_features.py`, then link
with `DND_LTO=0` to catch references that optimization might hide.

## API compatibility hierarchy

Managed feature/API availability is cumulative:

| Target | Allowed managed API families |
|---|---|
| GameCube | GameCube |
| Wii | GameCube + Wii |
| Wii U | GameCube + Wii + Wii U |

This is an **API surface compatibility rule**, not permission to reuse incompatible native binaries. The Wii U's PowerPC CPU does not make Wii/libogc2 object files, video/graphics initialization, OS services, or networking automatically compatible with wut/RPX. Every shared managed API must map to a native backend implemented for the target console. The bundle records these intended managed API families in its manifest, and platform-exclusive reachable API namespaces are now rejected for lower platform targets; native adapters for Wii and Wii U still need to be implemented before treating those targets as fully supported.


The current namespace enforcement reserves `Dolphin.Wii.*` and `DolphinDotNet.Wii.*` for Wii-and-newer APIs, and `Dolphin.WiiU.*` and `DolphinDotNet.WiiU.*` for Wii U-only APIs. Other existing shared `Dolphin.*` APIs are considered part of the GameCube-compatible managed surface. This is intentionally checked against **reachable compiled method declarations**, not source `using` statements.
