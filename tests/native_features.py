"""Bundle small GameCube applications and check which native dependencies they retain."""
import os
from pathlib import Path
import subprocess
import tempfile
from xml.sax.saxutils import quoteattr

ROOT = Path(__file__).resolve().parents[1]
COMPILER = Path(os.environ.get("DND_COMPILER_DLL",
    ROOT / "tools/DolphinDotNet.Compiler/bin/Release/net8.0/DolphinDotNet.Compiler.dll")).resolve()
SDK = ROOT / "src/DolphinDotNet.GameCube/DolphinDotNet.GameCube.csproj"

# Compile-only fixtures. Keep identical imports across games so only their
# reachable operations differ. No network request or storage write runs here.
GAMES = {
    "RenderState": "GraphicsDevice.ReuseFrameClear = true; return 0;",
    "RenderStats": """
        Dolphin.Diagnostics.DebugOverlay.PerformanceVisible = !Dolphin.Diagnostics.DebugOverlay.PerformanceVisible;
        return Dolphin.Diagnostics.GpuProfiler.DrawingApiCalls;""",
    "UDP": """
        using var socket = new Socket(AddressFamily.InterNetwork, SocketType.Dgram, ProtocolType.Udp);
        socket.Bind(new IPEndPoint(IPAddress.Any, 27015));
        return 0;""",
    "Card": """
        using var card = MemoryCard.Mount(StorageDevice.MemoryCardSlotA, new MemoryCardIdentity("DDND", "01"));
        card.WriteSave("score", new byte[4], new MemoryCardSaveOptions { Title = "Score" });
        return 0;""",
    "DOL": """
        using var dol = DolLauncher.Prepare(new byte[256]);
        return dol.Info.FileSize;""",
    "DOLFile": """
        using var dol = DolLauncher.Prepare("sd:/next.dol");
        return dol.Info.FileSize;""",
    "IP": 'return IPAddress.IsLoopback(IPAddress.Parse("127.0.0.1")) ? 0 : 1;',
    "PCM": "using var sound = Dolphin.Audio.Sound.FromPcm8(new byte[32]); return 0;",
    "Encoded": "using var sound = Dolphin.Audio.Sound.FromEncoded(new byte[32]); return 0;",
    "AudioFile": 'using var sound = Dolphin.Audio.Sound.Load("sd:/sound.wav"); return 0;',
    "Model": """
        using var model = Model.LoadAsync("sd:/scene.dndmodel").Result;
        return model.NodeCount;""",
    "ModelBytes": """
        using var model = Model.FromPackage(new byte[256]);
        return model.NodeCount;""",
    "FBX": """
        using var model = Model.LoadFbxAsync("sd:/scene.fbx").Result;
        return model.NodeCount;""",
    "HTTPS": """
        using var client = new System.Net.Http.HttpClient();
        using var response = client.GetAsync("https://example.invalid/").Result;
        return (int)response.StatusCode;""",
}

BASE = {"core", "console", "diagnostics", "graphics", "input"}
EXTRAS = {
    "RenderState": set(),
    "RenderStats": set(),
    "IP": set(),
    "UDP": {"network"},
    "HTTPS": {"network", "tls", "timing"},
    "Card": {"card"},
    "PCM": {"audio"},
    "Encoded": {"audio", "audio-codecs"},
    "AudioFile": {"audio", "audio-codecs", "audio-files", "card", "storage"},
    "DOL": {"dol"},
    "DOLFile": {"dol", "dol-files", "storage", "card"},
    "Model": {"models", "model-files", "storage", "card"},
    "ModelBytes": {"models"},
    "FBX": {"models", "model-files", "model-import", "storage", "card"},
}

# Check physical payloads as well as the dependency report. In particular,
# using a memory card must not pull in the FAT overlay or the disc backend.
FILES = {
    "network": ("source/network.c", "scripts/build_bba_overlay.py"),
    "tls": ("source/tls.c", "scripts/build_tls.py"),
    "card": ("source/card_transaction.c", "source/storage.c"),
    "storage": ("source/disc_gamecube.c", "scripts/build_fat_overlay.py"),
    "dol": ("source/dol.c", "source/dol_gamecube.c"),
    "models": ("source/model.c", "source/model_animation.c"),
    "model-import": ("source/model_source.c", "source/model_ufbx.c", "include/dnd_ufbx.h"),
    "aram": ("source/aram.c",),
    "audio": ("source/audio.c",),
    "audio-codecs": ("source/audio_formats.inc", "source/audio_menu.inc"),
}


def run(*args):
    subprocess.run(args, cwd=ROOT, check=True, timeout=180)


