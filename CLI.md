# Using COP2

Use a **trusted** LXF or LXFML and a single assembled LU client. Apply the mod overlay before building.
The clean client is optional and used only to identify unchanged colors. COP2 reads the inputs in place.
It does not install the result, assign a LOT, change a database or manage source history.

## First build

By default `cop2 build Dragon.v2.lxf --client ./Client` writes `Dragon.v2.nif` beside the source.
Add `--icon`, `--report` or `--hsr --mask` for the matching `.dds`,
`.report.json` or `.mask.json`. Use `--output-dir DIR` to redirect derived files to an existing
directory. Override any individual destination with `--output PATH` for the main artifact or
a path after its flag, such as `--icon ./images/Dragon.png`. Explicit relative paths resolve
from the working directory. Standalone `render` defaults to a sibling PNG.

Use `--icon-from-nif` with `build --icon` to draw from the serialized NIF. A later `render` with the same seed and settings then uses the same quantized geometry and colors. Separate glow layers absent from the NIF are approximated as in any standalone render.

With lighting enabled, add `--unlit before.nif` to save the same geometry just before the vertex bake.

For the pose editor, `render --modules` accepts `--assembly preview.nif` to save the
assembled display mesh in icon space. All three preview LODs use that same mesh.

Use `--preview preview.png` with an icon or render to encode the same pixels as PNG
for a dashboard. Both files participate in the output transaction.

The optional TOML `[icon]` table accepts `shift_x` and `shift_y` in image fractions
(positive right and up), `zoom` (magnification), `ambient`, `fill`, `specular`,
`roughness`, `exposure`, `contrast`, `shadows`, `occlusion`, `sun_strength`,
`sun_radius` (degrees) and `sun_direction` (unit XYZ toward the light).
Put this table after all top-level options. Omitted controls keep preset values.

Add `--comparison` to an optimized or HSR build for a 1536 × 512 diagnostic PNG. The left and
middle panels show every LOD0 triangle edge, even those inside the model. Counts include transparent
parts. The right panel shows the final model with UGC lighting. All three share the original camera
fit. Use `--comparison PATH.png` to override the default `.comparison.png`. The ordinary
icon remains optional. For tall models, increasing TOML `framing` leaves more space for labels.
The optimized panel reports the tracing backend actually used (including mixed GPU + CPU runs)
and elapsed seconds (three decimal places) for HSR plus vertex lighting across all LODs, including device startup
once. HSR-only builds label that time HSR. Timing varies per run, so comparison PNG hashes can differ.

## Model types

Use `--type` to select the build and its icon together.

| Type | Input and behavior |
|---|---|
| `brick-build` | Static brick model. This is the default for existing build jobs. |
| `automatic` | Recognize a quadruped in authored LXF/LXFML or a rigged NIF. Otherwise use the static path for ordinary builds. Module LOTs select their registered type. |
| `quadruped-pet` | Require a pet chassis on build. Write a skinned NIF, KFM and animation header. Render the bind pose with the pet camera and lighting. |
| `rocket`, `car` | Render a NIF or a modular build. An explicit type must agree with its module LOTs. |

The JSON report includes `modelType`. The legacy `--preset` option remains available for existing image commands. Use one option at a time.

### Quadruped pets

```sh
cop2 inspect pq_pony.lxfml --client ./Client --type automatic
cop2 build pq_pony.lxfml --client ./Client --type quadruped-pet --optimize --icon
cop2 render pq_pony.nif --type automatic --output preview.png
```

The client must contain the unpacked 1.10.64 goat NIF and KFM and the cat animation header. The build uses
the existing rig and clips. The input needs a stacked, opposed 2540 pair
and four distinct limb attachments. Head and tail are optional. If brick
mode has dropped limb joints, COP2 reads the connector definitions from
the client's `res/brickdb.zip`. Supply `--client` when inspecting these saves.
A leg can slide onto a chassis bar or attach by a stud to the receiver at
its tip. A stud elsewhere on the torso does not count as a leg.
As Christopher put it on December 21, 2026, “we need our connections to be as close to lu/ldd as possible”.
With `--type automatic`, COP2 checks the whole LOD0 mesh in the rig's bind
pose before optimization. X, Y and Z may span up to 12, 10 and 15 studs.
The lowest vertex of each limb must lie within 0.2 studs of the ground.
A disconnected part, invalid rig or failed measurement leaves the model
as a static brick build in its original orientation. Missing client parts
and materials can still prevent assembly.

