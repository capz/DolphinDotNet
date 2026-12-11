#!/usr/bin/env python3
"""Execute model loader, production GX recording and AOT/ARAM host acceptance.

Allocation instrumentation uses separate translation units so Apple's linker
needs no GNU --wrap support. The ordinary GNU wrapper build remains supported.
"""
import os
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]


def run(*args, automatic=False):
    print("+", " ".join(map(str, args)), flush=True)
    environment={**os.environ}
    if automatic: environment.pop("DND_ASYNC_MANUAL",None)
    else: environment["DND_ASYNC_MANUAL"]="1"
    subprocess.run([str(arg) for arg in args], cwd=ROOT, check=True, timeout=600,
                   env=environment)


def main(fixtures):
    fixtures = Path(fixtures).resolve()
    work = fixtures / "native-checks"
    work.mkdir(parents=True, exist_ok=True)
    cc = os.environ.get("CC", "cc")
    flags = ["-pthread", "-O1", "-g", "-std=c11", "-Wall", "-Wextra", "-Werror", "-Iinclude"]
    dead_strip = "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections"
    common = ["source/managed_runtime.c", "source/async_runtime.c"]
    model = sorted(str(p.relative_to(ROOT)) for p in (ROOT / "source").glob("model*.c"))
    runtime = common + ["source/storage.c", "source/contiguous_write.c", "source/file_optimize.c","source/verified_copy.c","source/aram.c","source/timing.c"] + model + [
        "source/graphics_device.c", "source/draw_resources.c", "source/graphics_gx.c", "source/performance.c"]
    skin = work / "model-skin-workspace"
    run(cc, *flags, "-ffunction-sections", "-fdata-sections", "tests/model_skin_workspace_test.c",
        "source/model.c", "source/model_animation.c", dead_strip, "-lm", "-o", skin)
    run(skin)
    bounded_skin = work / "model-skin-residency"
    bounded_animation = work / "model-skin-residency-animation.o"
    run(cc, *flags, "-DDND_GAMECUBE_STORAGE", "-Itests/model_skin_sdk",
        "-ffunction-sections", "-fdata-sections", "-c", "source/model_animation.c",
        "-o", bounded_animation)
    run(cc, *flags, "-ffunction-sections", "-fdata-sections", "tests/model_skin_residency_test.c",
        "source/model.c", bounded_animation, dead_strip, "-lm", "-o", bounded_skin)
    run(bounded_skin)
    for compaction in (0, 1):
        residency = work / f"model-residency-{compaction}"
        residency_model = work / f"residency-model-{compaction}.o"
        residency_flags = [f"-DDND_MODEL_PACKAGE_COMPACTION={compaction}",
                           "-ffunction-sections", "-fdata-sections"]
        run(cc, *flags, *residency_flags, "-Daligned_alloc=dnd_test_model_aligned_alloc",
            "-Dfree=dnd_test_model_free", "-c", "source/model.c", "-o", residency_model)
        run(cc, *flags, *residency_flags, "-DDND_TEST_TRACK_MODEL_PEAK",
            "tests/model_residency_test.c", residency_model, "source/model_animation.c",
            "source/aram.c", "source/verified_copy.c", dead_strip, "-lm", "-o", residency)
        run(residency, fixtures)
    inflate = work / "model-inflate"
    run(cc, *flags, "tests/model_inflate_test.c", "source/model_ufbx.c", "-lm", "-o", inflate)
    run(inflate)
    native = work / "model-native"
    run(cc, *flags, "tests/model_test.c", *runtime, "-lm", "-o", native)
    run(native, fixtures)

    # Compile the recording fixture normally, and redirect allocations only in
    # production translation units. Its __real_* calls still reach libc.
    gxflags = flags + ["-DDND_MODEL_GX_TEST", "-Itests/model_effect_sdk",
                       "-ffunction-sections", "-fdata-sections"]
    fixture = work / "recording.o"
    run(cc, *gxflags, "-DDND_MODEL_ALLOC_COMPILE_TEST", "-c", "tests/model_effect_test.c", "-o", fixture)
    objects = [fixture]
    for source in common + ["source/model.c", "source/model_animation.c", "source/model_graphics.c",
                            "source/graphics_device.c", "source/draw_resources.c", "source/performance.c"]:
        obj = work / (Path(source).stem + ".o")
        run(cc, *gxflags, "-Dmalloc=__wrap_malloc", "-Dcalloc=__wrap_calloc",
            "-Drealloc=__wrap_realloc", "-Daligned_alloc=__wrap_aligned_alloc",
            "-c", source, "-o", obj)
        objects.append(obj)
    recording = work / "model-recording"
    run(cc, *flags, *objects, dead_strip, "-lm", "-o", recording)
    run(recording)

    # Independently generated J3D1/MAT1: source ownership, bounds and actual GX state.
    system_fixture=work / "system-model.bmd"
    run(sys.executable,"tests/generate_system_model_fixture.py",system_fixture)
    system_recording=work / "system-model-recording"
    run(cc,*gxflags,"tests/system_model_gx_test.c","source/model_source.c",
        "source/model.c","source/model_animation.c","source/model_transform.c",
        "source/model_graphics.c",*common,"source/storage.c","source/contiguous_write.c",
        "source/file_optimize.c","source/verified_copy.c","source/graphics_device.c","source/draw_resources.c",
        "source/performance.c",dead_strip,"-lm","-o",system_recording)
    run(system_recording,system_fixture)

    run("dotnet", "build", "tools/DolphinDotNet.Compiler", "-c", "Release", "-p:DndBuildNative=false")
    # A packaged-only consumer must neither emit source importer calls nor
    # retain their native parsers after the linker's ordinary dead stripping.
    run("dotnet", "build", "tests/ModelDnmdSmoke", "-c", "Release", "-p:DndBuildNative=false")
    compiler = ROOT / "tools/DolphinDotNet.Compiler/bin/Release/net8.0/DolphinDotNet.Compiler.dll"
    dnmd_generated = work / "model-dnmd-smoke.c"
    run("dotnet", compiler, "--aot", "tests/ModelDnmdSmoke/bin/Release/net8.0/ModelDnmdSmoke.dll", dnmd_generated)
    source_entry = re.compile(r"\bdnd_model_begin_(?:scene|glb|pso|fzero|format|pso_episode3)\s*\(")
    assert not source_entry.search(dnmd_generated.read_text()), "DNMD-only AOT retained source import dispatch"
    dnmd = work / "model-dnmd-smoke"
    dnmd_object = work / "model-dnmd-smoke-generated.o"
    run(cc, *flags, "-Wno-unused-function", "-ffunction-sections", "-fdata-sections",
        "-c", dnmd_generated, "-o", dnmd_object)
    run(cc, *flags, "-ffunction-sections", "-fdata-sections",
        dnmd_object, "tests/model_host.c", "source/text.c", "source/numeric.c",
        *runtime, dead_strip, "-lm", "-o", dnmd)
    symbols = subprocess.check_output(["nm", str(dnmd)], text=True)
    assert not re.search(r"\b_?(?:ufbx\w*|cgltf\w*|dnd_model_begin_(?:scene|glb|pso|fzero|format)\w*)\b", symbols), "DNMD-only native image retained source parsers"
    run(dnmd, fixtures)
    run(dnmd, fixtures, "--gc-stress")
    run("dotnet", "build", "tests/ModelSmoke", "-c", "Release", "-p:DndBuildNative=false")
    generated = work / "model-smoke.c"
    compiler = ROOT / "tools/DolphinDotNet.Compiler/bin/Release/net8.0/DolphinDotNet.Compiler.dll"
    run("dotnet", compiler, "--aot", "tests/ModelSmoke/bin/Release/net8.0/ModelSmoke.dll", generated)
    smoke = work / "model-smoke"
    # AOT emits shared static inline helpers that this entry point may not use.
    # Clang diagnoses those even at -O1. Keep the exception confined to generated
    # code; every runtime and host source still compiles with strict warnings.
    generated_object = work / "model-smoke-generated.o"
    run(cc, *flags, "-Wno-unused-function", "-c", generated, "-o", generated_object)
    run(cc, *flags, generated_object, "tests/model_host.c", "source/text.c", "source/numeric.c",
        *runtime, "-lm", "-o", smoke)
    run(smoke, fixtures)
    # Smoke mutates cache/stream fixtures; regenerate before the GC-stress run.
    run("dotnet", "run", "--project", "tests/ModelAssetTests", "-c", "Release", "--", fixtures)
    run(smoke, fixtures, "--gc-stress")
    # Exercise automatic periodic model progress and its background DMA driver,
    # including GC handoffs. ModelSmoke only deletes this one source package.
    for arguments in ((),("--gc-stress",)):
        run(sys.executable,"-c","import shutil,sys; shutil.copyfile(sys.argv[1],sys.argv[2])",
            fixtures/"sd"/"animated.dndmodel",fixtures/"sd"/"cache.dndmodel")
        run(smoke, fixtures, *arguments, automatic=True)


if __name__ == "__main__":
    main(sys.argv[1])