def build(directory):
    # Batch C# compilation through MSBuild so all fixtures share one restore and
    # the same project-reference resolution, with a separate Main per assembly.
    project = directory / "Games.csproj"
    project.write_text(f"""<Project Sdk="Microsoft.NET.Sdk">
  <PropertyGroup>
    <TargetFramework>net8.0</TargetFramework>
    <EnableDefaultCompileItems>false</EnableDefaultCompileItems>
  </PropertyGroup>
  <ItemGroup>
    <ProjectReference Include={quoteattr(str(SDK))} />
    <Game Include="Test*.cs" />
  </ItemGroup>
  <Target Name="CompileGames" AfterTargets="Build">
    <Csc Sources="%(Game.Identity)" OutputAssembly="$(TargetDir)%(Game.Filename).dll"
         References="@(ReferencePath)" TargetType="exe" Optimize="true"
         NoStandardLib="true" NoConfig="true" UseSharedCompilation="true" />
  </Target>
</Project>""")
    for name, body in GAMES.items():
        (directory / f"Test{name}.cs").write_text("""
using Dolphin.Graphics;
using Dolphin.IO;
using Dolphin.Network;
using Dolphin.Storage;
static class Program {
    static int Main() {
""" + body + """
    }
}
""")
    run("dotnet", "build", project, "-c", "Release", "-p:DndBuildNative=false", "-v:q")
    return directory / "bin/Release/net8.0"


def check(name, bundle):
    report = (bundle / "DEPENDENCIES.txt").read_text()
    makefile = (bundle / "Makefile").read_text()
    features = BASE | EXTRAS[name]
    selection = next(line for line in report.splitlines() if line.startswith("Selected: "))
    selected = set(selection.removeprefix("Selected: ").split(", "))
    if selected != features:
        raise AssertionError(f"{name}: missing {features - selected}, unexpected {selected - features}\n{report}")
    defines = {arg.removeprefix("-DDND_FEATURE_").replace("_", "-").lower()
               for arg in makefile.split() if arg.startswith("-DDND_FEATURE_")}
    if defines != features:
        raise AssertionError(f"{name}: Makefile features {defines} disagree with {selection}")
    for feature, paths in FILES.items():
        for path in paths:
            if (bundle / path).is_file() != (feature in features):
                raise AssertionError(f"{name}: incorrect inclusion of {path} for {selection}")
    libraries = {"-logc", "-lm"}
    if "audio" in features:
        libraries.add("-laesnd")
    if "storage" in features:
        libraries.update(["-lfat", "-ldvm", "-liso9660"])
    if "network" in features:
        libraries.add("-lbba")
    if "tls" in features:
        libraries.add("-ldndtls")
    for text, prefix in ((report, "Native libraries: "), (makefile, "LIBS := ")):
        line = next(line for line in text.splitlines() if line.startswith(prefix))
        if set(line.removeprefix(prefix).split()) != libraries:
            raise AssertionError(f"{name}: expected {libraries}, got {line}")
    for token, expected in {
        "-DDND_SELECTIVE_RUNTIME": True,
        "-DDND_NO_AUTONETWORK": "network" not in features,
        "-DDND_TLS": "tls" in features,
        "dnd-tls:": "tls" in features,
        "dnd-bba:": "network" in features,
        "export FAT_OVERLAY": "storage" in features,
    }.items():
        if (token in makefile) != expected:
            raise AssertionError(f"{name}: incorrect Makefile selection for {token}")
    print(f"{name}: {selection}", flush=True)


def main(directory):
    games = directory / "feature-games"
    games.mkdir(exist_ok=True)
    assemblies = build(games)
    for name in GAMES:
        bundle = directory / f"out-Test{name}"
        run("dotnet", COMPILER, "--bundle", assemblies / f"Test{name}.dll", bundle)
        check(name, bundle)
    # A direct user can re-emit in the same directory while keeping custom
    # sources. The previous runtime must not participate in the reduced build.
    bundle = directory / "compatibility"
    command = ("dotnet", COMPILER, "--bundle", assemblies / "TestPCM.dll", bundle)
    run(*command, "--native-features", "full")
    makefile = (bundle / "Makefile").read_text()
    assert "-DDND_SELECTIVE_RUNTIME" not in makefile and "-lfat" in makefile
    assert (bundle / "source/model_ufbx.c").is_file()
    extension = bundle / "source/custom.c"
    extension.write_text("int custom(void) { return 1; }")
    run(*command)
    makefile = (bundle / "Makefile").read_text()
    skipped = next(line for line in makefile.splitlines() if line.startswith("SKIP_SOURCES :="))
    assert "source/model_ufbx.c" in skipped and "source/audio.c" not in skipped
    assert extension.is_file() and "source/custom.c" not in skipped

    slim = directory / "slim"
    command = ("dotnet", COMPILER, "--bundle", assemblies / "TestRenderState.dll", slim, "--no-telemetry")
    run(*command)
    assert "-DDND_NO_TELEMETRY" in (slim / "Makefile").read_text()
    assert "dnd_graphics_frame_reuse(" in (slim / "source/generated_program.c").read_text()
    assert (slim / "source/console_overlay.c").is_file()
    for module in ("performance", "debug_heartbeat", "debug_automation", "asset_corpus"):
        assert not (slim / f"source/{module}.c").is_file()
    for invalid in (
        (*command, "--native-features", "full"),
        ("dotnet", COMPILER, "--bundle", assemblies / "TestRenderStats.dll", slim, "--no-telemetry"),
    ):
        error = subprocess.run(invalid, cwd=ROOT, timeout=180, capture_output=True, text=True)
        assert error.returncode and "--no-telemetry conflicts" in error.stderr


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temporary:
        main(Path(temporary))
