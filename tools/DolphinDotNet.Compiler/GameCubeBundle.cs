using System.Text;
using System.Text.Json;

namespace DolphinDotNet.Compiler;

// TCP debugging uses libogc2's separate uIP/BBA stack. Keep addresses on the
// host build configuration rather than silently embedding a LAN-specific IP.
internal sealed record GdbTcpOptions(string Ip, string Netmask, string Gateway, int Port)
{
    internal static GdbTcpOptions Parse(string ip, string netmask, string gateway, string port)
    {
        static string Address(string value, string name)
        {
            if (!System.Net.IPAddress.TryParse(value, out var address) ||
                address.AddressFamily != System.Net.Sockets.AddressFamily.InterNetwork ||
                value != address.ToString())
                throw new ArgumentException(name + " must be a dotted-decimal IPv4 address.");
            return address.ToString();
        }
        if (!int.TryParse(port, out int parsedPort) || parsedPort is < 1 or > 65535)
            throw new ArgumentException("GDB TCP port must be between 1 and 65535.");
        return new GdbTcpOptions(Address(ip, "GDB IP"), Address(netmask, "GDB netmask"),
            Address(gateway, "GDB gateway"), parsedPort);
    }
}

// USB Gecko uses the existing libogc2 GDB stub on EXI slot A (0) or B (1).
internal sealed record GdbUsbOptions(int Channel)
{
    internal static GdbUsbOptions Parse(string channel)
    {
        if (channel is not ("0" or "1"))
            throw new ArgumentException("USB Gecko EXI channel must be 0 (slot A) or 1 (slot B).");
        return new GdbUsbOptions(int.Parse(channel, System.Globalization.CultureInfo.InvariantCulture));
    }
}

/// <summary>
/// Produces a relocatable native build directory using the reachable AOT
/// method graph. Native libraries are conservative until the monolithic
/// runtime has per-feature link boundaries.
/// </summary>
internal static class GameCubeBundle
{
    private static readonly (string Name, string[] Prefixes, string[] Libs)[] FeatureMap =
    {
        ("networking", new[] {"System.Net.", "Dolphin.Network."}, new[] {"-lbba", "-logc"}),
        ("entropy", new[] {"Dolphin.Security.PlatformEntropy", "Dolphin.Security.NativeEntropy"}, new[] {"-ldndentropy", "-logc"}),
        ("storage", new[] {"System.IO.", "Dolphin.Storage."}, new[] {"-lfat", "-ldvm", "-liso9660", "-logc"}),
        ("aram", new[] {"Dolphin.IO.Aram", "Dolphin.Aram."}, new[] {"-logc"}),
        ("graphics", new[] {"Dolphin.Graphics.", "Dolphin.Models."}, new[] {"-logc", "-lm"}),
        ("input", new[] {"Dolphin.Input."}, new[] {"-logc"}),
        ("timing", new[] {"Dolphin.Timing."}, new[] {"-logc"}),
        ("audio", new[] {"Dolphin.Audio."}, new[] {"-laesnd", "-logc"}),
        ("unsupported-sound", new[] {"System.Media.", "Dolphin.Sound."}, Array.Empty<string>())
    };

