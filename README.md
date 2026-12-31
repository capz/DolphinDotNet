# DolphinDotNet

**Write GameCube homebrew in C# and build a native executable with `dotnet build`.**
DolphinDotNet is an experimental SDK, ahead-of-time compiler and runtime.
It translates the reachable code in a .NET assembly to C, then uses devkitPPC
and libogc2 to produce a GameCube DOL. The console runs the compiled program
with a managed runtime and garbage collector. No desktop CLR is required.

<img width="384" height="256" alt="DolphinDotNet" src="https://github.com/user-attachments/assets/5de1effc-b9f5-4567-a900-226ce102fd04" />

[Quick start](#quick-start) · [Capabilities](#capabilities) · [Debugging](#debugging) · [Compatibility](#compatibility) · [Building from source](#building-from-source)

## Quick start

Install the **.NET 8 SDK** or **.NET 11 SDK**, [Dolphin](https://dolphin-emu.org/)
and one native build backend.

- **Docker** works on Windows, Linux and macOS with Linux containers. Start
  Docker before building. The first build pulls the pinned toolchain image.
  Allow the container to fetch native dependencies from GitHub.
- **Native** builds on Linux and macOS use devkitPPC, libogc2, Make, Bash,
  Git and Python 3. Set `DEVKITPRO` and `DEVKITPPC` and use a project path
  without spaces. See [backend setup](docs/ide-workflow.md).

### Create a game

Start in an empty working directory. The [NuGet templates](https://www.nuget.org/packages/DolphinDotNet.Templates)
pin matching SDK and GameCube library versions. This example uses a published preview.

```sh
dotnet new install DolphinDotNet.Templates::0.1.0-preview.446.1
dotnet new gamecube-game -n MyGame
cd MyGame
```

**For preview 446.1, replace `Program.cs` before building.** The template's
top-level statements generate an implicit argument that the native entry point
doesn't supply. If you see `'a0' undeclared` in `generated_program.c`, use a
parameterless `Main()` as shown here.

```csharp
using Dolphin.Graphics;
using Dolphin.Input;

internal static class Program
{
    private static void Main()
    {
        var device = GraphicsDevice.Default;
        while (true)
        {
            Controller.Update();
            device.BeginFrame(new Color32(12, 18, 31));
            device.EndFrame();
        }
    }
}
```

Build and launch the game from the `MyGame` directory.

```sh
dotnet build -c Release
dotnet run -c Release --no-build
```

Look for `MyGame.dol` and its symbol-bearing `MyGame.elf` in
`bin/Release/net8.0/`. The last command launches the DOL in Dolphin.
If Dolphin isn't detected, set `DOLPHIN_PATH` to the emulator executable.

The example clears the screen to dark blue. Change the `Color32` values
and run `dotnet run -c Release` to rebuild and play. Poll input once per
frame and put drawing commands between `BeginFrame` and `EndFrame`.

Use `gamecube` for the same minimal game loop or `gamecube-lib` for a shared C# library.
The [NuGet SDK guide](docs/nuget-sdk.md) covers project references, local feeds and targeting `net11.0`.

### Run a playable sample

The [samples](https://github.com/capz/DolphinDotNet.Samples) live in a separate
repository and pin their own SDK version. Run the following commands outside `MyGame`.

```sh
git clone https://github.com/capz/DolphinDotNet.Samples.git
cd DolphinDotNet.Samples
dotnet run --project Pong -c Release
```

Configure two controllers in Dolphin for Pong. The sample uses an isolated
`obj/dolphin-user/` directory. Try [Snake](https://github.com/capz/DolphinDotNet.Samples/tree/main/Snake)
for memory-card saves, [ShaderDemo](https://github.com/capz/DolphinDotNet.Samples/tree/main/ShaderDemo)
for GX effects or [AsyncNetworking](https://github.com/capz/DolphinDotNet.Samples/tree/main/AsyncNetworking)
for network I/O.

## Capabilities

| Area | What you can do |
| --- | --- |
| C# runtime | Use classes, structs, interfaces, generics, delegates, arrays, boxing and typed exceptions. The [nonmoving collector](docs/managed-runtime-architecture.md) uses compiler-generated roots. See [strings](docs/string-runtime.md), [collections](docs/collections-arrays.md) and [numerics](docs/numerics.md). |
| Asynchronous work | Use [async/await, tasks and cancellation](docs/async-runtime.md) with automatic background progress, [monotonic clocks and timers](docs/timing.md). Managed execution is serialized between application and background executors. |
| Graphics | Draw sprites, text, indexed meshes and animated models through [managed graphics or raw GX](docs/graphics.md). Configure [TEV materials](docs/tev-materials.md), [sampling](docs/graphics-quality.md), [display modes](docs/display-configuration.md) and [full-resolution antialiasing](docs/full-resolution-aa.md). |
| Input and system resources | Poll [controllers](docs/controller-input.md), decode [keyboard reports](docs/keyboard-input.md) into ordered key events, and draw with the [IPL font](docs/platform-font.md) via `Font.FromSystem()`. [Firmware resources](docs/system-firmware-resources.md) come from the console or a user-supplied dump. |
| Models and textures | Convert assets to [model packages](docs/model-assets-runtime.md) on the desktop or [load supported FBX, OBJ/MTL and GLB files on the console](docs/model-source-import.md). Use [CMPR compression and GX texture preloading](docs/model-cmpr.md) or [stream individual mip levels](docs/streamable-textures.md). |
| Audio | Play overlapping sounds and looping music, load [WAV, ADX and Echo sound banks](docs/audio.md), or use supported [GameCube audio formats](docs/gamecube-audio-formats.md). |
| Memory | Store cold binary data in [ARAM](docs/aram-runtime.md), move [eligible model packages](docs/model-aram-residency.md) out of main memory and inspect [runtime performance counters](docs/debug-overlay.md). |
| Networking | Use [IPv4 TCP/UDP, DNS, HTTP/1.1 and bounded JSON parsing](docs/network-runtime.md). Selected `System.Net.Http.HttpClient` overloads support streaming and [HTTPS over TLS 1.2](docs/https.md). |
| Storage and saves | Discover and mount [disc, SD and optical drive emulator storage](docs/storage-runtime.md), manage [memory cards](docs/memory-card-manager.md) and update [named save records](docs/card-record-store.md) independently. |
| Launch and packaging | Locate [content relative to the launched executable](docs/launch-context.md), [launch another DOL](docs/dol-launching.md) with arguments, or use the [GameCube apploader](docs/gamecube-apploader.md) when packing a disc. |

**Before using HTTPS**, start the [network runtime](docs/network-runtime.md)
and initialize `Dolphin.Network.TlsConfiguration` with
trusted CA certificates, fresh entropy and a trusted time or supported clock
interval. The console has no implicit CA store. See the [HTTPS setup example](docs/https.md)
and [platform entropy requirements](docs/platform-entropy.md).

**Before choosing an asset format**, check the [on-device format matrix](docs/live-model-formats.md).
Importers support specific format variants, animation features and file sizes.
Desktop conversion and on-device loading have different limits.

For memory-card artwork, use the [save image tool](tools/DolphinDotNet.SaveImage/README.md).
When launching another program, budget for the entire DOL in contiguous
native memory while the calling application is still running.

## Debugging

For ordinary play, use **Release** or the **Dolphin Play** profile.
The [Rider plugin](docs/rider-debugging.md) also supports **Run in emulator**,
**Debug on emulator** and **Debug on target** in the sample solutions.

For manual C# debugging, build **Debug** and launch **Dolphin Debug** without
the CLR debugger. Attach to Dolphin's GDB stub at `127.0.0.1:2166`. Use the ELF,
portable PDB and debug maps from the same build. A Debug launch that appears
paused may be waiting for the debugger.

- [Visual Studio](docs/visual-studio-debugging.md) uses **Debug → Attach to DolphinDotNet…**.
- [Rider](docs/rider-debugging.md) uses **Run → Attach to Nintendo GameCube…**.
  Disable **Use ReSharper Build** so the SDK's MSBuild targets run.
- For hardware, the [resident launcher](https://github.com/capz/DolphinDotNet.Debuggers/tree/main/tools/DolphinDotNet.Launcher)
  receives an ELF over the Broadband Adapter or USB Gecko. It can accept
  another upload after a normal application exit. See [hardware debug automation](docs/hardware-debug-automation.md)
  for scripted checks on a running Debug build.

The IDE extensions, adapter and hardware launcher are maintained in
[DolphinDotNet.Debuggers](https://github.com/capz/DolphinDotNet.Debuggers).
See [debugger components](docs/debugger-components.md) for the repository
boundary. CLR attachment and Hot Reload are unsupported.

## Compatibility

GameCube is the primary target. Wii bundles are experimental. Wii U has a
minimal runtime with no platform adapters for graphics, input, storage or
networking. See [platform targets and native dependencies](docs/standalone-native-builds.md).

The compiler analyzes reachable methods and metadata ahead of time. A project
can compile against .NET reference assemblies and still use an overload that
the console runtime cannot execute. Check the [API compatibility index](docs/dotnet-standard-status.md)
and the relevant feature guide. Full reflection, dynamic assembly loading,
arbitrary managed threads, `ValueTask` and `System.Text.Json` are outside the
supported subset.

Host tests, Dolphin runs and physical hardware checks cover different behavior.
See the [manual testing checklist](docs/manual-testing-todo.md) for outstanding
device and IDE checks.

## Building from source

Open [DolphinDotNet.sln](DolphinDotNet.sln) in Rider or Visual Studio to work
on the compiler, runtime libraries, SDK, tools and tests. From this repository's
root, build the managed solution and run the keyboard input tests.

```sh
dotnet build DolphinDotNet.sln -c Debug
dotnet run --project tests/KeyboardInputTests -c Release
```

The solution build alone does not produce a console executable. The main
[CI workflow](.github/workflows/build.yml) currently runs Windows build-driver
and launch checks while the broader framework jobs are paused.

### Inspect the generated C

For a standalone build, clone the samples repository **beside** this checkout.
Run these commands from the DolphinDotNet root with the native toolchain configured.

```sh
dotnet build ../DolphinDotNet.Samples/HelloGameCube -c Release -p:DndBuildNative=false
dotnet run --project tools/DolphinDotNet.Compiler -- \
  --bundle ../DolphinDotNet.Samples/HelloGameCube/bin/Release/net8.0/HelloGameCube.dll \
  out/HelloGameCube --platform gamecube
make -C out/HelloGameCube
```

The compiler reads the assembly and its adjacent dependencies, analyzes CIL
and emits C, native sources, headers, a dependency report and a Makefile.
Make produces `out/HelloGameCube/Game.dol`. To inspect just the generated C,
skip the native toolchain and use the compiler's `--aot` mode.

GameCube builds [select native features](docs/standalone-native-builds.md#gamecube-feature-selection)
automatically. Read `Game.dnd-report.txt` beside the DOL to see why each feature
was retained and how much static memory the game occupies.
MSBuild uses the game assembly name in place of `Game`.

To emit C without packaging the native build:

```sh
dotnet run --project tools/DolphinDotNet.Compiler -- \
  --aot ../DolphinDotNet.Samples/HelloGameCube/bin/Release/net8.0/HelloGameCube.dll hello.c
```

See [standalone builds](docs/standalone-native-builds.md) and the
[release process](docs/releases.md).
