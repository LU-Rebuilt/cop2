# COP2

Content Optimization Pipeline 2 is a headless command-line processor in development for LU brick models
on Windows and Linux. It builds plain and optimized multi-LOD NIFs from trusted LXF, LXFML and
mapped LDraw models, bakes lighting and produces UGC images and comparison sheets. See the [CLI guide](CLI.md) and
[progress](STATUS.md) for verified capabilities and next steps.

## Library integration

Link `cop2::core` and include `cop2/job.h`. Studio and server workers can submit bytes directly.
The caller supplies the effective client root, retains original bytes and publishes returned artifacts.
One worker can reuse a resource cache across jobs. Separate workers need separate caches.

```cpp
lu::brick::ResourceCache cache;
cop2::Request request;
request.client = client_root;
request.optimize = true;
request.automatic_ground = true;
request.image = cop2::Image::Png;
auto result = cop2::run_job(request, source_bytes, &cache);
// result.nif.bytes, result.image, result.shader_id, result.dispatches
```

For LDraw set `request.ldraw`, supply a trusted `mapping_xml` view as needed and resolve external
models with `read_submodel`. Keep referenced input alive through the call. `Operation::Convert` returns
LXFML bytes. With HSR, `include_comparison` returns a PNG in `result.comparison`. The
[format modules](shared/upstream/README.md) belong to lu-assets.