    internal static void Emit(string assembly, string directory, AotCompilation compilation, string platform, GdbTcpOptions? gdbTcp = null, bool debugSymbols = false, GdbUsbOptions? gdbUsb = null, bool sampleControls = false)
    {
        if (gdbTcp is not null && gdbUsb is not null)
            throw new ArgumentException("TCP and USB Gecko debugger transports are mutually exclusive.");
        if ((gdbTcp is not null || gdbUsb is not null) && platform != "gamecube")
            throw new NotSupportedException("The libogc2 GDB TCP stub is supported only for GameCube builds.");
        debugSymbols |= gdbTcp is not null || gdbUsb is not null;
        if (debugSymbols && platform != "gamecube")
            throw new NotSupportedException("Native C# source mapping requires the GameCube target.");
        if (sampleControls && platform != "gamecube")
            throw new NotSupportedException("Sample controls currently require the GameCube target.");
        var root = FindRoot();
        var reachable = compilation.ValueMethods.Select(x => x.Key.TypeName)
            .Distinct(StringComparer.Ordinal).ToArray();
        // Managed API compatibility is cumulative, native binary linkage is not.
        var supportedApiPlatforms = platform switch
        {
            "gamecube" => new[] { "gamecube" },
            "wii" => new[] { "gamecube", "wii" },
            "wiiu" => new[] { "gamecube", "wii", "wiiu" },
            _ => throw new ArgumentOutOfRangeException(nameof(platform))
        };
        // Reject reachable platform-exclusive APIs; base Dolphin/System APIs
        // remain available on every target through target-specific adapters.
        foreach (var type in reachable)
        {
            var required = type.StartsWith("Dolphin.WiiU.", StringComparison.Ordinal) ||
                           type.StartsWith("DolphinDotNet.WiiU.", StringComparison.Ordinal)
                ? "wiiu"
                : type.StartsWith("Dolphin.Wii.", StringComparison.Ordinal) ||
                  type.StartsWith("DolphinDotNet.Wii.", StringComparison.Ordinal)
                    ? "wii" : "gamecube";
            if (!supportedApiPlatforms.Contains(required, StringComparer.Ordinal))
                throw new NotSupportedException(
                    $"API '{type}' requires platform '{required}', but target is '{platform}'.");
        }
        var features = FeatureMap.Where(feature =>
            reachable.Any(type => feature.Prefixes.Any(prefix =>
                type.StartsWith(prefix, StringComparison.Ordinal)))).ToArray();
        if (features.Any(x => x.Name == "unsupported-sound"))
            throw new NotSupportedException("Use Dolphin.Audio for native audio playback; System.Media and Dolphin.Sound have no native backend.");

        // libogc2 native modules are currently GameCube-specific. Do not
        // silently compile those files as Wii/Wii U implementations.
        if (platform == "wiiu" && features.Any(x =>
            x.Name is "networking" or "storage" or "graphics" or "input" or "aram" or "audio"))
            throw new NotSupportedException("Wii U target requires wut-native adapters for I/O, graphics and input. GameCube libogc2 code cannot be linked into an RPX.");

        bool aramMusic = reachable.Contains("Dolphin.Audio.AramMusic", StringComparer.Ordinal) ||
                         reachable.Contains("Dolphin.Audio.AramSound", StringComparer.Ordinal);
        if (platform != "gamecube" && aramMusic)
            throw new NotSupportedException("Resident ARAM audio requires GameCube.");
        if (platform != "gamecube" && reachable.Contains("Dolphin.IO.LaunchContext", StringComparer.Ordinal))
            throw new NotSupportedException("Dolphin.IO.LaunchContext currently supports GameCube incoming launcher arguments only.");
        if (platform != "gamecube" && reachable.Any(t => t is "Dolphin.IO.DolLauncher" or "Dolphin.IO.NativeDol" or "Dolphin.IO.PreparedDol"))
            throw new NotSupportedException("Dolphin.IO.DolLauncher currently supports GameCube MEM1 executables only.");
        if (platform != "gamecube" && features.Any(f => f.Name == "entropy"))
            throw new NotSupportedException("Dolphin.Security.PlatformEntropy currently supports the GameCube native target only.");

        Directory.CreateDirectory(directory);
        foreach (var sub in new[] { "source", "include", "scripts" })
            Directory.CreateDirectory(Path.Combine(directory, sub));

        foreach (var path in Directory.GetFiles(Path.Combine(root, "include"), "*", SearchOption.AllDirectories))
        {
            var destination=Path.Combine(directory,"include",Path.GetRelativePath(Path.Combine(root,"include"),path));
            Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
            File.Copy(path,destination,true);
        }
        foreach (var path in Directory.GetFiles(Path.Combine(root, "source"), "*.inc"))
            File.Copy(path, Path.Combine(directory, "source", Path.GetFileName(path)), true);
        foreach (var path in Directory.GetFiles(Path.Combine(root, "source"), "*.h"))
            File.Copy(path, Path.Combine(directory, "source", Path.GetFileName(path)), true);
        foreach (var path in Directory.GetFiles(Path.Combine(root, "source", "jitterentropy"), "*", SearchOption.AllDirectories))
        {
            var destination = Path.Combine(directory, "source", "jitterentropy",
                Path.GetRelativePath(Path.Combine(root, "source", "jitterentropy"), path));
            Directory.CreateDirectory(Path.GetDirectoryName(destination)!);
            File.Copy(path, destination, true);
        }
        Directory.CreateDirectory(Path.Combine(directory,"vendor","ufbx"));
        File.Copy(Path.Combine(root,"vendor","ufbx","LICENSE"),Path.Combine(directory,"vendor","ufbx","LICENSE"),true);
        File.Copy(Path.Combine(root, "scripts", "dol_sections.py"),
            Path.Combine(directory, "scripts", "dol_sections.py"), true);
        File.Copy(Path.Combine(root,"scripts","build_tls.py"),Path.Combine(directory,"scripts","build_tls.py"),true);
        File.Copy(Path.Combine(root,"scripts","build_entropy.py"),Path.Combine(directory,"scripts","build_entropy.py"),true);
        if (platform == "gamecube")
        {
            var boot = Path.Combine(directory, "boot", "gamecube");
            Directory.CreateDirectory(boot);
            foreach (var file in Directory.GetFiles(Path.Combine(root, "boot", "gamecube")))
                File.WriteAllText(Path.Combine(boot, Path.GetFileName(file)), File.ReadAllText(file).ReplaceLineEndings("\n"));
            // Every GameCube bundle uses the repository's verified EXI and
            // VIDEO corrections, including apps using raw VIDEO bindings.
            Directory.CreateDirectory(Path.Combine(directory, "vendor", "libogc2"));
            foreach (var file in new[] { "build_exi_overlay.sh", "build_aesnd_overlay.py", "verify_exi_source.py", "verify_video_source.py",
                                         "build_fat_overlay.py", "prepare_fat_overlay.py", "build_bba_overlay.py",
                                         "patch_bba_driver.py", "native_bba_rx.inc" })
                // Existing Windows checkouts and packaged compilers can still
                // contain CRLF even with the repository's LF checkout rule.
                File.WriteAllText(Path.Combine(directory, "scripts", file),
                    File.ReadAllText(Path.Combine(root, "scripts", file)).ReplaceLineEndings("\n"));
            foreach (var file in new[] { "exi.c", "video.c" })
                File.Copy(Path.Combine(root, "vendor", "libogc2", file),
                    Path.Combine(directory, "vendor", "libogc2", file), true);
        }

        var entry = compilation.ValueMethods.Single(m => m.Key == compilation.Entry);
        var sourceMap = debugSymbols ? PortablePdbSourceMap.Load(compilation) : null;
        File.WriteAllText(Path.Combine(directory, "source", "generated_program.c"),
            ValueCBackend.EmitProgram(compilation.ValueMethods, entry.Key, compilation.Model,
                compilation.Graph, sourceMap?.Methods));
        if (debugSymbols)
        {
            File.Copy(Path.Combine(root, "scripts", "dnd_debug_addresses.py"),
                Path.Combine(directory, "scripts", "dnd_debug_addresses.py"), true);
            // Portable PDB identity must match the exact assemblies being AOT compiled.
            // Source points are host-only; an ELF/native address map comes next.
            var methods = compilation.ValueMethods
                .Select(method => new
                {
                    symbol = ValueCBackend.Symbol(method.Key),
                    assembly = method.Key.AssemblyName,
                    declaringType = method.Key.TypeName,
                    name = method.Key.Name,
                    signature = method.Key.Signature,
                    methodToken = System.Reflection.Metadata.Ecma335.MetadataTokens.GetToken(
                        compilation.Model.Methods[method.Key].Handle),
                    variables = sourceMap!.Variables[method.Key].Select(v => new { nativeName = v.NativeName, name = v.Name, type = v.Type, group = v.Group, storageBytes = v.StorageBytes, scopeStart = v.ScopeStart, scopeEnd = v.ScopeEnd, valueKind = v.ValueKind }),
                    sourceLocations = sourceMap.Methods[method.Key]
                        .OrderBy(location => location.Key)
                        .Select(location => new
                        {
                            ilOffset = location.Key,
                            sequencePointIlOffset = location.Value.SequencePointIlOffset,
                            document = location.Value.Document,
                            startLine = location.Value.StartLine,
                            startColumn = location.Value.StartColumn,
                            endLine = location.Value.EndLine,
                            endColumn = location.Value.EndColumn
                        }).ToArray(),
                    ilOffsets = method.Blocks.SelectMany(block => block.Instructions)
                        .Select(instruction => instruction.CilOffset)
                        .Concat(method.Blocks.Select(block => block.Terminator?.CilOffset ?? -1))
                        .Where(offset => offset >= 0).Distinct().OrderBy(offset => offset).ToArray()
                })
                .OrderBy(method => method.symbol, StringComparer.Ordinal).ToArray();
            File.WriteAllText(Path.Combine(directory, "dnd-il-debug.json"),
                JsonSerializer.Serialize(new
                {
                    schemaVersion = 2,
                    inspection = DebugInspectionMetadata.Build(compilation),
                    debuggerTelemetry = new { version = 1, nativeSymbol = "dnd_debugger_telemetry", size = 8 },
                    debuggerHeartbeat = new { version = 1, nativeSymbol = "dnd_debugger_heartbeat", size = 24, supported = gdbTcp is null },
                    assemblies = sourceMap!.Assemblies
                        .Select(identity => new { name = identity.Name,
                            moduleVersionId = identity.ModuleVersionId, pdbId = identity.PdbId }),
                    methods
                },
                    new JsonSerializerOptions { WriteIndented = true }));
            File.AppendAllText(Path.Combine(directory, "source", "generated_program.c"),
                "\n_Static_assert(sizeof(void*) == 4 && sizeof(DndObject) == 8, \"debug inspection requires PowerPC32 object ABI\");\n" +
                "_Static_assert(offsetof(DndString, length) == 8 && offsetof(DndString, chars) == 12, \"debug string ABI mismatch\");\n");
        }

        if (gdbTcp is not null || gdbUsb is not null)
        {
            // A symbols-only emulator build must not link libdb or trap at startup.
            // libdb references the TCP settings from DEBUG_Init's other branch
            // even when USB is selected; provide inert link-time defaults.
            var tcpIp = gdbTcp?.Ip ?? "0.0.0.0";
            var tcpMask = gdbTcp?.Netmask ?? "0.0.0.0";
            var tcpGateway = gdbTcp?.Gateway ?? "0.0.0.0";
            var init = gdbUsb is not null
                ? $"DEBUG_Init(GDBSTUB_DEVICE_USB, {gdbUsb.Channel});"
                : $"DEBUG_Init(GDBSTUB_DEVICE_TCP, {gdbTcp!.Port});";
            static string IpWord(string address) => "0x" + Convert.ToHexString(System.Net.IPAddress.Parse(address).GetAddressBytes()).ToLowerInvariant() + "u";
            var networkReport = gdbTcp is null ? "" :
                $"    dnd_performance_network(2, false, {IpWord(tcpIp)}, {IpWord(tcpMask)}, {IpWord(tcpGateway)});\n";
            File.WriteAllText(Path.Combine(directory, "source", "debug_gamecube.c"),
                "#include <debug.h>\n#include \"dnd_performance.h\"\n" +
                $"const char *tcp_localip = \"{tcpIp}\";\n" +
                $"const char *tcp_netmask = \"{tcpMask}\";\n" +
                $"const char *tcp_gateway = \"{tcpGateway}\";\n" +
                "void dnd_gdb_init(void) {\n" +
                networkReport +
                $"    {init}\n" +
                "    _break(); /* Wait at a deterministic startup rendezvous. */\n" +
                "}\n");
        }

        var sources = new[] {
            "aram", "audio", "audio_gamecube", "audio_aram", "platform_audio", "platform_sequence", "platform_mixer", "platform_player", "platform_player_gamecube", "async_runtime", "bcl", "card_transaction", "console_overlay", "debug_heartbeat", "debug_automation", "asset_corpus", "asset_fixture", "asset_compat", "disc_gamecube", "fst",
            "fst_gamecube", "iso_file", "dol", "dol_gamecube", "launch", "hardware", "gc_stw", "graphics_gx", "graphics_device", "draw_resources", "platform_font", "platform_font_pages", "gx_raw", "gx_guard", "input", "input_gamecube",
            "main", "managed_runtime", "system_firmware", "numeric", "model", "model_obj", "model_source", "model_ufbx", "model_animation",
            "model_graphics", "model_transform", "model_uv_topology", "tls", "network", "network_gamecube",
            "network_gamecube_backend", "network_link_gamecube", "performance", "platform_gamecube", "platform_entropy",
            "storage", "storage_gamecube", "gcloader", "card_manager", "contiguous_write", "file_extents", "file_optimize", "verified_copy", "stw", "system", "text", "timing", "worker"
        };

        if (platform == "wiiu")
        {
            // This subset is independent of libogc. A Wii U-native entry
            // and WUT backend are required; never embed GameCube main.c.
            if(reachable.Any(t=>t.StartsWith("Dolphin.Threading.Tasks.",StringComparison.Ordinal)))
                throw new NotSupportedException("Automatic async dispatch requires a target-specific thread backend; Wii U is not implemented.");
            sources = new[] { "bcl", "managed_runtime", "text", "system" };
            File.WriteAllText(Path.Combine(directory, "source", "wiiu_main.c"),
                "#include \"dnd_managed.h\"\n#include <stdlib.h>\n" +
                "extern intptr_t dnd_aot_entry(DndManagedHeap *heap);\n" +
                "static unsigned char gc_memory[256 * 1024];\n" +
                "int main(void) { DndManagedHeap heap; dnd_managed_heap_init(&heap, gc_memory, sizeof(gc_memory)); " +
                "return (int)dnd_aot_entry(&heap); }\n");
        }
        foreach (var name in sources)
            File.Copy(Path.Combine(root, "source", name + ".c"),
                Path.Combine(directory, "source", name + ".c"), true);

        File.WriteAllText(Path.Combine(directory, "Makefile"), Makefile(platform, features.Any(f => f.Name == "networking"), features.Any(f => f.Name == "entropy"), gdbTcp is not null, gdbUsb is not null, debugSymbols, sampleControls, reachable.Contains("Dolphin.System.FirmwareImage", StringComparer.Ordinal), reachable.Contains("Dolphin.System.SystemAudioSession", StringComparer.Ordinal), reachable.Contains("Dolphin.IO.LaunchContext", StringComparer.Ordinal), aramMusic));
        var report = new StringBuilder();
        report.AppendLine("DolphinDotNet AOT Native Dependencies");
        report.AppendLine("Target: " + platform);
        report.AppendLine("Managed heap default bytes: " + (platform == "gamecube" && reachable.Contains("Dolphin.System.FirmwareImage", StringComparer.Ordinal) ? "8388608 (firmware)" : "262144"));
        report.AppendLine("Assembly: " + Path.GetFileName(assembly));
        report.AppendLine("Managed source symbols: " + (debugSymbols ? "enabled" : "disabled"));
        report.AppendLine("GDB debugger: " + (gdbTcp is not null ? $"TCP {gdbTcp.Ip}:{gdbTcp.Port}" : gdbUsb is not null ? $"USB Gecko EXI channel {gdbUsb.Channel}" : "disabled"));
        if (gdbTcp is not null)
            report.AppendLine("Normal automatic BBA initialization is disabled; the GDB stub owns a separate polling network stack. Concurrent application networking is not validated.");
        report.AppendLine("Allowed managed API platforms: " + string.Join(", ", supportedApiPlatforms));
        report.AppendLine("Managed API compatibility does not imply native binary/library compatibility.");
        report.AppendLine("Detection: declaring types of reachable AOT methods; unused using directives are ignored.");
        report.AppendLine("Selected: " + (features.Length == 0 ? "core" : string.Join(", ", features.Select(f => f.Name))));
        report.AppendLine("Feature -> namespace prefixes -> native libraries:");
        foreach (var feature in FeatureMap)
            report.AppendLine(feature.Name + " -> " + string.Join(", ", feature.Prefixes) +
                " -> " + (feature.Libs.Length == 0 ? "UNSUPPORTED" :
                    platform == "wiiu" ? "WUT-NATIVE BACKEND REQUIRED (not libogc)" :
                    string.Join(" ", feature.Libs)));
        report.AppendLine("GameCube and Wii use separate libogc2 target library directories and rules.");
        report.AppendLine("Wii U uses wut and RPX, not ELF-to-DOL conversion.");
        report.AppendLine("Library pruning is not yet safe because the existing native runtime is monolithic.");
        report.AppendLine("Wii and Wii U native backends are incomplete; validate or provide target-specific adapters before deploying.");
        File.WriteAllText(Path.Combine(directory, "DEPENDENCIES.txt"), report.ToString());
    }