The JSON report gives `petRejection` for a failed match and `petMeasurements`
when geometry was measured. `sizeStuds` is XYZ. `footYStuds` contains the
two front feet followed by the rear pair. Negative values are below ground.
Without a client, inspection checks only the structure.

Explicit `--type quadruped-pet` requires a valid connected rig and lets
content authors bypass the size and foot limits.

When automatic detection measures a pet, `petMeasurements.rigToModel` maps
rig coordinates back to the source model. Its 12 floats follow LXFML order
(X, Y, Z basis columns and translation in model units). For placement,
compose the saved model transform with this transform. A following pet uses
the rig directly.

Legs are rigid by default. The experimental `--bend-pet-knees` build option
(`Request::bend_pet_knees`) assigns vertices below each elbow or knee to
the corresponding lower bone. The joint heights come from the stock rig.
Triangles across a joint can stretch. Omit the option for rigid limbs.
Both modes use the same animations and recognition rules.

For a server that delivers a single NIF, use `--type automatic --embed-pet-idle`
or set `Request::embed_pet_idle`. Recognized pets loop the stock
`pq_m_idle-01.kf` standing clip in the mesh. No KFM or animation header is written.
Ordinary builds are unchanged. This mode needs the clip in the unpacked
client and cannot switch between idle and walk. Use the default export for
installed pets with the full animation set.

The KFM defaults to the NIF's sibling with the same stem. Override it with
`--kfm PATH.kfm`. Keep the generated `_anim.h` file beside its KFM. The header
uses the KFM stem, including when that differs from the mesh name. In C++ set
`Request::nif_name` to the deployed NIF filename and `Request::kfm_stem` when
overriding the stem. Publish `Result::kfm` and `Result::animation_header`
together. KFM references assume
these installation paths under the client res folder, regardless of staging location.

- `mesh/newcontent/pets/quadruped/pq_pony.nif`
- `animations/newcontent/pets/quadrupeds/pq_pony.kfm`
- `animations/newcontent/pets/quadrupeds/pq_pony_anim.h`
- `textures/newcontent/ui/inventory/pets/pq_pony.dds`

The first writer exports one opaque LOD with up to 65,535 vertices and
65,535 triangles. Processing statistics cover the source LODs. The shapes
array records the exported LOD. Use shader 1 and reference the KFM from the
render component. The game database and player inventory are separate steps.

### Modular icons

Pass the saved assemblyPartLOTs value directly. Quote the whole value and specify an output.

```sh
cop2 render --modules "1:4713+1:4714+1:4715" --client ./Client --output rocket.dds
cop2 render --modules "1:8129+1:8130+1:8131+1:8132+1:8133+1:8134+1:8135" --client ./Client --output car.png
```

The unpacked client's res/cdclient.fdb and module NIFs determine placement, build type
and preset. An inventory XML string with the outer 0: prefix is also accepted. No station
or module export is needed. Each build requires three distinct rocket slots or seven
distinct car slots. Part order does not matter. The mesh byte and geometry limits apply
across the assembly. In the C++ API set Request::assembly_part_lots and use Operation::Render
with an empty input span. The server retains ownership of build IDs and player records.

### Examples

Extract the distribution. From its directory run the following with your own paths. In PowerShell
use `.\bin\cop2.exe` for the executable. Create the output directory first.

```sh
./bin/cop2 inspect bench.lxfml --client ./Client
./bin/cop2 build bench.lxfml --client ./Client --output bench.nif --report plain.json
./bin/cop2 build bench.lxfml --client ./Client --output bench.nif --replace --optimize --mask hidden.json --icon bench.png --preset BrickBuild --report optimized.json
./bin/cop2 render bench.nif --output standalone.dds --preset BrickBuild
```

The first build retains every source face. Rebuild from the same original after edits. Add
`--replace` for an intentional overwrite. Files stage next to the destinations. A failed publication
tries to restore previous outputs. This is not crash-atomic across multiple files. Give concurrent jobs
different destinations. Retain the input and configuration alongside the project sources.