Use `request.settings.cancel` for cooperative cancellation. Failed jobs throw without publishing.
See [the development plan](DEVELOPMENT.md#phase-2) and [validation evidence](STATUS.md).

## Build and inspect

Use CMake 3.25 or newer, Git, Ninja and a C++20 compiler. On Windows start in an x64 MSVC developer shell.
The default configure fetches a pinned revision of the public lu-assets library. For offline use add
`-DFETCHCONTENT_SOURCE_DIR_LU_ASSETS=/absolute/path/to/lu-assets` to configure, pointing at the same revision.

```sh
cmake -S . -B build-local -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-local
ctest --test-dir build-local --output-on-failure
./build-local/cop2 inspect tests/fixtures/paired.lxfml
./build-local/cop2 build model.lxf --client ./Client --output model.nif --report model.json
./build-local/cop2 build model.lxf --client ./Client --output optimized.nif --optimize --icon preview.png
cmake --build build-local --target cop2_package
```

The CLI writes one JSON object to stdout. It counts parsed bricks, parts, distinct part design IDs,
multi-bone parts, nonzero decoration slots by part and unmodeled entries reported by the reader.
Exit codes are 0 for success, 1 for a failed job, 2 for usage errors and 130 for cancellation.
Use `inspect MODEL --client DIR` for geometry counts and bounds without writing a NIF. The client root
or its res directory must contain brickdb.zip and brickprimitives. Supply `--replace` to overwrite existing
outputs. Parent directories must already exist. Use `--config settings.toml` to set `client` relative to the
configuration file and override `ranges = [0, 50, 100, 10000]`. These distances are initial configurable
values. The CLI also accepts lower limits for `max_input_bytes`, `max_vertices` and `max_triangles`.
For a local Wonderland checkout run `python tools/test-client.py ./build-local/cop2 ./Client`.

The separate `shared` CMake project exposes `lu::brick` using pinned lu-assets readers and writer.
This is COP2 implementation code. The core exposes one COP2 library API for plain and optimized jobs. Build with `-DCOP2_TRACING=OFF` to omit Embree for the plain path.

For hardware acceleration configure with `-DCOP2_GPU=ON` and a Vulkan SDK containing
glslangValidator. The default tracing build is CPU-only. See [backend selection](CLI.md#cpu-and-gpu-selection).

Use `--materials` for the material pass alone. In TOML set `base_client` to the clean reference client
to enable Toolbox corrections for unchanged palette entries. The effective client always supplies
geometry and colors. Without a baseline, stock corrections are skipped to avoid overriding custom colors.
`variation` is a percentage (default 5) and `seed` is a nonnegative integer (default 0).
The palette tables in src/materials.cpp adapt DarkflameServer's UgcPalette.cpp, revision 4d2c9071,
under AGPL-3.0, based on LU Toolbox.

For experimental collision configure with `-DLU_BRICK_COLLISION=ON` and add `--collision model.hkx`
to a build. Without configured collision boxes this emits one fixed, unaccelerated mesh using all original LOD0 triangles, including transparent
ones. The SDK reader verifies the serialized geometry. Native client and server behavior remains unverified.

Licensed under the [GNU Affero General Public License v3.0](LICENSE).

## Plan

- [Design specification](DESIGN.md) defines the COP2 library, the CLI and the Studio handoff.
- [Development and validation plan](DEVELOPMENT.md) describes the delivery order and what proves each stage works.
- [Reference audit](REFERENCE-AUDIT.md) records the source revisions, measured presets, implementation gaps and limits.
- [Open decisions](OPEN-QUESTIONS.md) tracks unresolved choices separately from the agreed design.

Plain and optimized builds share a NIF writer. For Studio integration set RenderComponent.shader_id
to 100 so the renderer resolves the exported shader prefixes. See the [CLI guide](CLI.md).

## Private corpus tests

Use new report names for each run. Reports contain source paths and client data. Keep them
outside the repository. `--stage` accepts `inventory`, `parse`, `resolve`, `plain` or `optimized`.
Each build uses an isolated temporary output folder. Large collections should start with
plain builds. Optimized runs also preserve the comparison digest in the CSV.

```sh
python tools/corpus.py ./build-local/cop2 ./Client ./plain.csv ./Models --stage plain --jobs 3
python tools/corpus-report.py ./plain.csv ./plain.html
```

Use `--mapping PATH` for a local LDraw table. The summary ranks missing designs by reported
occurrences and unresolved DAT names by affected input. It reflects the first diagnosed
blocker for each failed build. The HTML file works offline.

## Ownership

| Owner | Responsibility |
| --- | --- |
| `lu-assets` | Foundational readers, writers and file format data. |
| COP2 | Plain and optimized conversion, client resources, materials, LOD assembly, splitting, export, readback, HSR, lighting, UGC rendering, collision, diagnostics and CLI. |
| LU Studio | Artist workflow, source retention, project paths, stable LOTs, database edits, reimport and deployment. |
| LU Renderer | Real-time preview of the exported game assets. |

Callers supply the resolved client resources. For mod projects this means the assembled base client plus the
project overlay. COP2 writes only requested outputs. The CLI and future integrations call the same processing code.
Darkflame's experimental UGC implementation is a read-only reference. No change to a server fork is required.

## Processing

1. Resolve parts, transforms, subparts and materials once. Retain source identities across LODs. Diagnose missing
   parts and unsupported data before publishing output.
2. Build plain geometry per LOD. Preserve the common model origin for rendering and collision. Keep opaque and
   transparent surfaces separate. Derive collision independently of visual face removal.
3. When optimization is enabled, apply deterministic color variation, classify hidden faces, filter geometry,
   bake ambient occlusion and glow, then compose the final vertex attributes. Keep the unbaked source available.
4. Split for both 16-bit vertex and triangle counts after processing. Read the NIF back and verify completeness.
5. When requested, produce an automatic UGC render from the highest-detail model using the selected preset.
   Changes for camera fitting and shading stay local to the render.

### Hidden surface removal

The primary technical reference is VASTFRAME-SDK at `8f236c171`, under `Native/MeshProcessing/Processing`,
especially `Source/HiddenSurfaceRemoval.cpp` and `Include/vastframe/mesh/Processing/HiddenSurfaceRemoval.h`.
Its unit fixtures live in `Native/MeshProcessing/Tests/Unit/HiddenSurfaceRemovalTests.cpp`. This is a design
reference. Builds must work without a VAST FRAME checkout.

The SDK samples the centroid, three corners and three edge midpoints. It adds deterministic interior points
until the total reaches the larger of seven and the rounded-up product of transformed area and sample density.
Keep density, paths per point and bounce depth independent. Express density in the agreed LU asset units before
calibrating it. The SDK's metre-based defaults are specific to its own scale.

Trace cosine-weighted diffuse paths directly. Keep a face as soon as one path escapes to the environment or
enters a visibility volume before hitting an occluder. A face with no sampled escape is a removal candidate.
Finite sampling can miss narrow openings. Preserve an inspectable mask indexed by original triangle and
record ray, sample and face counts. Keep transparent geometry out of the opaque test. A later vertex pre-pass
may mark faces as retained without renumbering the remaining candidates.

### Glow

Keep the existing glow bake available. Add an optional **SuperEmissive Glow** bake that captures the glow
and its emitted lighting in vertex alpha and RGB. Preserve separate intermediate emission and light contribution
values through final material assignment. Protect opacity on transparent surfaces. Validate the exported
values against the client before fixing the channel mapping.

### UGC renders

Use [LU Toolbox UGC Render](https://github.com/Squareville/LU-Toolbox-UGC-Render/tree/dfadd2b5e0eb2d653fbef13316348cf28e4782bf)
as the visual reference for **BrickBuild**, **Car** and **Rocket**. Match each preset's pose, framing,
lighting, materials and transparent edges. Its add-on defaults to 128 × 128 with a framing scale of 1.03.
Keep the general inventory item renderer deferred.

## Delivery and acceptance

| Stage | Evidence required |
| --- | --- |
| References | Capture Toolbox output, input hashes and settings for small, large, transparent and emissive models. Capture all three UGC presets. Keep client-derived fixtures local. |
| Plain CLI | Convert a small prop and the Dragon Sculpture on Windows and Linux. Verify every LOD, material split and shape limit. Fail clearly on missing parts. |
| Materials and tracing | Compare color corrections and per-brick variation across LODs. Check repeatability across thread counts. |
| HSR | Inspect masks for a closed cavity, an open box, a bent passage, a narrow slit and a transparent enclosure. Check visible surfaces before comparing reduction. |
| Lighting | Compare unlit, ordinary glow and SuperEmissive Glow on an emitter, nearby opaque receiver, occluded receiver and transparent piece. Inspect vertex data and verify in game. |
| UGC renders | Compare the same models to reference images for all three presets on both platforms. |
| Collision and tuning | Prove collision with an opening in game. Measure time and peak memory before adding a vertex pre-pass. |

## Decisions · 2026-12-19

Christopher on decal support

> LU brick library doesn't support decals. We should leave them out of scope.

> Yeah, we should just ignore decals and issue a warning. They shouldn't prevent the model from converting.

Christopher on [Phase 3](DEVELOPMENT.md#phase-3) source names and model compatibility

> Cop2's output should go in the same folder as its it input, by default. So you give it an lxfml, and the nif/hkx/comparisons/icon go in the same folder as the source lxfml for example. This is how LU generally works as well. We should also support explicit per-file output destinations.

> The rendered icons, hkx files, and NIFs should all match the same file name as the original lxf or lxfml. That's LU's convention. We change the file extension, obviously.

> We should support both lxfml and lxf (lxf is lxfml but zipped).

> we won't support arbitrary import of ldraw bricks themselves, only models

Christopher on the [comparison sheet](DESIGN.md#comparison-sheet)

> The wireframes are supposed to be see through wireframes, not opaque. I want just the wireframe itself, no shaded surface, with a high contrast background, maybe black background with orange wireframe. So that way we can see the interior geometry removed. Yes we should also show the triangle counts and amount removed and percentage reduction.

> I agree with the rest.

Christopher on Phase 2 architecture and scope

> lu assets already has the foundational conversion stuff, COP2 depends on it, no? Also, we don't need generic mesh processing in LU-Rebuilt

> Yeah, that makes more sense. Let's update the plan accordingly and set a goal for this architectural and optimization pass. Let's include GPU support and the automatic ground plane as well.

Christopher on repository ownership and command-line scope

> I agree with giving COP2 its own repository in LU-Rebuilt.

> Command line UX is perfectly fine right now, that's all we need COP2 to be.

Christopher on reference implementations and output

> Let's defer item rendering.

> UGC rendering is still in scope and we should use the existing UGC rendering tool as close reference for output, including its presets for different types of UGC.

> Make sure you're looking at the vastframe SDK meshprocessing as that's the relatively mature one.

> I also want an additional option for baking glow called `SuperEmissive Glow` that bakes glow *and* the glow's emitted lighting into vertex alpha and vertex RGB.

Christopher on the exact UGC lighting reference

> Use the pinned Squareville GitHub version

Christopher on deployment and application boundaries

> We need to support both windows and Linux. COP2 will service servers and local tooling over its lifetime.

> Future artist facing tools will consume COP2, but will be separate, like our separate LU Studio project.

> Let's leave the darkflame server fork untouched, but we can borrow its work

Christopher on repository visibility, implementation and testing

> Private during development

> Let's keep VAST FRAME code private and independently implement those algorithms.

> Use the NUC for Linux testing.

> You can make routine decisions and commit as you go.

Christopher on collision priority

> HKX is good to have, but let's not get blocked on it if there are issues.
