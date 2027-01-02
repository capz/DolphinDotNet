# Model assets and animation

The desktop `DolphinDotNet.Assets` .NET tool compiles FBX, OBJ/MTL, DAE, 3DS, STL, PLY, glTF, GLB and PSO GJ/XJ model geometry to self-contained `.dndmodel` files. The GameCube loads compiled packages or directly imports bounded original PSO GJ/GVM/NMDM, FBX, OBJ/MTL, embedded GLB and F-Zero GX GMA/GCMF/TPL assets through `Model.LoadPsoAsync`, `Model.LoadFbxAsync`, `Model.LoadObjAsync`, `Model.LoadGlbAsync` and `Model.LoadFZeroGxAsync`. Sunshine J3D BMD/BDL/BTI/BCK/BCA and GameCube RE4 BIN/TPL/FK-FCV have on-device entry points `Model.LoadJ3dAsync` and `Model.LoadResidentEvil4Async`; see [format profiles](gamecube-model-formats.md). See the [on-device source loading guide](model-source-import.md) for exact supported profiles and memory limits. An already compiled package may also be loaded from bytes with `Model.FromPackage`. See [live loading and GameCube format matrix](live-model-formats.md). Model, animation and transform APIs live in `Dolphin.Graphics` in the GameCube assembly.

## Conversion

```sh
dotnet pack tools/DolphinDotNet.Assets -c Release -o artifacts/tools
dotnet tool install DolphinDotNet.Assets --add-source artifacts/tools --tool-path artifacts/bin
artifacts/bin/dnd-assets model player.glb player.dndmodel --texture-limit 256
```

PSO GJ/XJ geometry conversion is implemented directly in .NET and requires no Blender or external importer. Textures and NJM animations are not yet decoded: textured PSO files require explicit `--allow-material-approximation` and become flat-color geometry.

GLB/glTF import is managed and preserves STEP, LINEAR and CUBICSPLINE tracks. Desktop conversion accepts glTF triangle strips/fans, sparse accessors (including accessors without a base buffer view), UV1 selection and baked base-color KHR_texture_transform UV coordinates. FBX, OBJ, DAE, 3DS, STL and PLY require the Assimp 5.3 CLI (`--assimp /path/to/assimp`). The earlier Ubuntu CI exercised Assimp 5.3.1 for FBX/OBJ; the current macOS CI does not invoke the optional Assimp fixture argument. DAE/3DS/STL/PLY still need representative adapter qualification; stock Assimp 5.3 GLB export failed for some STL/PLY fixtures. Native importer dependencies stay off the console. The adapter checks source bone influences before export so weights are not silently truncated to four, and checks clip retention. It preserves imported clip durations. FBX interpolation, pivots, constraints, axes and units depend on Assimp's evaluation; complex authoring scenes should be baked and compared with the authoring application. This is not an Autodesk SDK implementation or a guarantee of reproducing every FBX feature.

The supported shading subset is unlit or simple diffuse lighting, vertex colors, opaque/alpha-tested/alpha-blended base-color textures and two-sided surfaces. Explicit `--compile-gx-materials` retains compatible base/AO/emission contributions through two runtime maps; `--allow-material-approximation` instead composites compatible maps offline and omits normal/metallic/roughness shading. Static fixed-view PBR baking is available separately with `--bake-neutral-studio`; see [phase 2 materials](phase2-materials.md) for the exact contracts. Blended materials use GX source-alpha blending with per-model submesh sorting; `Renderer.DrawModels` adds explicit global opaque-first/translucent-submesh ordering. Per-triangle sorting remains unsupported. Morph targets, UV sets beyond UV1, extra influence sets, compressed accessors and required unsupported extensions fail conversion. Sparse accessors are expanded during desktop conversion. OBJ contains no skeletal animation. Export models in a consistent right-handed Y-up coordinate system and meter convention; OBJ has no unit metadata, and FBX unit conversion must be verified against the source.

Textures are decoded offline, resized to bounded power-of-two dimensions, mipmapped down to 4 pixels on the shorter dimension, and encoded as GX-tiled RGBA8. Wrapping and nearest/linear magnification are preserved; minification uses the generated mip chain. Identical texture records and material records are deduplicated in the package. A native immutable texture cache additionally shares identical pixel payloads across loaded models.

For glTF/GLB and Assimp imports, `--mip-levels N` (`ImportOptions.MaximumMipLevels`)
caps the total number of levels, including the base image. Zero (the default)
retains the full chain; one emits only the base; two emits base plus half-size,
subject to the existing minimum dimension of four pixels. The supported range
is 0 through 9. The limit applies to source textures and generated material maps,
including GX, approximation and studio-baking paths. Direct PSO GJ/XJ imports
reject a nonzero limit rather than silently ignoring it. For example:

```sh
dnd-assets model player.glb player.dndmodel --texture-limit 128 --mip-levels 2
```

The existing DNMD mip-count field and native sampler already support shortened
chains; no package version or runtime API change is required. Font/UI atlases
should normally remain base-only unless authored with suitable mip gutters.

Each conversion writes a `.deps.json` manifest with SHA-256 hashes of source files, buffers, MTLs and external textures. The included MSBuild target runs conversion before builds (including dependency changes):

```xml
<Import Project="path/to/DolphinDotNet.Assets.targets" />
<ItemGroup>
  <DndModel Include="Assets/player.glb">
    <DndOutput>$(OutputPath)assets/player.dndmodel</DndOutput>
    <Options>--texture-limit 256</Options>
  </DndModel>
</ItemGroup>
```

Override `DndAssetsCommand` if the tool is not on PATH. Conversion currently runs on every build; the manifest is available for external content-hash caching. Output is published only after conversion succeeds. Packages are deterministic for the same source/options/importer.

## Compact geometry (DNDM v3)

The desktop converter and all native source importers produce DNDM v3.
This runtime accepts only v3. Rebuild existing packages and embedded byte arrays
from their source assets before updating. Changing a version tag alone leaves
invalid vertex offsets and index widths.

```sh
dnd-assets model room.glb room.dndmodel --cmpr --mip-levels 2
```

Use `Model.LoadAsync(path)` to read directly into
native storage in chunks of up to 4 KiB. `Model.FromPackage(bytes)` still takes
an owned copy, so callers should budget for the input buffer too.

The desktop converter selects a layout per primitive. Native source importers
use the full-precision layout to avoid quantizing live assets.

| Stride | Selection | Attributes in byte order |
|---|---|---|
| 16 | Static, exact integer millimetres and a constant +Y normal | XYZ s16, two padding bytes, UV unorm16, RGBA8 |
| 24 | Other static geometry | XYZ float32, normal snorm8×3, one padding byte, UV unorm16, RGBA8 |
| 32 | Skinned, all joint indices fit in a byte | 24-byte layout followed by four u8 joints and four unorm8 weights |
| 80 | Full precision fallback | Original float attributes, u32 joints and float weights |

Compact conversion rounds normals to multiples of 1/127, UVs to 1/65535 and
colors to 1/255. Cumulative weight rounding makes the four bytes sum to 255.
Positions preserve the original floats or round-trip at millimetre precision.
UVs outside [0,1], out-of-range normals or colors, and larger joint indices
select the 80-byte layout. Animation tracks retain their original precision.

The six-section package uses 40-byte material records. In section 2,
each 44-byte mesh header is followed by a big-endian u32 stride and zero padding
to the next 32-byte boundary. Indices immediately follow the vertices. They
are big-endian u16 through 65,536 vertices and u32 above that. The next header
starts directly after the index array. All other section encodings are unchanged.

