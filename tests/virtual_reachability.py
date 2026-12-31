"""Verify sparse virtual dispatch and optional async startup in generated programs."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
COMPILER = ROOT / "tools/DolphinDotNet.Compiler/bin/Release/net8.0/DolphinDotNet.Compiler.dll"
PROJECT = ROOT / "tests/VirtualReachabilitySmoke"


def run(*args):
    subprocess.run(args, cwd=ROOT, check=True, timeout=180)


def check(directory, asynchronous):
    run("dotnet", "build", PROJECT, "-c", "Release", f"-p:ExerciseAsync={str(asynchronous).lower()}")
    assembly = PROJECT / "bin/Release/net8.0/VirtualReachabilitySmoke.dll"
    binary = directory / ("async" if asynchronous else "sync")
    generated = binary.with_suffix(".c")
    run("dotnet", COMPILER, "--aot", assembly, generated)
    program = generated.read_text()
    if "Base_Unused" in program or "Derived_Unused" in program:
        raise AssertionError("Unused virtual bodies were emitted")
    if ("dnd_async_start(" in program) != asynchronous:
        raise AssertionError(f"Incorrect scheduler selection for {binary.name}")
    if not asynchronous and ("Stream_ReadAsync" in program or "PumpNativeTransfers" in program):
        raise AssertionError("Synchronous code retained asynchronous stream or ARAM helpers")
    run("cc", "-std=c11", "-pthread", "-O1", "-Iinclude", generated, "tests/aram_host.c",
        "source/managed_runtime.c", "source/async_runtime.c", "source/aram.c",
        "source/numeric.c", "source/text.c", "-lm", "-o", binary)
    run(binary, "--gc-stress")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temporary:
        check(Path(temporary), False)
        check(Path(temporary), True)
