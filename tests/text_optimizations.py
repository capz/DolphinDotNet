#!/usr/bin/env python3
"""Exercise production text conversion and async accumulation through native AOT."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[1]

def run(*args,env=None):
    print("+"," ".join(map(str,args)),flush=True)
    subprocess.run(list(map(str,args)),cwd=ROOT,check=True,env=env)

def main():
    dotnet=os.environ.get("DOTNET","dotnet")
    run(dotnet,"build","tools/DolphinDotNet.Compiler","-c","Release","-v","quiet","-p:NuGetAudit=false")
    run(dotnet,"build","tests/TextAllocationSmoke","-c","Release","-v","quiet","-p:NuGetAudit=false")
    run(dotnet,"run","--project","tests/TextAllocationTests","-c","Release","-p:NuGetAudit=false")
    compiler=ROOT/"tools/DolphinDotNet.Compiler/bin/Release/net8.0/DolphinDotNet.Compiler.dll"
    assembly=ROOT/"tests/TextAllocationSmoke/bin/Release/net8.0/TextAllocationSmoke.dll"
    with tempfile.TemporaryDirectory(prefix="dnd-text-optimizations-") as folder:
        work=Path(folder);generated=work/"managed.c"
        run(dotnet,compiler,"--aot",assembly,generated)
        dead_strip="-Wl,-dead_strip" if sys.platform=="darwin" else "-Wl,--gc-sections"
        for optimization in (["-O2"],["-O3","-flto","-fno-strict-aliasing"]):
            native=work/"conversion"
            run(os.environ.get("CC","cc"),"-std=c11","-Wall","-Wextra","-Werror","-Iinclude",
                *optimization,"tests/text_conversion_test.c","source/managed_runtime.c","-o",native)
            run(native)
            aot=work/"text-smoke"
            run(os.environ.get("CC","cc"),"-pthread","-std=c11","-Wall","-Wextra","-Werror",
                "-Wno-unused-function","-ffunction-sections","-fdata-sections","-Iinclude",*optimization,
                generated,"tests/text_allocation_host.c","source/managed_runtime.c","source/async_runtime.c",
                "source/numeric.c","source/text.c",dead_strip,"-lm","-o",aot)
            env=dict(os.environ,DND_ASYNC_MANUAL="1")
            run(aot,env=env);run(aot,"--gc-stress",env=env)

if __name__=="__main__":main()