[Indexed GX submission](indexed-rigid-models.md) fetches packed positions,
normals, colors and UVs for eligible lit and unlit meshes. The direct draw
fallback decodes attributes for animated channels and unsupported transforms. Neither path
allocates an expanded bind mesh. Default CPU-skinned instances need 24 bytes per
vertex for evaluated positions and normals. The optional [GX palette
path](#rigid-skins-on-gx) avoids that per-instance buffer.

## Load, animate and draw

Mount the desired device before loading. Async loads run on the runtime background executor; use `await` without an application pump. Source parsing releases the managed execution gate; storage and final publication remain serialized. See [async source loading](model-source-import.md#shared-execution-and-memory-contract) for cancellation and scheduling details. Large package, texture, pose and skinned-vertex allocations are native, outside the 256 KiB managed heap.

```csharp
using Dolphin.Graphics;
using Dolphin.Memory;
using Dolphin.Storage;

Storage.Mount(StorageDevice.SdSerialPort2);
Aram.Initialize(); // before audio or another ARAM owner
using var model = await Model.LoadAsync("sd:/assets/player.dndmodel");
foreach (var clip in model.Animations)
    Console.WriteLine(clip.Name);

using var player = new GameObject(model.CreateInstance());
player.Transform.Position = new Vector3(0, 0, 0);
player.Transform.LocalScale = Vector3.One;
if (model.TryGetAnimation("Walk", out var walk))
    player.Model!.Animator.Play(walk.Name, loop: true);

var camera = new Camera(fieldOfViewDegrees: 60, aspectRatio: 4f / 3f);
camera.LookAt(new Vector3(0, 2, 5), Vector3.Zero, new Vector3(0, 1, 0));
var renderer = new Renderer();
// Each application frame:
player.Transform.Rotate(0, 30 * deltaSeconds, 0);
player.Update(deltaSeconds);
renderer.BeginFrame(camera);
renderer.Draw(player);
renderer.EndFrame();
```

`Model.Animations` is read-only metadata (`Name`, `DurationSeconds`), including while the model is cold. Names are case-sensitive and unknown names fail clearly. Static models expose an empty collection. Converter-generated names for unnamed/duplicate clips are reported. `ModelInstance` owns playback state independently of the shared `Model`. `GameObject` owns its optional supplied instance and disposes it; the shared model remains separately owned. `new GameObject()` creates an empty transform holder, useful as a parent. Its nullable `Model` property is null, `Update` is a no-op and `Renderer.Draw` submits no geometry. Disposed objects reject update/draw; repeated disposal is safe. Disposal rejected during an active frame leaves the object usable so it can be retried after `EndFrame`.

Playback supports `Play`, `CrossFade`, `Pause`, `Resume`, `Stop`, `Seek` and `SetSpeed`. Speeds and time deltas must be nonnegative and finite. Crossfades blend two clips; starting a third while a fade is active fails. Missing channels use the rest pose; quaternion LINEAR tracks use shortest-path slerp, cubic tracks use the glTF Hermite/tangent rule followed by quaternion normalization. Root motion stays in the pose. `GetNodeName` and `ModelInstance.GetNodeTransform(index, float[16])` support bone/socket attachments; matrices are column-major, in model space. Multiply by the object's world matrix to obtain world coordinates. Stop restores the rest pose.

CPU skinning supports four influences per vertex, up to 256 joints per skin and independently animated node ancestors. It computes skinned positions and inverse-transpose weighted normals into reusable aligned native buffers. Active pose evaluation and geometry stay in main RAM. Rendering uses native GX immediate triangle submission, RGB/alpha modulation, a fixed camera-facing diffuse direction plus ambient light, and restores the GX state required by the existing diagnostic overlay at frame end. F-Zero imports also support alpha/additive/custom GX blending with per-model mesh depth sorting; see [F-Zero loading](fzero-gx-loading.md). Hardware rendering/performance acceptance remains necessary; CI builds do not prove visual correctness. Use the shared GraphicsDevice and explicit pass boundaries when mixing model, mesh, raw GX and Draw2D submissions; see [Graphics APIs](graphics.md).

## Rigid skins on GX

Call `PrepareRigidSkin` between frames on the resident model **before** creating
instances. A successful call returns the joint count and selects this plan for
the model's lifetime. Zero means the requested plan was unavailable and leaves
the model unchanged. Check `RigidSkinJoints` and `RigidSkinCopies` for the
installed plan. Repeating preparation within a sufficient budget reuses it.

```csharp
using var model = await Model.LoadAsync("sd:/assets/villager.dndmodel");
if (model.PrepareRigidSkin(64 * 1024) == 0)
    throw new InvalidOperationException("Villager requires a rigid skin.");
using var first = model.CreateInstance();
using var second = model.CreateInstance();
var poses = new ModelInstance[] { first, second };
var transforms = new Transform[] { new Transform(), new Transform() };
transforms[1].LocalPosition = new Vector3(2, 0, 0);
first.Animator.Play("Walk");
second.Animator.Play("Idle");
var renderer = new Renderer(GraphicsDevice.Default, poses.Length);

// Each application frame, using the active camera and elapsed seconds
first.Update(deltaSeconds);
second.Update(deltaSeconds);
renderer.BeginFrame(camera);
renderer.DrawRigidModels(poses, transforms, 0, poses.Length);
renderer.EndFrame();
```

All meshes must be skinned with the same joint count, from 1 through 10.
Each vertex needs one weight of exactly one and all remaining weights zero.
The path accepts 32- or 80-byte DNDM v3 vertices, at most 65,536 vertices
and 65,535 indices per mesh, standard materials, textures, UVs and tints.
Lit meshes need unit or zero normals. Varying vertex colors require packed
vertices and a white material color. Use uniform scale for accurate lighting.
Animated material channels, authored MAT1 programs and full material
replacement require the ordinary model path.

`DrawModel` and `DrawModels` also accept prepared instances. `DrawRigidModels`
uses the renderer's reserved mesh capacity, up to 128 instances and 4,096
meshes per call. Callers may mix prepared models. Opaque meshes with matching
geometry, tint and culling can share a primitive. The ten GX matrix slots hold
up to `floor(10 / joints)` copies. A three-joint rig fits three copies,
leaving one slot unused. Blended meshes retain
global depth order and use single-copy lists. See [indexed model
submission](indexed-rigid-models.md#shared-command-memory) for command costs.

## Transforms and lifetime

`Transform.LocalPosition`, `LocalRotation` (quaternion), `LocalScale`, world `Position`, `Rotate(x,y,z)` (local XYZ Euler degrees), `Translate(offset, worldSpace: false)` and `Parent` supply a small scene hierarchy. Reparenting preserves local coordinates. Parent cycles and hierarchies exceeding 128 levels are rejected. `CopyWorldMatrix` copies to a caller-owned 16-float buffer. Clean transforms return a cached matrix in constant time; mutations dirty affected descendants, and matrix calculation occurs on next use. Reassigning identical local position, rotation or scale skips invalidation. No per-draw transform allocations occur. This provides object placement and parenting, without Unity's component, physics or scene lifecycle systems. Rendering and skinning cost depends on vertex count and submitted passes; FPS claims require hardware measurements.

The lower-level `Renderer.BeginFrame(float[16] view, float[16] projection)` and `DrawModel(instance, float[16] world)` remain available. Raw projection matrices must follow GX's right-handed depth convention (near -1, far 0); the Camera helper builds this convention. `DrawModel(instance, Transform)` also accepts cached transforms.

Update, playback mutation, unloading and instance disposal are rejected while a model frame is active. `EndFrame` waits for GX completion before buffers can be reused/freed. Dispose instances before disposing the shared model; existing instances retain native resources if the model wrapper is disposed early, but metadata lookup and new instance creation then fail. Rendering requires the application thread. Shared managed/model operations use the runtime execution gate; native source parsing runs outside it on the service thread. Native handles use monotonic tokens, never recycled identities.

## ARAM unload and reload

```csharp
model.UnloadToAramAsync().Wait(); // copy complete package, then release main-RAM payloads
// Keep model, player instance, animation metadata and current playback state.
model.PrepareAsync().Wait();      // restore from ARAM; no SD/disc reread
renderer.BeginFrame(camera);
renderer.Draw(player);
renderer.EndFrame();
```

`UnloadToAramAsync` preserves resident resources until the ARAM upload succeeds,
then retires them in bounded steps. Cancellation before retirement retains the
original residency; once retirement commits, it finishes successfully cold.
`PrepareAsync` verifies the immutable snapshot and rebuilds textures/skinning in
bounded phases; failure rolls back to cold ownership. Existing instances resume
at their preserved times. `PrepareAnimationAsync(name)` prepares the whole model,
not just one clip. Selective clip eviction and compression remain future work.

See [bounded model residency](model-aram-residency.md) for explicit frame-loop
grants through `AutomaticResidencyProgress`/`AdvanceResidency`, byte/work budgets,
native snapshot DMA, shared ownership and releasing redundant ARAM backings.

Drawing/updating a cold model fails rather than hiding DMA. Await `PrepareAsync` ahead of need while the application continues its frame loop. Operations on an instance fail during its model's residency transition. Model disposal during a transition drains active DMA and cleans up without publishing the result. Transitions are serialized per model; DMA is globally serialized by the existing ARAM queue.

Backing packages remain in ARAM after restoration, so later unloads reuse the
snapshot without another upload. The application can release a redundant hot
backing with `ReleaseAramBacking`; cold or transitioning backings cannot be
released. They are not silently evicted by `AramAssetCache`. `IsResident`,
`NativeBytes`, `PackageBytes` and `AramBytes` expose residency and budget charges
(shared textures are charged to each model). `ModelInstance.NativeBytes` covers
pose, palette and output storage. Metadata, shared rigid commands, transforms and playback/pose state
remain in MEM1 while cold; package bytes, last-owned textures, palettes and skin
outputs are freed. Keeping a backing consumes both memories while resident,
but avoids storage reads on the next prepare.

Default native budgets are 8 MiB per model and 4 MiB per instance; each can be configured up to 16 MiB. Packages are limited to 16 MiB; model/instance slots are 64/128. These are upper bounds, not guaranteed available memory. Reserve sufficient main RAM for the runtime, graphics FIFO/framebuffers, networking/audio and other assets. Texture-cache payloads are globally capped at 16 MiB. ARAM capacity still follows the platform/audio reservation in `aram-runtime.md`.

## Validation

CI exercises deterministic conversion, embedded/external textures, GLB and glTF, OBJ triangulation/materials, animated FBX, GX RGBA8 tiling, malformed sources/packages, interpolation, weighted positions/normals, ancestor animation, looping/fades, independent instances, ownership/budgets, cancellation and ARAM restore after the source file has been deleted. Native and managed AOT tests run under sanitizers and on 32-bit hosts with GC stress; the PowerPC ABI and full DOL build are compiled separately. Test fixtures are generated, including an explicitly corrected FBX timestamp fixture for an Assimp 5.3 exporter quirk. Real-console DMA/audio coexistence and visual/frame-budget acceptance must be measured on hardware.

Pass a `GxEffect` as the third argument to either `DrawModel` overload, or the
second argument to `Draw(GameObject, effectOverride)`, to override RGB per draw.
The effect is caller-owned and independent of model/ARAM residency. See
[imported-model effects](effects.md#imported-models-per-draw-overrides) for alpha,
texture compatibility and lifecycle rules.

## Compatibility implementation phases

Phase 1 extends the desktop importer with triangle strips/fans, sparse accessor expansion, base-color UV1 and KHR_texture_transform baking, and additional Assimp-backed format adapters (DAE, 3DS, STL and PLY). These formats still need representative real-world fixture qualification; Assimp accepting an extension does not guarantee feature-complete scene conversion. Phase 1 does not change native on-console source loaders or the DNMD schema.

Phase 2 retains GLB/FBX/OBJ source and offline glTF BLEND/opacity through the GX alpha path. Explicit `--allow-material-approximation` composites compatible base/emissive/occlusion maps with matching UV sets, transforms and samplers into one GX RGBA8 texture, including base tint and alpha. Emission/occlusion-only textures select their authored UV0/UV1 and transform even without a base texture; missing selected UVs fail. Constant emission needs no UV stream. This mode includes emission in diffuse lighting and omits normal/metallic/roughness shading, so it remains an approximation. The separate two-map TEV compiler, global batch API and static studio bake are described below; the older `DrawModelsBackToFront(camera, objects, orderScratch)` only sorts object origins.

Later phases cover morph/complex-skin baking, compressed glTF decoding, optimized native texture selection and hardware visual/performance acceptance. Unsupported contributions must continue to fail explicitly unless approximation is requested.


## Phase 2 imported GX materials and global transparency

Use `dnd-assets model INPUT OUTPUT --compile-gx-materials` for the explicit
fixed-function material mapping described in [phase 2 materials](phase2-materials.md).
It selects imported multiply/add TEV stages and retains up to two texture maps
per material. This does not enable faithful
PBR shading or silently opt into normal/metallic/roughness approximation.

`Renderer.DrawModels(objects, instanceScratch, worldScratch)` uses the active
frame camera, submits all opaque meshes first, then sorts translucent submeshes
across all objects by transformed mesh center. It validates the whole batch before
submission, uses caller-managed scratch and 32 KiB of fixed native scratch, and
accepts at most 128 objects / 4096 meshes. Equal depths retain input/mesh order.
The older `DrawModelsBackToFront` helper only sorts whole objects by origin.
Neither algorithm resolves intersections or sorts individual triangles.

For static fixed-view material presentation, `--bake-neutral-studio` evaluates
metallic/roughness, normal, emission and occlusion contributions offline into unlit
DNDM v3 textures. The [neutral studio setup and remaining work](neutral-studio-baking.md)
defines the light/view/color contract and restrictions. Baked highlights do not
respond to camera orbit or changing lights; this flag is separate from runtime
GX mapping and explicit diffuse approximation.

### Approved instance tints

A resident standard DNMD model exposes `Model.TintMask`. Bit zero always
selects Original. Test bit `1 << slot` before calling `instance.SetTint(slot)`
between frames. Missing, invalid and unsupported palettes expose only bit zero.
An unavailable slot throws and leaves the previous selection intact. Use zero
as the fallback for older assets or saved choices that have been removed.

A nonzero selection mixes the final standard GX material RGB toward the
approved RGB by strength / 255 in one extra TEV stage. Alpha is preserved.
The selection occupies one word per instance. Textures stay shared. Separate
draws (including mesh eyes), explicit effect overrides and authored MAT1
programs retain their own colors.

The optional TNT1 record starts at the next 32-byte boundary after DNMD
section six or after a 96-byte ATEY record there. Include the 128 bytes in
the big-endian file length at offset 8. Bytes 0–3 are ASCII TNT1. Bytes
4–115 are seven stable slots, numbered 1–7. Each holds three RGB bytes,
one nonzero strength byte and a 1–12 byte printable ASCII label padded on
the right with zeroes. Unused slots are entirely zero. Bytes 116–123 are
reserved zero. Bytes 124–127 hold big-endian FNV-1a32 over bytes 0–123.
Original has no record. Keep slot numbers stable when renaming colors.