    private static string FindRoot()
    {
        var packaged = Path.Combine(AppContext.BaseDirectory, "native");
        if (File.Exists(Path.Combine(packaged, "source", "main.c")) &&
            File.Exists(Path.Combine(packaged, "scripts", "dol_sections.py")))
            return packaged;
        DirectoryInfo? dir = new(AppContext.BaseDirectory);
        while (dir != null)
        {
            if (File.Exists(Path.Combine(dir.FullName, "source", "main.c")) &&
                File.Exists(Path.Combine(dir.FullName, "scripts", "dol_sections.py")))
                return dir.FullName;
            dir = dir.Parent;
        }
        throw new DirectoryNotFoundException("The DolphinDotNet repository's native sources are required to emit a self-contained build directory.");
    }

    private static string Makefile(string platform, bool usesNetworking, bool usesEntropy, bool gdbTcp, bool gdbUsb, bool debugSymbols, bool sampleControls, bool firmwareHeap, bool systemAudio, bool launchContext, bool aramMusic)
    {
        var isWiiU = platform == "wiiu";
        var overlayTelemetry = debugSymbols && platform == "gamecube";
        var rules = isWiiU ? "$(DEVKITPRO)/wut/share/wut_rules"
            : "$(DEVKITPRO)/libogc2/" + (platform == "wii" ? "wii_rules" : "gamecube_rules");
        var suffix = isWiiU ? "rpx" : "dol";
        var libs = isWiiU ? "-lwut -lm" : (gdbTcp || gdbUsb ? "-ldb " : "") + "-lfat -ldvm -liso9660 -lbba -laesnd -logc -lm";
        var library = isWiiU ? "$(DEVKITPRO)/wut"
            : "$(DEVKITPRO)/libogc2/" + (platform == "wii" ? "wii" : "gamecube");
        var builder = new StringBuilder();
        builder.AppendLine("ifeq ($(strip $(DEVKITPRO)),)");
        builder.AppendLine("$(error DEVKITPRO must be set)");
        builder.AppendLine("endif");
        builder.AppendLine("ifeq ($(strip $(DEVKITPPC)),)");
        builder.AppendLine("$(error DEVKITPPC must be set)");
        builder.AppendLine("endif");
        builder.AppendLine("include " + rules);
        builder.AppendLine("TARGET := Game");
        builder.AppendLine("BUILD := build");
        builder.AppendLine("SOURCES := source");
        builder.AppendLine("INCLUDES := include");
        builder.AppendLine("LIBDIRS := " + library);
        builder.AppendLine("LIBS := " + (usesNetworking ? "-ldndtls " : "") + (usesEntropy ? "-ldndentropy " : "") + libs);
        var symbols = debugSymbols ? "-Og -g3 -gdwarf-4 -fno-inline -fno-omit-frame-pointer -fno-optimize-sibling-calls" : "-O2 -g";
        builder.AppendLine("CFLAGS := " + symbols + " -Wall -Wextra $(MACHDEP) $(INCLUDE)" +
            (isWiiU ? " -D__WIIU__ -D__WUT__" :
                gdbTcp ? " -DDND_GAMECUBE_STORAGE -DDND_NO_AUTONETWORK -DDND_GDB_ENABLED" :
                gdbUsb ? " -DDND_GAMECUBE_STORAGE -DDND_GDB_ENABLED" +
                    (usesNetworking ? "" : " -DDND_NO_AUTONETWORK") :
                usesNetworking ? " -DDND_GAMECUBE_STORAGE" :
                " -DDND_GAMECUBE_STORAGE -DDND_NO_AUTONETWORK") +
            (overlayTelemetry ? " -DDND_DEBUG_TELEMETRY" : "") +
            (overlayTelemetry ? " -DDND_DEBUG_AUTOMATION" : "") +
            (sampleControls ? " -DDND_SAMPLE_CONTROLS" : "") + (usesNetworking ? " -DDND_TLS" : "") +
            (usesEntropy ? " -DDND_PLATFORM_ENTROPY" : "") + (systemAudio ? " -DDND_PLATFORM_AUDIO" : "") +
            (aramMusic ? " -DDND_ARAM_MUSIC" : "") +
            (launchContext ? " -DDND_CAPTURE_LAUNCH_ARGUMENTS" : ""));
        if (!isWiiU)
        {
            builder.AppendLine("DND_MANAGED_HEAP_BYTES ?= " + (firmwareHeap ? "8388608" : "262144"));
            builder.AppendLine("CFLAGS += -DDND_MANAGED_HEAP_BYTES=$(DND_MANAGED_HEAP_BYTES)");
            builder.AppendLine("DND_MODEL_PACKAGE_COMPACTION ?= 0");
            builder.AppendLine("CFLAGS += -DDND_MODEL_PACKAGE_COMPACTION=$(DND_MODEL_PACKAGE_COMPACTION)");
        }
        // Keep the reporting slot even when the app has not enabled/drawn the overlay yet.
        builder.AppendLine("LDFLAGS := " + (debugSymbols ? "-g3 -gdwarf-4" : "-g") +
            (overlayTelemetry ? " -Wl,--undefined=dnd_debugger_telemetry -Wl,--undefined=dnd_debugger_heartbeat -Wl,--undefined=dnd_automation_mailbox -Wl,--undefined=dnd_automation_frame_boundary -Wl,--undefined=dnd_asset_corpus_report -Wl,--undefined=dnd_jsystem_fixture -Wl,--undefined=dnd_asset_compat_record" : "") + " $(MACHDEP) -Wl,-Map,$(notdir $@).map");
        // Keep symbol/debug targets readable and other platforms unchanged until
        // independently validated. DND_LTO=0 retains the release A/B control.
        builder.AppendLine("DND_LTO ?= " + (!debugSymbols && platform == "gamecube" ? "1" : "0"));
        builder.AppendLine("ifeq ($(DND_LTO),1)");
        builder.AppendLine("CFLAGS += -O3 -flto -fno-strict-aliasing");
        builder.AppendLine("LDFLAGS += -flto");
        builder.AppendLine("endif");
        builder.AppendLine("ifneq ($(BUILD),$(notdir $(CURDIR)))");
        builder.AppendLine(".DEFAULT_GOAL := all");
        builder.AppendLine("export OUTPUT := $(CURDIR)/$(TARGET)");
        builder.AppendLine("export VPATH := $(CURDIR)/source");
        builder.AppendLine("export DEPSDIR := $(CURDIR)/$(BUILD)");
        builder.AppendLine("export OFILES := $(notdir $(patsubst %.c,%.o,$(wildcard source/*.c)))");
        builder.AppendLine("export INCLUDE := -I$(CURDIR)/include " + (usesNetworking ? "-I$(CURDIR)/build/tls/source/include " : "") + "-I" + library + "/include -I$(CURDIR)/build");
        builder.AppendLine("export LIBPATHS := " + (usesNetworking ? "-L$(CURDIR)/build/tls " : "") + (usesEntropy ? "-L$(CURDIR)/build/entropy " : "") + (platform == "gamecube" ?
            "-L$(CURDIR)/build/exi-overlay -L$(CURDIR)/build/fat-overlay " : "") + "-L" + library + "/lib");
        if (platform == "gamecube" && usesNetworking)
        {
            builder.AppendLine("DND_BBA_TCP_WINDOW_BYTES ?= 2920");
            builder.AppendLine("ifneq ($(DND_BBA_TCP_WINDOW_BYTES),0)");
            builder.AppendLine("export BBA_OVERLAY := $(CURDIR)/build/bba-overlay/libbba.a");
            builder.AppendLine("export LIBPATHS := -L$(CURDIR)/build/bba-overlay $(LIBPATHS)");
            builder.AppendLine(".PHONY: dnd-bba");
            builder.AppendLine("dnd-bba: $(BUILD)");
            builder.AppendLine("\t@python3 scripts/build_bba_overlay.py --source \"$(or $(DND_EXI_SOURCE_DIR),build/exi-upstream)\" --window $(DND_BBA_TCP_WINDOW_BYTES)");
            builder.AppendLine("else");
            builder.AppendLine(".PHONY: dnd-bba");
            builder.AppendLine("dnd-bba:");
            builder.AppendLine("endif");
        }
        builder.AppendLine("export DOL_VALIDATOR := $(CURDIR)/scripts/dol_sections.py");
        if (platform == "gamecube")
        {
            builder.AppendLine("export EXI_OVERLAY := $(CURDIR)/build/exi-overlay/libogc.a");
            builder.AppendLine("$(EXI_OVERLAY): scripts/build_exi_overlay.sh scripts/verify_exi_source.py scripts/verify_video_source.py vendor/libogc2/exi.c vendor/libogc2/video.c");
            builder.AppendLine("\t@bash scripts/build_exi_overlay.sh");
            if (aramMusic)
            {
                builder.AppendLine(".PHONY: dnd-aesnd");
                builder.AppendLine("dnd-aesnd: $(EXI_OVERLAY)");
                builder.AppendLine("\t@python3 scripts/build_aesnd_overlay.py \"$(or $(DND_EXI_SOURCE_DIR),build/exi-upstream)\"");
                builder.AppendLine("all: dnd-aesnd");
            }
            if (usesNetworking) builder.AppendLine("dnd-bba: $(EXI_OVERLAY)");
            builder.AppendLine("export FAT_OVERLAY := $(CURDIR)/build/fat-overlay/libfat.a");
            builder.AppendLine("export DVM_OVERLAY := $(CURDIR)/build/fat-overlay/libdvm.a");
            builder.AppendLine("$(FAT_OVERLAY): scripts/build_fat_overlay.py scripts/prepare_fat_overlay.py");
            builder.AppendLine("\t@python3 scripts/build_fat_overlay.py");
            builder.AppendLine("$(DVM_OVERLAY): $(FAT_OVERLAY)");
            builder.AppendLine("\t@test -f \"$@\" || python3 scripts/build_fat_overlay.py");
        }
        if(usesNetworking){
            builder.AppendLine(".PHONY: dnd-tls");
            builder.AppendLine("dnd-tls: $(BUILD)");
            builder.AppendLine("\tpython3 scripts/build_tls.py --output build/tls --cc \"$(CC)\" --ar \"$(AR)\" --cflags \"$(CFLAGS)\" --config include/dnd_tls_config.h");
        }
        if (usesEntropy)
        {
            builder.AppendLine("export ENTROPY_LIBRARY := $(CURDIR)/build/entropy/libdndentropy.a");
            builder.AppendLine(".PHONY: dnd-entropy");
            builder.AppendLine("dnd-entropy: $(BUILD)");
            builder.AppendLine("\tpython3 scripts/build_entropy.py --output build/entropy --source source/jitterentropy --cc \"$(CC)\" --ar \"$(AR)\" --cflags \"$(CFLAGS)\"");
        }
        if (platform == "gamecube")
        {
            builder.AppendLine(".PHONY: apploader");
            builder.AppendLine("apploader: all");
            builder.AppendLine("\tpython3 boot/gamecube/pack.py apploader.elf apploader.img --dol \"$(OUTPUT).dol\"");
        }
        builder.AppendLine(".PHONY: all clean");
        builder.AppendLine("all: " + (usesNetworking ? "dnd-tls " + (platform == "gamecube" ? "dnd-bba " : "") : "") + (usesEntropy ? "dnd-entropy " : "") + (platform == "gamecube" ?
            "$(EXI_OVERLAY) $(FAT_OVERLAY) $(DVM_OVERLAY) $(BUILD)" : "$(BUILD)"));
        builder.AppendLine("\t@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile");
        if (platform == "gamecube")
            builder.AppendLine("\t@$(MAKE) --no-print-directory -f boot/gamecube/Makefile OUTPUT=\"$(CURDIR)/apploader\"");
        builder.AppendLine("$(BUILD):");
        builder.AppendLine("\t@mkdir -p $@");
        builder.AppendLine("clean:");
        builder.AppendLine("\t@rm -rf $(BUILD) $(OUTPUT).elf $(OUTPUT)." + suffix);
        if (platform == "gamecube")
            builder.AppendLine("\t@$(MAKE) --no-print-directory -f boot/gamecube/Makefile OUTPUT=\"$(CURDIR)/apploader\" clean");
        builder.AppendLine("else");
        builder.AppendLine(".DEFAULT_GOAL := $(OUTPUT)." + suffix);
        builder.AppendLine("DEPENDS := $(OFILES:.o=.d)");
        // Flags are prerequisites, not a filename convention. A warm native
        // directory must rebuild when switching the optimization control.
        builder.AppendLine(".PHONY: dnd-force-flags");
        builder.AppendLine(".dnd-native-flags: dnd-force-flags");
        builder.AppendLine("\t@printf '%s\\n' \"$(CC)\" \"$(CFLAGS)\" \"$(LDFLAGS)\" \"$(LIBPATHS)\" \"$(LIBS)\" > $@.tmp");
        builder.AppendLine("\t@cmp -s $@.tmp $@ || cp $@.tmp $@");
        builder.AppendLine("$(OFILES): .dnd-native-flags");
        if (isWiiU)
        {
            builder.AppendLine("$(OUTPUT).rpx: $(OUTPUT).elf");
            builder.AppendLine("\telf2rpl $< $@");
        }
        else
        {
            builder.AppendLine("$(OUTPUT).dol: $(OUTPUT).elf");
            builder.AppendLine("\telf2dol $< $@");
            builder.AppendLine("\tpython3 \"$(DOL_VALIDATOR)\" --pad $@");
            if (debugSymbols)
                builder.AppendLine("\tpython3 \"$(dir $(OUTPUT))scripts/dnd_debug_addresses.py\" --elf $(OUTPUT).elf --source-map \"$(dir $(OUTPUT))dnd-il-debug.json\" --output $(OUTPUT).dnd-addresses.json --readelf \"$(DEVKITPPC)/bin/powerpc-eabi-readelf\"");
        }
        builder.AppendLine("$(OUTPUT).elf: $(OFILES) .dnd-native-flags" + (usesEntropy ? " $(ENTROPY_LIBRARY)" : "") + (platform == "gamecube" ? " $(EXI_OVERLAY) $(FAT_OVERLAY) $(DVM_OVERLAY) $(BBA_OVERLAY)" : ""));
        builder.AppendLine("\t$(CC) $(OFILES) $(LDFLAGS) $(LIBPATHS) $(LIBS) -o $@");
        builder.AppendLine("-include $(DEPENDS)");
        builder.AppendLine("endif");
        return builder.ToString();
    }
}
