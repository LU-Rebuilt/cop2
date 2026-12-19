# COP2 design specification

Agreed direction · 19 December 2026 · [Decision record](README.md#decisions--2026-12-19)

COP2 turns a brick model and a resolved client library into deployable assets. A local artist and a Linux
server should be able to process the same inputs with the same settings. The fast path builds a complete
visual asset. Optimization is an explicit choice on any build, including reimport.

## Boundaries

| Component | Input and output | Responsibility |
| --- | --- | --- |
| Optional plain conversion library in `lu-assets` | Source bytes and asset provider → resolved parts, geometry per LOD, NIF and diagnostics | Format handling, placement, material assignment, LOD assembly, batching, export and readback. Usable without COP2. |
| COP2 C++ core | Resolved model and settings → requested artifacts, metrics and diagnostics | Process passes, dependencies, resource budgets, cancellation, optional HKX coordination and UGC rendering. |
| COP2 CLI | Files and settings → core request, outputs, report and process status | Headless entry point for people, batch jobs and server workers. |
| LU Studio | Project and authoring choices → import, preview, publish and reimport | Source preservation, paths, LOTs, database edits, deployment and editor UI. |
| LU Renderer | Exported assets → real-time preview | Show the actual NIF, LODs and materials. The asset viewer works without a zone. |
| Server integration | Player submissions → bounded conversion jobs and delivery | Queues, moderation, storage, caches, policy, manifests and distribution live with the caller. |

Keep LU-specific rules above generic geometry and tracing operations. The latter consume triangles, transforms,
attributes and settings. They have no knowledge of file paths, LOTs or shader numbers. Reuse acceleration
structures where geometry and occluder sets match. Keep data portable between the CLI and library.

COP2 lives in its own LU-Rebuilt repository. Keep new names consistent with LU-Rebuilt conventions and avoid
new brand-specific identifiers. Existing file paths and legacy format names remain readable. Darkflame, the
VAST FRAME SDK and Toolbox are references. Neither an upstream server change nor a private checkout is a
prerequisite. Model Tools can exercise the shared code for diagnostics.

## Execution and automation

Target C++20 and CMake, Windows with MSVC and Linux with GCC and Clang. Use TOML for reusable settings and JSON
for reports. Plan for Embree 4 on CPU and meshoptimizer where it improves measured results without changing
visible attributes. Keep external dependencies pinned, with source and license provenance. Use configurable
CPU parallelism with automatic selection. The baseline runs CPU-only without
a display, GPU, Blender, Python runtime, Qt, bgfx, database or running game. Future hardware acceleration
must preserve the headless CPU path. Keep the CLI thin. Studio may call the library directly.

| Operation | Intended behavior |
| --- | --- |
| Inspect | Resolve a source, summarize parts, materials, bounds and LOD coverage and report problems without publishing. |
| Build | Write a plain NIF by default. Allow optimization, collision and a UGC image to be requested independently. |
| Render | Render an existing supported model using a UGC preset. A standalone NIF may have lost source attributes. Report those limits. |

Support explicit input, client resource root, output paths, reusable settings, seed, preset, resolution,
work and memory budgets, and a machine-readable report. Provide human-readable diagnostics and meaningful
exit status. Keep progress separate from machine-readable output. The interface describes planned behavior.
[Open decisions](OPEN-QUESTIONS.md) tracks syntax and schema details.

The report should identify the tool and settings, effective inputs and resource revisions, resolved source IDs,
per-LOD counts and bounds, warnings, requested outputs, processing times and peak memory. Include HSR sample,
ray and removal counts when active. Distinguish missing inputs, unsupported data, resource limits, cancellation
and export failures. Failed jobs must not present partial output as a successful build.

Bound archive expansion, parser allocations, geometry growth and trace work for server use. Validate indices,
counts, finite transforms and paths before use. Keep cancellation possible between stages and during long jobs.
Use stable identities, ordered output and explicit seeds so scheduling does not determine appearance.

## Source and resource resolution

- Accept raw LXFML or the model XML inside an LXF archive. Read `IMAGE100.LXFML` in memory. Keep the original
  bytes available to Studio, including the archive and its other contents. Normalize legacy layouts in memory.
- Resolve the assembled client's effective resources. A project patch may replace geometry or a whole
  `res/brickdb.zip`. Use its effective `Materials.xml`. Preserve custom IDs and edits to existing colors.
  Database palette names assist validation. They do not cover all client materials.
- Resolve each design and its numbered subparts together. Prefer the main primitive library and consult
  `bricks_ldd/brickprimitives` for missing designs. Diagnose conflicting layouts, missing LODs, gaps,
  ambiguous case matches and unknown materials. Avoid filesystem enumeration order as a selection rule.
- Preserve brick and part references, design and subpart, material slots, transforms, bones, decorations and
  the correspondence to generated faces. A zero secondary material inherits the base material. Zero decoration
  slots mean no decoration. Give an actionable source reference for unsupported flex, decals or assembly data.
  Never silently omit a piece or substitute a color.
- Use a common model-local origin, units and basis for all LODs and physics. Transform normals appropriately,
  preserve winding and handle mirrored transforms explicitly. Camera framing belongs only to the image path.

## Plain and optimized builds

Both paths resolve the same model. Build LOD0, LOD1 and LOD2 from the client's corresponding primitives.
Keep hard normals, UV seams where present, material boundaries, transparency, corner colors and source IDs.
The plain path applies the required material assignment and skips variation, HSR and lighting. It needs no
ray tracer. Both paths use the same NIF exporter.

The optimized path operates on each LOD in isolation. Keep an unbaked representation for reprocessing.
Apply appearance corrections and seeded variation, classify and filter hidden faces, bake lighting, compose
attributes, then optimize mesh layout and split for export. Preserve material-specific rendering behavior
for opaque, transparent, glow, metallic and SuperEmissive surfaces. Test special effects separately.

### Material and lighting behavior

Use LU Toolbox as the appearance reference. Respect the project's resolved colors. Track base color, variation,
AO visibility, emission, received light, opacity and final values separately. Document color spaces at each
conversion. Apply variation by stable source identity and material so an LOD switch cannot shuffle colors.
Keep the same result when parts are batched in a different order.

Bake AO on the opaque geometry of the current LOD. Exclude transparent bricks from that bake. Account for
emitted light and occlusion. Smooth vertex lighting where appropriate while preserving hard boundaries.
Protect opacity and avoid applying AO or emission twice. Preserve the normal glow option.

**SuperEmissive Glow** is an additional bake option. Capture both glow and the light it casts in vertex alpha
and RGB. Keep the emitter, illuminated receiver and opacity distinct until export. Shader 19 uses alpha as
an emission control in LU Renderer. A receiving face must not inadvertently become a light source or lose
transparency. Verify the encoding against the original client. Reference values are in the
[reference audit](REFERENCE-AUDIT.md).

### Hidden surface removal

Follow the mature VASTFRAME-SDK algorithm. Work in transformed asset space. For each eligible triangle, start
with the centroid, three corners and three edge midpoints. Add deterministic, area-uniform interior samples
to reach `max(7, ceil(transformed area × density))`. Seven comes from the SDK anchors. Calibrate density per
square LU unit. Keep interior sampling independent of the path direction sequence.

- Explicitly select target faces and opaque occluders, including the target for self-occlusion. Keep transparent
  geometry. Evaluate each LOD independently. Support an optional ground plane and protected interior volumes.
- Trace multiple cosine-weighted diffuse paths per point directly. Offset ray starts to avoid self-hits.
  Test escape before exhausting the bounce budget. A visibility volume counts only before the next hit.
- Retain the original face immediately on any escape. Mark it removable only if every tested path fails to
  escape. This is a finite sampling result. Favor retention when the input or classification is uncertain.
- Return a mask in original face order before filtering. Preserve surviving attributes and provenance.
  Ray tracing needs no UV unwrap, intermediate texture, lightmap readback or brightness threshold.
- Defer the vertex pre-pass. It may only establish early retention. Skipping a retained face must not change
  the sampling identities of remaining faces.

### NIF and HKX

Emit a single multi-LOD NIF with valid range data, LU-compatible shape and material conventions and separate
opaque and transparent batches. Retain authored distance ranges on reimport. Split before either 65,535
vertices or 65,535 triangles per shape would be exceeded. Split even a single oversized subpart on triangle
boundaries, remapping indices and all corresponding attributes. Read back the final file. Check ranges, bounds,
indices, counts, materials and coverage against the post-processing model.

Collision is optional. Derive it from the intended physical geometry in the original model frame, independent
of HSR, image-only meshes and repeated LODs. Support authored collision as a separate input. Do not advertise
generated collision until a controlled in-game test proves the intended HKX is used.

### UGC images

Match the pinned [Squareville UGC renderer](REFERENCE-AUDIT.md#ugc-render-reference) for BrickBuild, Car and
Rocket. Select the highest-detail available geometry. Preserve preset orientation, roll, perspective, materials,
lighting and alpha. Fit the camera to projected geometry without changing the exported model. Support automatic
framing, explicit camera overrides, configurable size, antialiasing, soft shadows and transparent edges.
Target transparent PNG and game-ready DDS. The ordinary inventory item renderer is deferred.

For integrated builds, retain the equivalents of the reference's Lit and Glow attributes until rendering
finishes. Rendering a serialized NIF alone can lose this distinction. The three render presets do not imply
that COP2 owns server-side car and rocket module selection.

## Studio handoff

The simplest workflow is import, inspect, revise, reimport in place, then reimport with Optimize enabled.
Use a fresh assembled client for reads. Write the original source, NIF and optional artifacts to the project
overlay, with the source database edited separately. Keep project paths and ID allocation configurable.
Use the existing `LXFMLFolder` and matching file stem where unambiguous. Preserve the source extension and bytes.

Studio owns validation of shared paths and components, recoverable publishing, index refresh, local deployment
and client/server content synchronization. Preserve unrelated database fields and existing collision on
reimport. Warn if geometry has changed beneath it. Leave project changes unstaged. Test projects can use
Wonderland conventions without requiring Wonderland in the converter.
