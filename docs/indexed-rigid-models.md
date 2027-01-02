# Indexed model submission

GX reads DNDM v3 attributes directly at their stored stride. Compact static
geometry uses millimetres or float positions. For lit 24-byte vertices the
normal matrix compensates for GX decoding signed bytes with six fractional bits
by multiplying the matrix scale by 64/127. A texture matrix maps unsigned UVs
to the unit interval. The 80-byte float layout uses a separate vertex format.
Each triangle corner uses a 16-bit reference per indexed attribute. CPU-skinned models bind
the already evaluated native position/normal pairs at a 24-byte stride, keeping
UVs in the immutable package. The renderer flushes pose buffers after evaluation,
before any render pass. It reuses existing buffers without expanding geometry
or allocating memory per frame. The existing material/TEV,
texture, alpha/depth, determinant-aware culling and submesh sorting remain active.

Eligibility requires at most 65,536 vertices, no animated material channels
and no custom scene options. Uniform colors use the channel register. Compact
meshes with varying colors use an indexed RGBA8 array when material color is
white. Lit static meshes need explicit unit normals within the quantization
tolerance, or zero normals for ambient-only lighting. The 16-byte implicit
normal layout uses direct submission for lighting. The pose evaluator normalizes
skinned normals. All lit meshes need an orthogonal modelview transform with
uniform scale. Other cases retain the direct renderer. These conditions
are checked per mesh/transform, so unsupported geometry is never omitted.
Uniform color and normal-length metadata is computed during package validation
and rebuilt on restore. Native budget accounting includes the small per-mesh
metadata. The package is flushed from CPU cache before publication/restoration,
and each indexed submission invalidates GX's vertex cache. Resident package
lifetimes continue to be owned by models and referenced instances.

For the default headlight, GX calculates ambient plus directional diffuse
lighting. The inverse-transpose normal matrix has its common scale removed
once per draw, including mirrored transforms. Alpha is independent of lighting.
GX's 8-bit lighting can differ slightly from CPU floating-point shading; this
path is not advertised as pixel-identical. Explicit scene lighting, animated
channels, unsupported colors, nonuniform lit transforms and other non-unit normals use the existing
path. Full managed material overrides also retain their existing implementation.

The native diagnostic API `dnd_model_indexed_path(-1)` queries the enabled mode;
`0` selects direct submission and `1` enables the eligible indexed path. Changing
mode during an active frame or passing other values returns a negative error.
This allows comparisons of identical geometry, materials, scene and camera in
one executable. It does not alter model data or instance state. A
`DND_INDEXED_MODELS=0` native compile definition forces the direct implementation.

Recording GX tests exercise the production code, actual indexed references,
material/alpha/UV preservation, mirrored uniform scale, all relevant fallback
conditions, lit/unlit evaluated skin buffers and allocation stability. Loader, ARAM restore, native AOT and GC
stress tests exercise the unchanged residency/lifetime contracts. Dolphin/real
GameCube measurements are still needed to establish performance; no hardware
frame-time claim follows from a host recording test.

## Shared command memory

[Explicit rigid preparation](model-assets-runtime.md#rigid-skins-on-gx) stores
only matrix selectors and attribute indices in shared GX display lists. Pose
evaluation stops at the global node transforms. Each draw uploads the view,
world, current joint and inverse bind product plus the inverse-transpose normal
matrix for lit materials. GX reads bind vertices from the immutable package.
The model uses its existing scene lights, fog, texture stages and alpha state.
Nonuniform scale can change brightness because GX has one normal scale per
joint. Use uniform scale for precise lighting.

The command budget and remaining model budget both limit `Model.NativeBytes`
growth. Round each term marked `align32` up to 32 bytes.

* Ownership and metadata cost `32 + align32(12 + 12 * meshCount)` bytes once.
* Each list costs `align32(3 + copies * indexCount * (1 + 2 * attributeCount))`
  bytes. Count the position, normal when lit, varying color and UV when textured.
* Each mesh needs one single-copy list. Extra lists are optional for opaque
  meshes fitting a full group within 65,535 submitted indices. If the combined
  lists exceed either budget, preparation tries single-copy lists alone.

Single draws, incomplete groups, disabled model state caching and alpha blends
use the single-copy list. Commands stay allocated during ARAM unload and
contain no package addresses. Releasing the last model reference frees them.
Each instance saves the CPU skin output (24 bytes per vertex), joint workspace
(128 bytes per joint of the largest skin), their allocation overhead and
the mesh pointer table. Pose and animation state remain independent. Native
`DND_INDEXED_MODELS=0` builds decline preparation. The runtime diagnostic
`dnd_model_indexed_path` only switches the ordinary renderer.
