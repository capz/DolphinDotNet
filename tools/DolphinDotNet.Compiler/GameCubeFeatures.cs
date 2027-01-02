namespace DolphinDotNet.Compiler;

/// <summary>Native requirements of a closed-world GameCube program. Every root
/// records a caller or build option, and each dependency records its parent.</summary>
internal sealed class GameCubeFeatures
{
    private sealed record Module(string[] Sources, params string[] Requires);

    // Keep ownership here, including dependencies that exist only in native C.
    // The failure screen needs the controller, console and a working GX path.
    private static readonly Dictionary<string, Module> Modules = new(StringComparer.Ordinal)
    {
        ["core"] = new(["main", "managed_runtime", "async_runtime", "bcl", "numeric", "text",
            "platform_gamecube"], "console"),
        ["console"] = new(["console_overlay"], "input", "graphics"),
        ["diagnostics"] = new(["performance", "debug_heartbeat"], "console"),
        ["graphics"] = new(["graphics_device", "graphics_gx", "draw_resources", "platform_font", "platform_font_pages"]),
        ["raw-gx"] = new(["gx_raw", "gx_guard"], "graphics"),
        ["input"] = new(["input", "input_gamecube"]),
        ["hardware"] = new(["hardware"], "input"),
        ["timing"] = new(["timing"]),
        ["aram"] = new(["aram"], "graphics"),
        ["audio"] = new(["audio", "audio_gamecube"]),
        ["audio-codecs"] = new([], "audio"),
        ["audio-files"] = new([], "audio-codecs", "storage"),
        ["aram-audio"] = new(["audio_aram"], "aram", "audio-codecs"),
        ["platform-audio"] = new(["platform_audio", "platform_sequence", "platform_mixer", "platform_player", "platform_player_gamecube"], "audio-codecs"),
        ["firmware"] = new(["system_firmware"]),
        ["transform"] = new(["model_transform", "model_animation"]),
        ["models"] = new(["model", "model_animation"], "graphics"),
        ["model-files"] = new([], "models", "storage"),
        ["model-draw"] = new(["model_graphics"], "models"),
        ["model-residency"] = new(["verified_copy"], "models", "aram"),
        ["model-import"] = new(["model_source", "model_ufbx", "model_obj", "model_uv_topology"], "model-files"),
        ["card"] = new(["storage", "storage_gamecube", "card_transaction"]),
        ["storage"] = new(["contiguous_write", "file_extents",
            "file_optimize", "verified_copy", "gcloader", "disc_gamecube", "fst", "fst_gamecube", "iso_file"], "card"),
        ["card-manager"] = new(["card_manager"]),
        ["dol"] = new(["dol", "dol_gamecube"]),
        ["dol-files"] = new([], "dol", "storage"),
        ["rel"] = new(["rel", "rel_gamecube"], "storage"),
        ["launch"] = new(["launch"]),
        ["network"] = new(["network", "network_gamecube", "network_gamecube_backend", "network_link_gamecube"]),
        ["tls"] = new(["tls"], "network", "timing"),
        ["entropy"] = new(["platform_entropy"]),
        ["asset-reports"] = new(["asset_compat", "asset_corpus", "asset_fixture"]),
        ["debug"] = new(["debug_automation"], "asset-reports", "network"),
    };

    // Also reserve these filenames for full bundles and for re-emission into
    // a directory previously populated by a different version of the SDK.
    internal static readonly string[] AllSources = Modules.Values.SelectMany(m => m.Sources)
        .Concat(["system", "worker", "stw", "gc_stw"]).Distinct().Order(StringComparer.Ordinal).ToArray();

    private readonly SortedDictionary<string,string> reasons = new(StringComparer.Ordinal);
    internal bool Full { get; private set; }
    internal bool AutoNetwork { get; private set; }
    internal bool Has(string feature) => reasons.ContainsKey(feature);
    internal IEnumerable<string> Names => reasons.Keys;
    internal IEnumerable<string> Reasons => reasons.Select(p => $"{p.Key} <- {p.Value}");
    internal string[] Sources => Full ? AllSources : reasons.Keys.SelectMany(k => Modules[k].Sources)
        .Distinct().Order(StringComparer.Ordinal).ToArray();

    private void Require(string feature, string reason)
    {
        if (!Modules.TryGetValue(feature, out var module))
            throw new ArgumentException($"Unknown native feature '{feature}'. Expected full or {string.Join(", ", Modules.Keys.Order(StringComparer.Ordinal))}.");
        if (!reasons.TryAdd(feature, reason)) return;
        foreach (var dependency in module.Requires) Require(dependency, feature);
    }

    private void AddRoot(string feature, string reason)
    {
        // The debugger uses its own transport. Merely linking the heartbeat
        // backend or the socket exception descriptors must not start DHCP.
        if (feature is "network" or "tls") AutoNetwork = true;
        Require(feature, reason);
    }

    internal static GameCubeFeatures Resolve(AotCompilation compilation, bool debug, string? additional, bool telemetry = true)
    {
        var plan = new GameCubeFeatures();
        plan.Require("core", "GameCube entry point and error screen");
        if (compilation.Modules.Enabled) plan.Require("rel", "GameCube module exports");
        if (telemetry) plan.Require("diagnostics", "runtime telemetry");
        foreach (var method in compilation.ValueMethods)
        {
            foreach (var instruction in method.Blocks.SelectMany(b => b.Instructions))
            {
                if (instruction is ValueIrNativeStorage native)
                {
                    var feature = NativeStorageBindings.Feature(native.Operation);
                    if (!telemetry && (feature is "diagnostics" or "asset-reports" ||
                        native.Operation is "AsyncWaitReset" or "AsyncWaitSnapshot" or "AsyncWaitStat" or "AsyncPollStat" or "CanvasStats"))
                        throw new NotSupportedException($"--no-telemetry conflicts with reachable {native.Operation} in {method.Key.TypeName}.{method.Key.Name}.");
                    plan.AddRoot(feature, $"{method.Key.TypeName}.{method.Key.Name} ({native.Operation})");
                }
            }
            if (method.ExceptionRegions.Any(r => IsNetworkException(r.CatchType)))
                plan.Require("network", "socket exception descriptor");
        }
        if (compilation.Graph.Types.Any(IsNetworkException))
            plan.Require("network", "socket exception descriptor");
        if (debug && telemetry) plan.Require("debug", "debug symbols and heartbeat");
        if (additional != null)
        {
            foreach (var feature in additional.Split(',', StringSplitOptions.TrimEntries))
            {
                if (!telemetry && feature is "full" or "diagnostics" or "asset-reports")
                    throw new ArgumentException($"--no-telemetry conflicts with --native-features {feature}.");
                if (feature == "full") plan.Full = true;
                else if (feature == "debug") throw new ArgumentException("Use --debug-symbols to enable the debug runtime.");
                else plan.AddRoot(feature, "--native-features");
            }
        }
        return plan;

        static bool IsNetworkException(string? type) =>
            type is "Dolphin.Network.SocketException" or "Dolphin.Network.ExternalException";
    }
}