### Model formats

`build` and `inspect` accept LXFML 2.1, 4.0 and 5.0, either raw or wrapped as
`IMAGE100.LXFML` in an LXF archive. Rigid parts require known designs and materials in the
effective client. COP2 keeps the brick and base materials, skips decals and reports the affected
part and decal in JSON `warnings`. Empty and zero-only slots stay quiet. Unknown colors, real
multi-bone deformation and
unresolved legacy overrides produce diagnostics. Review older models visually before publishing.

For LDraw, pass an LDR, MPD or model DAT. Basic bricks, plates and colors have built-in mappings.
Supply a trusted `ldraw.xml` with `--mapping` for additional color, design and pivot records.
The table stays with you. A mapping does not supply geometry. Build still requires the client's
brick library and all three LODs.

```sh
cop2 convert Model.mpd --mapping ./ldraw.xml
cop2 inspect Model.mpd --mapping ./ldraw.xml --client ./Client
cop2 build Model.mpd --mapping ./ldraw.xml --client ./Client --optimize --comparison --icon
```

The first command writes `Model.lxfml` in LXFML 5.0 format. Add `--client` to validate against
that client before publishing it. Direct builds translate in memory. External LDR and MPD
submodels must stay in the source tree. Use exact filesystem case for portability. Embedded
MPD sections resolve by name. A mapped decoration or a two-character print code (`pXX`) with
a known underlying part and pivot produces bare geometry and a warning. The mould variant is
preserved. Raw geometry, unresolved part variants, ambiguous sections,
cycles and missing mappings fail. Export IO files to LDraw in their authoring application first.

### Registering the model in Studio

Use the report's `renderComponent.shader_id` (100, Multishader) on the RenderComponent for the
final asset path relative to res. LU Renderer uses the S01, S19, S72 and S88 mesh prefixes only
for registered Multishader assets. A loose file can silently preview with shader 1. For an unsaved
Studio preview supply an equivalent in-memory asset mapping. Check the deployed shader table if
a project modifies the standard IDs. Studio owns those records, the LOT and the source link.

### What to enable

- `--optimize` applies materials, HSR, vertex lighting and opaque mesh reordering. Use `--materials`,
  `--hsr` and `--bake` independently to isolate a change.
  A mask is JSON indexed by LOD, original mesh, then original triangle. 1 means removed.
- `--super-emissive` enables lighting and writes shader 19 on opaque meshes with emitted or received
  light. Use with `--optimize` for the full pipeline. Ordinary glow retains shader 72.
- `--icon` during build preserves the separate linear glow attribute. `render` takes a trusted static LU
  NIF and uses its highest detail. Serialized models can lose that attribute. Texture layers and animated
  assets are outside this preview path. Choose BrickBuild (default), Car or Rocket. Output is straight-alpha
  PNG or single-level BC3/DXT5 DDS. Item inventory rendering is deferred.

## CPU and GPU selection

The Vulkan package embeds the compute shaders. It can run on CPU without a Vulkan loader.
GPU tracing requires Vulkan 1.2, hardware ray queries, acceleration structures, buffer device
addresses and 64-bit shader integers. The CPU package omits the Vulkan backend. Neither needs a display.

Set `backend = "auto"` (default), `"cpu"` or `"gpu"` in TOML. This controls HSR and lighting only.
The preview renderer and final exterior visibility checks always use CPU. Explicit GPU jobs fail if
the required device or memory is unavailable. Auto can fall back to CPU. Check `dispatches` in the
JSON report for the device, backend, timing and reason per pass and LOD. Device creation is timed
once and also included in the first pass. GPU dispatch timings include synchronous queue waits.

Auto estimates work using opaque LOD0 faces × seven anchors × paths × maximum segments, plus
LOD0 vertices × lighting samples when requested. A cold GPU session becomes eligible at one full
16,384-face batch of default HSR work. This provisional crossover keeps small models on CPU.
On the test desktop device startup alone took about a quarter second. For known hardware use the
explicit override to benchmark. Set `gpu_memory_bytes` to a positive number to cap simultaneous
Vulkan buffer allocations. Driver, pipeline and host memory are separate.

