"""Cross-platform integration tests for the real driver and MSBuild SDK.

The probe records launch arguments; actual DOL compilation/boot stays in the
GameCube CI job. No installed Dolphin, Docker daemon or console SDK is required.
"""
import json
import configparser
import os
from pathlib import Path
import shutil
import shlex
import signal
import stat
import subprocess
import sys
import tempfile
import time
from xml.sax.saxutils import escape
import xml.etree.ElementTree as ET

root = Path(__file__).resolve().parents[1]
driver = root / "tools/DolphinDotNet.Build/bin/Debug/net8.0/DolphinDotNet.Build.dll"
probe_output = root / "tests/DolphinLaunchProbe/bin/Debug/net8.0"
dotnet = shutil.which("dotnet")
assert dotnet and driver.exists()

# Framework-owned fixture exercises native build MSBuild contracts and run
# argument handling; no sample repository, run configuration or source checkout.
fixture = root / 'tests/HelloGameCube/HelloGameCube.csproj'
assert fixture.is_file()
primary_launches = []
play_launches = []
for configuration in ('Debug', 'Release'):
    result = subprocess.run([dotnet, 'msbuild', str(fixture),
                             '-p:Configuration=' + configuration,
                             '-getProperty:DndDebugSymbols,Optimize,DebugType,RunArguments,TargetDir'],
                            capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stdout + result.stderr
    properties = json.loads(result.stdout)['Properties']
    assert properties['DndDebugSymbols'] == str(configuration == 'Debug').lower(), properties
    assert properties['Optimize'] == str(configuration == 'Release').lower(), properties
    launch = properties['RunArguments'].replace(properties['TargetDir'], '$(TargetDir)')
    if configuration == 'Debug':
        assert properties['DebugType'] == 'portable', properties
        assert '--gdb-port 2166' in launch, properties
        primary_launches.append(('framework Debug fixture', launch))
    else:
        assert '--gdb-port' not in launch, properties
        play_launches.append(('framework Release fixture', launch))

def call(*args, env=None, expected=0):
    result = subprocess.run([dotnet, str(driver), *map(str, args)], env=env,
                            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    assert result.returncode == expected, result.stdout
    return result.stdout


with tempfile.TemporaryDirectory(prefix="dnd workflow & ") as temp:
    # Windows runners may supply an 8.3 TEMP path (RUNNER~1). The driver's
    # Path.GetFullPath expands it for the Dolphin user directory. Compare the
    # same canonical path for both ordinary and debugger launch assertions.
    work = Path(temp).resolve()
    probe_dir = work / "tools with spaces"
    shutil.copytree(probe_output, probe_dir)
    probe = probe_dir / ("DolphinLaunchProbe.exe" if os.name == "nt" else "DolphinLaunchProbe")
    assert probe.exists()
    dol = work / "Pong & sample.dol"
    dol.write_bytes(bytes(256))  # The launcher test does not execute console code.
    config = work / "run config.json"
    user = work / "user settings"
    capture = work / "capture.json"
    env = {**os.environ, "DND_PROBE_OUTPUT": str(capture)}
    env.pop("DOLPHIN_PATH", None)
    config.write_text(json.dumps({"Dol": str(dol), "Dolphin": str(probe), "UserDirectory": str(user)}))
    call("run", "--config", config, env=env)
    actual = json.loads(capture.read_text())["Arguments"]
    expected = ["--user", str(user), "--exec", str(dol)]
    assert actual == expected, (actual, expected)
    ini = user / "Config/Dolphin.ini"
    assert "SIDevice1 = 6" in ini.read_text()
    ini.write_text("[Core]\nSIDevice1 = 0\n")
    call("run", "--config", config, env={**env, "DND_PROBE_EXIT": "17"}, expected=17)
    assert "SIDevice1 = 0" in ini.read_text()  # Never overwrite personal settings.
    # Execute each primary Rider profile's resolved command, not just a hand-
    # written --gdb-port invocation. This catches the original configuration
    # still launching the ordinary profile after adding a new debug alias.
    profile_output = work / 'resolved Rider output'
    profile_output.mkdir()
    for suffix in ('.dll', '.deps.json', '.runtimeconfig.json'):
        shutil.copy2(driver.parent / ('DolphinDotNet.Build' + suffix), profile_output)
    (profile_output / 'dolphin-run.json').write_text(config.read_text())
    for sample, template in primary_launches:
        resolved = template.replace('$(TargetDir)', str(profile_output) + os.sep)
        result = subprocess.run([dotnet, *shlex.split(resolved)], env=env,
                                capture_output=True, text=True, timeout=30)
        assert result.returncode == 0, (sample, result.stdout, result.stderr)
        assert '127.0.0.1:2166' in result.stdout, (sample, result.stdout)
        assert json.loads(capture.read_text())['Arguments'][1] == str(user / 'rider-debug'), sample
        assert 'GDBPort = 2166' in (user / 'rider-debug/Config/Dolphin.ini').read_text(), sample
    for sample, template in play_launches:
        resolved = template.replace('$(TargetDir)', str(profile_output) + os.sep)
        result = subprocess.run([dotnet, *shlex.split(resolved)], env=env,
                                capture_output=True, text=True, timeout=30)
        assert result.returncode == 0, (sample, result.stdout, result.stderr)
        assert 'wait for Rider' not in result.stdout, (sample, result.stdout)
        assert json.loads(capture.read_text())['Arguments'][1] == str(user), sample
    # Start the following isolation checks from a fresh debugger profile.
    shutil.rmtree(user / 'rider-debug')
    # Opt-in GDB launch creates the actual settings file under the configured
    # user path, and leaves ordinary launches and their controller settings alone.
    ini.write_text('[Core]\nSIDevice1 = 0\nCPUCore = 1\nCPUThread = True\n'
                   '[General]\nGDBPort = 0\n[Interface]\nThemeName = KeepMe\n')
    original_ini = ini.read_bytes()
    controller = user / 'Config/GCPadNew.ini'
    controller.write_text('[GCPad1]\nDevice = test keyboard\n')
    output = call('run', '--config', config, '--gdb-port', '2166', env=env)
    debug_user = user / 'rider-debug'
    debug_ini = debug_user / 'Config/Dolphin.ini'
    assert str(debug_ini) in output and '127.0.0.1:2166' in output
    assert json.loads(capture.read_text())['Arguments'] == ['--user', str(debug_user), '--exec', str(dol)]
    settings = configparser.ConfigParser()
    settings.read(debug_ini)
    assert settings['General']['GDBPort'] == '2166'
    assert settings['Core']['CPUCore'] == '0' and settings['Core']['CPUThread'] == 'False'
    assert settings['Interface']['DebugModeEnabled'] == 'True'
    assert settings['Interface']['ThemeName'] == 'KeepMe' and settings['Core']['SIDevice1'] == '0'
    assert ini.read_bytes() == original_ini
    assert (debug_user / 'Config/GCPadNew.ini').read_bytes() == controller.read_bytes()
    # Debug controller changes survive subsequent debug runs and port changes.
    (debug_user / 'Config/GCPadNew.ini').write_text('[GCPad1]\nDevice = debug keyboard\n')
    call('run', '--config', config, '--gdb-port', '2170', env=env)
    assert debug_ini.read_text().count('GDBPort =') == 1 and 'GDBPort = 2170' in debug_ini.read_text()
    assert 'debug keyboard' in (debug_user / 'Config/GCPadNew.ini').read_text()
    call('run', '--config', config, env=env)
    assert json.loads(capture.read_text())['Arguments'][1] == str(user)
    assert ini.read_bytes() == original_ini
    for port in ('0', '-1', '65536', 'invalid'):
        capture.unlink(missing_ok=True)
        output = call('run', '--config', config, '--gdb-port', port, env=env, expected=1)
        assert 'between 1 and 65535' in output and not capture.exists()
    fresh_user = work / 'custom profile without an ini'
    fresh_config = work / 'fresh.json'
    fresh_config.write_text(json.dumps({'Dol': str(dol), 'Dolphin': str(probe), 'UserDirectory': str(fresh_user)}))
    call('run', '--config', fresh_config, '--gdb-port', '2166', env=env)
    assert 'SIDevice1 = 6' in (fresh_user / 'rider-debug/Config/Dolphin.ini').read_text()
    assert not (fresh_user / 'Config/Dolphin.ini').exists()
    capture.unlink()
    output = call("run", "--config", config, "--dolphin", work / "missing", env=env, expected=1)
    assert "DND001" in output and not capture.exists()
    config.write_text(json.dumps({"Dol": str(dol), "Dolphin": "", "UserDirectory": str(user)}))
    call("run", "--config", config, env={**env, "DOLPHIN_PATH": str(probe)})
    # Missing output must never invoke the emulator, even if a profile exists.
    capture.unlink()
    dol.unlink()
    output = call("run", "--config", config, env=env, expected=1)
    assert "Build the project" in output and not capture.exists()
    dol.write_bytes(bytes(256))
    if os.name != "nt":
        # Graceful console cancellation kills only the child process we launched.
        process = subprocess.Popen([dotnet, str(driver), "run", "--config", str(config)],
                                   env={**env, "DOLPHIN_PATH": str(probe), "DND_PROBE_WAIT": "true"},
                                   stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        try:
            deadline = time.monotonic() + 10
            pid = None
            while time.monotonic() < deadline:
                try:
                    pid = json.loads(capture.read_text())["Pid"]
                    break
                except (FileNotFoundError, json.JSONDecodeError):
                    time.sleep(.05)
            assert pid is not None, "Probe did not launch"
            process.send_signal(signal.SIGINT)
            process.wait(timeout=10)
            try:
                os.kill(pid, 0)
                raise AssertionError("Dolphin child survived cancellation")
            except ProcessLookupError:
                pass
        finally:
            if process.poll() is None:
                process.kill()
                process.wait()
    output = call("doctor", "--backend", "Invalid", expected=1)
    assert "Auto, Native or Docker" in output
    # Preflight failure removes stale artifacts rather than publishing old code.
    assembly = work / "input.dll"
    assembly.write_bytes(b"unused")
    elf = work / "Pong.elf"
    elf.write_bytes(b"old output")
    debug_map = work / "Pong.dnd-debug.json"
    debug_map.write_text('{"stale": true}')
    report = elf.with_suffix(".dnd-report.txt")
    report.write_text("stale report")
    output = call("build", "--assembly", assembly, "--compiler", assembly,
                  "--native-directory", work / "obj/native", "--dol", dol, "--elf", elf,
                  "--run-config", config, "--backend", "Invalid", expected=1)
    assert not dol.exists() and not elf.exists() and not config.exists() and not debug_map.exists()
    assert not report.exists()
    output = call("build", "--assembly", assembly, "--compiler", assembly,
                  "--native-directory", work / "fresh/native", "--dol", work / "fresh/Pong.dol",
                  "--elf", work / "fresh/Pong.elf", "--run-config", work / "fresh/run.json",
                  "--backend", "Invalid", expected=1)
    assert "DndBuildBackend must be" in output
    # Real driver + fake compiler/container: read-only Git metadata must be
    # removed, and failed cleanup must retain ownership for the next attempt.
    tool_dir = work / "fake toolchain"
    shutil.copytree(probe_output, tool_dir)
    tool_app = tool_dir / ("DolphinLaunchProbe.exe" if os.name == "nt" else "DolphinLaunchProbe")
    docker = tool_dir / ("docker.exe" if os.name == "nt" else "docker")
    shutil.copy2(tool_app, docker)
    if os.name == "nt":
        (tool_dir / "docker").write_text("#!/bin/sh\nexit 99\n")
        # Even an earlier PATH directory containing only a shell script is ignored.
        shims = work / "shell shims"
        shims.mkdir()
        (shims / "docker").write_text("#!/bin/sh\nexit 99\n")
    else:
        shims = tool_dir
    tool_env = {**env, "DND_PROBE_TOOLCHAIN": "true",
                "PATH": os.pathsep.join((str(shims), str(tool_dir), os.environ.get("PATH", "")))}
    native = work / "obj/native"
    native.mkdir(parents=True)
    marker = native / ".dnd-build-directory"
    marker.write_text("DolphinDotNet generated build directory\n")
    git_metadata = native / "dependency/.git/objects/info"
    git_metadata.mkdir(parents=True)
    chain = git_metadata / "commit-graph-chain"
    chain.write_text("old Git metadata")
    chain.chmod(stat.S_IREAD)
    if os.name != "nt":
        outside = work / "outside native"
        outside.mkdir()
        (outside / "keep.txt").write_text("external")
        (native / "linked dependency").symlink_to(outside, target_is_directory=True)
    build_args = ("build", "--assembly", assembly, "--compiler", tool_dir / "DolphinLaunchProbe.dll",
                  "--native-directory", native, "--dol", dol, "--elf", elf,
                  "--run-config", config, "--backend", "Docker", "--debug-symbols", "true")
    for invalid_heap in ('0','65535','131072','16777217','1048577','oops','1;echo injected'):
        output=call(*build_args,'--managed-heap-bytes',invalid_heap,env=tool_env,expected=1)
        assert 'aligned to 32 bytes' in output, output
    heap_capture=work/'native-arguments.json'
    bundle_capture = work / "compiler-arguments.json"
    extension = work / "main.c"
    header = work / "extension.h"
    extension.write_text('#include "extension.h"\nint extension(void) { return VALUE; }\n')
    header.write_text("#define VALUE 42\n")
    output = call(*build_args, '--managed-heap-bytes', '1048576', '--native-features', 'storage,aram',
                  '--native-sources', f'{extension}|{header}',
                  env={**tool_env, 'DND_PROBE_NATIVE_OUTPUT': str(heap_capture),
                       'DND_PROBE_BUNDLE_OUTPUT': str(bundle_capture)})
    assert report.read_bytes() == b'probe build report\n' and str(report) in output
    compiler_args = json.loads(bundle_capture.read_text())
    assert compiler_args[compiler_args.index('--native-features') + 1] == 'storage,aram'
    assert (native / 'source/main.c').read_text() == '/* runtime */'
    assert (native / 'source/dnd_extension_main.c').read_bytes() == extension.read_bytes()
    assert (native / 'source/extension.h').read_bytes() == header.read_bytes()
    assert json.loads(heap_capture.read_text())[-1]=='make -j2 DND_MANAGED_HEAP_BYTES=1048576 DND_MODEL_PACKAGE_COMPACTION=0'
    mode_capture=heap_capture.with_name('model-compaction.json')
    call(*build_args,'--model-package-compaction','true',env={**tool_env,'DND_PROBE_NATIVE_OUTPUT':str(mode_capture)})
    assert json.loads(mode_capture.read_text())[-1]=='make -j2 DND_MODEL_PACKAGE_COMPACTION=1'
    output=call(*build_args,'--model-package-compaction','maybe',env=tool_env,expected=1)
    assert '--model-package-compaction must be true or false' in output
    assert not git_metadata.exists() and marker.exists()
    if os.name != "nt":
        assert (outside / "keep.txt").read_text() == "external"
    assert dol.exists() and elf.exists() and debug_map.exists()
    assert (work / "Pong.dnd-addresses.json").exists()

    locked = native / "locked"
    locked.mkdir()
    locked_file = locked / "commit-graph-chain"
    locked_file.write_text("locked metadata")
    if os.name == "nt":
        import ctypes
        from ctypes import wintypes
        create = ctypes.windll.kernel32.CreateFileW
        create.argtypes = (wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
                           wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE)
        create.restype = wintypes.HANDLE
        close = ctypes.windll.kernel32.CloseHandle
        close.argtypes = (wintypes.HANDLE,)
        handle = create(str(locked_file), 0x80000000, 1, None, 3, 0, None)
        assert handle != wintypes.HANDLE(-1).value
        try:
            call(*build_args, env=tool_env, expected=1)
            assert marker.exists() and locked_file.exists()
        finally:
            close(handle)
    elif os.geteuid() != 0:
        locked.chmod(0o500)
        try:
            call(*build_args, env=tool_env, expected=1)
            assert marker.exists() and locked_file.exists()
        finally:
            locked.chmod(0o700)
    call(*build_args, env=tool_env)
    assert marker.exists() and not locked.exists(), "Cleanup must be retryable"
    assert not (native / 'source/dnd_extension_main.c').exists()
    assert not (native / 'source/extension.h').exists()
    assert extension.exists() and header.exists()
    # Preserve the guard against deleting arbitrary, unowned directories.
    marker.unlink()
    sentinel = native / "keep.txt"
    sentinel.write_text("not owned")
    output = call(*build_args, env=tool_env, expected=1)
    assert "unowned native work directory" in output and sentinel.exists()
    assert not report.exists()
    # Explicit SDK imports also work outside the repository and with spaces/&.
    project = work / "app"
    project.mkdir()
    sdk = root / "sdk/DolphinDotNet.Sdk/Sdk"
    (project / "Program.cs").write_text("return 0;\n")
    (project / "Test.csproj").write_text(
        '<Project><Import Project="' + escape(str(sdk / "Sdk.props"), {'"': '&quot;'}) + '" />'
        '<Import Project="' + escape(str(sdk / "Sdk.targets"), {'"': '&quot;'}) + '" />'
        '<Target Name="TestCompilerDiagnostic"><ItemGroup><DiagnosticArgs Include="' +
        escape(str(root / 'tools/DolphinDotNet.Compiler/bin/Debug/net8.0/DolphinDotNet.Compiler.dll'), {'"': '&quot;'}) +
        ';--aot;missing.dll;output.c" /></ItemGroup><DndRunTool Tool="dotnet" Arguments="@(DiagnosticArgs)" /></Target></Project>')
    # Debugger targets retain named locals; Release's normal optimization policy
    # must remain intact even when an old configuration has debug flags set.
    for configuration, expected_optimize in (("Debug", "false"), ("Release", "true")):
        result = subprocess.run([dotnet, "msbuild", str(project / "Test.csproj"),
                                 "-getProperty:Optimize", "-p:Configuration=" + configuration,
                                 "-p:DndDebugSymbols=true"], text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=30)
        assert result.returncode == 0 and result.stdout.strip() == expected_optimize, result.stdout
    # A normal IDE Debug build emits the Rider maps without extra CLI flags;
    # explicit opt-out and Release defaults remain available.
    for configuration, override, expected_symbols in (
            ("Debug", None, "true"), ("Release", None, "false"), ("Debug", "false", "false")):
        command = [dotnet, "msbuild", str(project / "Test.csproj"),
                   "-getProperty:DndDebugSymbols", "-p:Configuration=" + configuration]
        if override is not None:
            command.append("-p:DndDebugSymbols=" + override)
        result = subprocess.run(command, text=True, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, timeout=30)
        assert result.returncode == 0 and result.stdout.strip() == expected_symbols, result.stdout
    result = subprocess.run([dotnet, "build", str(project / "Test.csproj"), "-p:DndBuildBackend=Invalid"],
                            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180)
    assert result.returncode != 0 and "DndBuildBackend must be" in result.stdout, result.stdout
    assert "DND001" in result.stdout, result.stdout
    # A packaged compiler from a Windows checkout may contain CRLF scripts.
    # Bundle generation must make them runnable by Bash inside Linux Docker,
    # including for existing checkouts that predate the .gitattributes rule.
    packaged_compiler = work / "compiler with CRLF"
    shutil.copytree(root / "tools/DolphinDotNet.Compiler/bin/Debug/net8.0", packaged_compiler)
    shell = packaged_compiler / "native/scripts/build_exi_overlay.sh"
    shell_lf = shell.read_text().replace('\r\n', '\n')
    shell.write_bytes(shell_lf.replace('\n', '\r\n').encode())
    assert b'\r\n' in shell.read_bytes()
    bundle = work / "CRLF bundle"
    result = subprocess.run([dotnet, str(packaged_compiler / "DolphinDotNet.Compiler.dll"),
                             "--bundle", str(project / "bin/Debug/net8.0/Test.dll"), str(bundle),
                             "--native-features", "storage"],
                            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    assert result.returncode == 0, result.stdout
    emitted_shell = (bundle / "scripts/build_exi_overlay.sh").read_bytes()
    assert emitted_shell == shell_lf.encode() and b'\r' not in emitted_shell
    for path in ('scripts/verify_video_source.py', 'vendor/libogc2/video.c',
                 'scripts/build_fat_overlay.py', 'scripts/prepare_fat_overlay.py'):
        original = packaged_compiler / 'native' / path
        expected = original.read_text().encode() if path.startswith('scripts/') else original.read_bytes()
        assert (bundle / path).read_bytes() == expected
        assert path in (bundle / 'Makefile').read_text()
    if os.name != "nt":
        header = b'\n'.join(emitted_shell.split(b'\n')[:2]).decode()
        result = subprocess.run(['bash', '-c', header], capture_output=True, text=True, timeout=10)
        assert result.returncode == 0, result.stderr
    result = subprocess.run([dotnet, "msbuild", str(project / "Test.csproj"), "-t:TestCompilerDiagnostic"],
                            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    assert result.returncode != 0 and "DND002" in result.stdout and "missing.dll" in result.stdout, result.stdout
    if os.name == "nt":
        # Visual Studio uses full-framework MSBuild, including the task's
        # quoted-Arguments fallback (dotnet MSBuild uses ArgumentList).
        vswhere = Path(os.environ["ProgramFiles(x86)"]) / "Microsoft Visual Studio/Installer/vswhere.exe"
        found = subprocess.check_output([str(vswhere), "-latest", "-requires", "Microsoft.Component.MSBuild",
                                         "-find", r"MSBuild\**\Bin\MSBuild.exe"], text=True).splitlines()
        assert found, "Visual Studio MSBuild not found on Windows CI runner"
        result = subprocess.run([found[0], str(project / "Test.csproj"), "-restore", "-p:DndBuildBackend=Invalid"],
                                text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=180)
        assert result.returncode != 0 and "DND001" in result.stdout and "DndBuildBackend must be" in result.stdout, result.stdout
    result = subprocess.run([dotnet, "msbuild", str(project / "Test.csproj"), "-t:BuildDol",
                             "-p:DesignTimeBuild=true", "-p:DndBuildBackend=Invalid"],
                            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    assert result.returncode == 0, result.stdout

print("IDE workflow: launch paths, exit codes, cancellation, settings, stale artifacts, MSBuild diagnostics and design-time guard passed")
