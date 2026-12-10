# Runtime and asset performance improvements

This implements the six ranked findings and seven additional candidates from the
performance audit of `9dcc4b6`. Host timings characterize the algorithms; they are
not GameCube timings or FPS claims. Allocation counts use the .NET 8 host CLR
unless identified as native allocations or operation counts.

| Area | Result |
| --- | --- |
| Dead GC roots | Two sequential 700,000-byte arrays now fit in a 1 MiB native heap under GC stress. Dead scalar temporary/local roots are cleared after their final use. |
| Managed allocation | New blocks use bump allocation; first-fit reuse visits free blocks only. Existing heap/object headers retain their sizes. The 4,000-node host allocation probe changed from about 34 ms to 0.03 ms. |
| GC marking | An intrusive worklist replaces repeated heap-wide marking passes without native allocation or recursion. The 4,000-node reverse-chain probe changed from about 24 ms to 0.04 ms. |
| BTI loading | Metadata parsing allocates no pixels. Native tiles copy directly; indexed mips decode into the final tiled package. Managed preparation for 1024² CMPR changed from 8,913,096 B to 524,344 B, and 128² CI8 from 278,888 B to 65,592 B. |
| Model batch sorting | Reuses the instance pointers resolved during preflight. The 4,096-mesh opaque fixture changed from 11,142,615 instance-slot probes to 8,256, with unchanged ordering and GX recordings. |
| Virtual reachability | Uncalled class virtual bodies no longer pull in unrelated services. A minimal synchronous MemoryStream probe changed from 99 methods / 29 types to 12 / 4 and no longer starts the GameCube async thread, avoiding its 64 KiB stack request. |
| Card record writes | One verification buffer is reused across all pages in a write. A 64 KiB write changed from 75,632 B to 18,120 B of host allocation; all pages still receive complete readback verification. |
| Geometry upload | Geometry2D submits the used prefix of its reusable vertex array directly. This removes a 24-byte-per-vertex managed copy; native meshes still own independent storage. |
| Text conversion | Encode/decode writes into exact managed outputs. Converting 65,536 ASCII characters no longer requests the former 262,145-byte native encoding buffer or 131,074-byte decoding buffer. Counts and destination/char-array encoding overloads also avoid intermediate outputs. |
| Async text reads | Reuses a growing character buffer and creates the result string once, with at most 1,024 characters processed per scheduler callback. |
| AssetStream | Default native reads reserve neither the legacy 8 KiB managed workspace nor its extra file handle. Legacy mode initializes them on first admission and remains selectable between requests. |
| Model texture ownership | Resident packages can omit pixels already owned by the shared texture cache. Snapshot reads reconstruct the original byte sequence, including sliced ARAM transfer and restore. |
| Animation updates | Unchanged evaluated poses reuse their skin output. Completed clips, zero playback speed and whole-period loops avoid redundant evaluation while fades, overrides, seeks and residency rebuilds still progress. |

Preallocated `MemoryStream.WriteByte` also writes directly into its backing array
and no longer allocates a one-byte array per call.

## Lifetime and compatibility constraints

Reference liveness deliberately retains conservative roots for exception regions,
debugger-visible locals, address-taken storage, managed interior pointers,
reference-containing aggregates, pointer-producing calls and unknown IR. Incoming
argument roots retain their previous lifetime. The change reduces false heap
retention; it does not shrink the shadow-stack arrays. Interface dispatch maps
remain complete, and class slot numbers are unchanged.

Value-type receivers use managed-pointer IR and trace their embedded references;
their interior addresses are never registered as complete GC objects. Framework
IO disposal adapters preserve the final System.IO entry points' forwarding
behavior, including null-conditional calls, delegates and inherited interface
disposal, without rewriting genuine Dolphin base calls.

BTI range, palette, mip and sampler checks remain in place. Non-power-of-two
textures keep their decoded fallback. Inputs remain immutable.

Model package compaction is optional under transient budget pressure. Payloads
smaller than 4 KiB retain the original representation because they do not repay
the reconstruction workspace. A replacement package must fit before the original
is released. Compacted packages preserve logical source offsets and reconstruct
snapshots from retained bytes and independently refcounted texture data. Bounded
residency preserves byte/work limits, cancellation and DMA ownership. This saves
resident memory; it does not eliminate the initial full-package loading peak.

AssetStream resolves its path once, so changing the working directory cannot
redirect a later legacy read. Each request captures its selected mode, and both
handles remain owned until any pending publication finishes.

## Regression checks

```sh
dotnet run --project tools/DolphinDotNet.Compiler.Tests -c Release
python3 tests/text_optimizations.py
dotnet run --project tests/GameCubeFormatsTests -c Release
dotnet run --project tests/CardRecordStoreTests -c Release
dotnet run --project tests/AssetStreamTests -c Release
python3 scripts/ci_graphics_phase_one.py
python3 scripts/ci_graphics_phase_two.py
python3 tests/storage_mounts.py
make -C tests test
dotnet run --project tests/ModelAssetTests -c Release -- /tmp/dnd-model-fixtures
python3 scripts/ci_model_tests.py /tmp/dnd-model-fixtures
```

Coverage includes constrained heaps, reverse cyclic graphs and packed references,
fragmentation/coalescing/OOM, virtual/interface/delegate/generic dispatch, all five
text encodings and malformed Unicode, strict destination preservation, bounded
async reads, torn card writes, mode changes and disposal, mesh-prefix ownership,
BTI pixels/mips/immutability, and model texture sharing/residency/cancellation.
Native text and model checks also run under optimization and sanitizers.

The production AssetStream AOT fixture also checks the native file length ABI,
native/legacy/native mode changes, multi-chunk reads and exact handle cleanup
under GC stress. The Dolphin graphics oracle samples inside copied shapes,
avoiding a downsampling transition row that also fails on unchanged main while
keeping its original color tolerances.

The earlier exploratory API/ownership tradeoffs in `memory-reduction-audit.md`
remain a separate list; this change covers the thirteen opportunities in the new
audit. Physical-console performance still requires hardware profiling.