## Settings

Pass a flat TOML file with `--config project.toml`. Omit unwanted lines. Paths inside the file are
relative to it. Command-line `--client` wins. Values below are development defaults except commented examples.

```toml
# client = "./Client"
# base_client = "./Clean"
ranges = [0, 50, 100, 10000]
seed = 0
backend = "auto"
# gpu_memory_bytes = 536870912
threads = 0
variation = 5
correct_colors = true
density = 16
paths = 16
bounces = 8
ground = "off" # "auto" or a numeric elevation also works
# visibility_boxes = [[-1, 0, -1, 1, 3, 1]]
ao_samples = 64
ao_distance = 5
glow_strength = 3
smooth = true
resolution = 128
samples = 16
framing = 1.03
# camera = [0, 0, -1, 0, 1, 0, 50]
max_input_bytes = 67108864
max_vertices = 12000000
max_triangles = 12000000
# max_rays = 10000000
```

Distances and positions use model coordinates, Y up. Boxes take min XYZ followed by max XYZ.
Camera takes forward XYZ, up XYZ and lens in mm. Framing multiplies the fit distance (minimum 1).
Resolution is square with a 4096 pixel cap. Image samples range from 1 to 1024 per pixel.
Threads zero selects logical processor count. Explicit counts may only lower it.

HSR takes at least seven points on each eligible triangle and scales the count with area in square LU
units. Each point can trace up to 16 paths at the default, each with a primary segment plus eight
diffuse bounces. This combines SDK path counts with the Toolbox bounce budget. The development
density was selected after comparing the bench, car and rocket. Any sky path or protected space
before the next obstruction keeps the triangle. Automatic ground uses the lowest referenced LOD0 vertex after placement for all three levels.
A numeric height overrides this. The solid floor blocks downward escape even at contact. It only
participates in HSR. Use off for props that can be seen from below.
An additional CPU check casts rays from the 26 axis, edge and corner directions at twice the
default UGC resolution. It can restore a directly visible triangle and its neighbors sharing two
visible vertices. This protects thin exposed portions near diagonal splits. The report separates
these exterior queries and restored faces from the original path counts. All count toward ray budgets.
Transparent surfaces are excluded. Finite sampling can miss tiny openings. Review the mask on
important models. Guardrails reject over one million points on a face, over 1024 paths per point,
over 64 bounces or over 4096 lighting samples per vertex.

Lighting starts with sRGB vertex colors decoded to linear RGB. A finite-distance cosine hemisphere
estimates both visibility and direct irradiance from visible glow. CPU and GPU rays start
at the vertex with a small normal offset to avoid self-intersection.
Backfaces neither block nor emit light during this bake. HSR keeps its two-sided tests.
Smoothing mixes each result halfway toward its normal-weighted neighborhood within the mesh.
The surface color multiplies
visibility plus received light, with source glow as a per-channel floor. Store RGB in sRGB.
For shader 19, alpha is the clamped maximum channel of source glow plus reflected emitter light.
Only original emitters cast light. Transparent surfaces keep their opacity and skip baking.
This is a direct lighting approximation. Native appearance is still under test.

## Running jobs

Standard output contains a single JSON report on success. `--report` writes the same JSON.
Resource CRC32 entries identify the decoded palette and each used primitive by LOD/design/subpart.
These checksums aid reproduction. Keep the original client revision and TOML as well. The stage timings cover parsing, assembly, processing, export, independent readback and staging as
applicable. Use `--timings` to emit a separate JSON line on stderr with final publication time after
successful output. This keeps the saved report identical to stdout. Peak memory is resident process memory sampled before report serialization. Warnings
record fallback behavior. Exit 1 indicates a failed job, 2 invalid arguments or settings, 130 cancellation.
Ctrl+C is cooperative. Long reads and serialization may finish before cancellation is observed.

The byte and geometry limits above can be lowered. `max_rays` is an optional positive shared budget
across HSR, lighting and image tracing. Exhaustion aborts the job. It adds atomic accounting overhead.
Keep separate process memory and time limits on a server. The limits do not constrain every allocation
inside the upstream readers. Do not expose this development build directly to untrusted uploads.
