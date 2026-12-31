# Native model textures and GX measurements

Use `dnd-assets model input.glb output.dndmodel --cmpr` or set
`ImportOptions.CompressModelTextures` on desktop. Existing imports retain
their RGBA8 default. The opt-in converter keeps fractional alpha in RGBA8
across the entire chain. Use the original import mode for numeric maps.
The public `DolphinDotNet.Imaging.ModelTexture.Compress` also accepts one
complete big-endian texture record for offline packers.

DNMD v1/v2 keep their 28-byte descriptors. The sixth word holds filter bit 0
and an optional GX format in bits 8–15. Only 0 (legacy RGBA8) and 14 (CMPR)
are valid and all other bits must be zero. Every CMPR level occupies
`ceil(width/8) * ceil(height/8) * 32` bytes, including the 4×4 tail.
Old runtimes reject the new sampler. Upgrade the runtime before changing
the cook. The loader, shared lease, ARAM snapshot and both material stages
use the encoded bytes without an expanded copy.

## Native GX integration

When a renderer owns the cache layout, reserve a disjoint range, excluding
TLUTs, then call `dnd_gx_preload_image` from `dnd_gx_preload.h` outside
a frame. Keep the MEM1 source if it returns false. Otherwise bind the region
with `GX_LoadTexObjPreloaded` and retain a way to reload its contents before
resetting GX or changing the layout. Single-level non-indexed images only.
This helper does not change global cache callbacks.

Benchmarks with exclusive use of the hardware counters can include
`dnd_gx_profile.h`, begin with `GX_PERF1_TX_MEMSTALL` or `GX_PERF1_TC_MISS`,
sample once per fenced presentation, and end after the last sample.
Pair events with clocks over the same interval. Zero clocks means unavailable.
Repeat the same workload to compare different events. A miss count alone
does not measure cache miss rate or total GPU utilization.
