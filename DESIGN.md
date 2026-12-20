# COP2 design specification

Agreed direction · 19 December 2026 · [Decision record](README.md#decisions--2026-12-19)

COP2 turns a brick model and a resolved client library into deployable assets. A local artist and a Linux
server should be able to process the same inputs with the same settings. The fast path builds a complete
visual asset. Optimization is an explicit choice on any build, including reimport.

## Model types and quadrupeds

Christopher, December 20, 2026

> I'm feeling like we shouldn't differentiate between the two

Model type selects conversion and the default icon rig together. Existing
static jobs keep their behavior. Automatic detection is opt-in for brick
models. Rockets and cars use the client's modular build metadata.

> The head and tail are optional.

> just follow our rigid skinning standard with each limb rigidly skinned to the upper leg bone.

> Any pet-identification and creation that happens after that is the same process whether it's a from-scratch pet or you started from an existing pet.

Brick mode destroys the original pet. Identify a new pet from the saved build
alone. The two opposing 2540 bars define orientation. Four outer attachments
identify the limbs. When the saved joints omit limb attachments, reconstruct
the branches from the client's clip, bar and stud definitions. Reject ambiguous
attachments, branches connected to each other and loose parts.

Follow connections from each attachment and assign complete branches to
the shoulders and hips. Use root for the body, neck for the head and tail for
the tail. Preserve the full skeleton even when a bone has no vertices.
HSR runs independently on each moving group. Pet icons use the aligned bind pose.

On December 20, 2026, the user specified “Our max dimensions should definitely encompass all vanilla pets.”
and “the bottoms of the feet must be within a certain distance from the standard torso chassis.”

Automatic classification uses the unoptimized LOD0 mesh in the stock bind pose.
Allow 12 × 10 × 15 studs (XYZ) and ±0.2 studs from ground for each limb's
lowest vertex. One stud is 0.8 model units. These limits include the Skeleton
Dragon's wings and the Special Pet's length. Failed matches keep the original
brick build. Explicit pet exports for content authors bypass these measurements.

COP2 reads the installed 1.10.64 template pair and checks file lengths and CRCs
before applying the layout-specific writer. No game files ship with the tool.
The [CLI guide](CLI.md#quadruped-pets) describes the supported input and installation paths.

## Boundaries

“Preserve the HKX work on a separate branch for LU Studio and remove it from COP2 completely.”
— Christopher, 19 December 2026.

Christopher, December 20, 2026

> Let's call it Content Collision Tools or CCT
>
> We have the authored brick collider primitives already. We can and should remove things like studs and tubes and use the brick body collider primitives.

COP2 produces visual assets. For UGC the client generates its own collision. Studio owns
collision authoring. Content Collision Tools (CCT) will export HKX for pre-built brick models
from the authored brick body primitives. Visual triangles, studs and tubes are outside this
initial export path. The experimental exporter and tests remain available on
`archive/lu-studio-hkx` at `4a49e45`. Keep the underlying format support in lu-assets.

| Component | Input and output | Responsibility |
| --- | --- | --- |
| `lu-assets` | File bytes ↔ format data | XML, LXF, LXFML, brick definitions, placement transforms, primitive geometry, NIF and HKX formats. |
| [CCT](https://github.com/LU-Rebuilt/cct) | Brick source and client definitions → HKX | Assemble authored body primitives, write collision and verify readback. |
| COP2 C++ library | Source, effective client and settings → artifacts, metrics and diagnostics | Resolve resources, place parts, assign materials, assemble LODs, optionally optimize, batch and split, export and verify, render UGC images and enforce job budgets. |
| COP2 CLI | Files and settings → core request, outputs, report and process status | Headless entry point for people, batch jobs and server workers. |
| LU Studio | Project and authoring choices → import, preview, publish and reimport | Collision authoring, source preservation, paths, LOTs, database edits, deployment and editor UI. |
| LU Renderer | Exported assets → real-time preview | Show the actual NIF, LODs and materials. The asset viewer works without a zone. |
| Server integration | Player submissions → bounded conversion jobs and delivery | Queues, moderation, storage, caches, policy, manifests and distribution live with the caller. |

Plain conversion is a COP2 build with optimization disabled. Keep conversion in COP2 and use one public
job API for the CLI, Studio and servers. Keep mesh processing and tracing internal to COP2. No separate
generic mesh library or upstream converter move is planned. Plain builds can omit tracing dependencies.
Reuse acceleration structures only when geometry, attributes and occluder sets remain compatible.

COP2 lives in its own LU-Rebuilt repository. Keep new names consistent with LU-Rebuilt conventions and avoid
new brand-specific identifiers. Existing file paths and legacy format names remain readable. Darkflame, the
VAST FRAME SDK and Toolbox are references. Neither an upstream server change nor a private checkout is a
prerequisite. Model Tools can exercise the shared code for diagnostics.

## Execution and automation

Target C++20 and CMake, Windows with MSVC and Linux with GCC and Clang. Use TOML for reusable settings and JSON
for reports. Plan for Embree 4 on CPU and meshoptimizer where it improves measured results without changing
visible attributes. Keep external dependencies pinned, with source and license provenance. Use configurable
CPU parallelism with automatic selection. The baseline runs CPU-only without
a display, GPU, Blender, Python runtime, Qt, bgfx, database or running game. Keep the CLI thin.

### Phase 2 backend selection

Support `auto`, `cpu` and `gpu` for HSR and lighting. Embree is the headless CPU reference.
Use Vulkan 1.2 hardware ray queries for the optional GPU build. Load the driver dynamically.
Batch GPU work inside COP2. Keep sampling identities, masks, material rules, ground behavior and
cancellation consistent. Auto may choose CPU when GPU support, capacity or measured benefit is absent.
Report the actual backend per pass and any fallback reason. An explicit GPU request must diagnose
unavailable support. A CPU-only installation requires no GPU runtime or LU Renderer.

| Operation | Intended behavior |
| --- | --- |
| Inspect | Resolve a source, summarize parts, materials, bounds and LOD coverage and report problems without publishing. |
| Build | Write a plain NIF by default. Allow optimization and a UGC image to be requested independently. |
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

### Phase 3 output names

Default each requested output to the input folder. A shared output directory overrides this
default and an explicit file destination takes precedence for that file alone. Preserve the
source filename including case and embedded dots, replacing
only its final extension. For example, `Dragon.v2.lxf` yields `Dragon.v2.nif` and, when requested,
`Dragon.v2.dds` or `Dragon.v2.png`. Use the outer filename for archives and
multipart models. Keep diagnostics separate as `Dragon.v2.comparison.png` and `Dragon.v2.report.json`.
The CLI plans paths before publishing. Detect conflicting destinations across sources, including
case-insensitive collisions. Studio can choose separate directories while retaining the stem.

## Source and resource resolution

- Accept raw LXFML or the model XML inside an LXF archive. Read `IMAGE100.LXFML` in memory. Keep the original
  bytes available to Studio, including the archive and its other contents. Normalize legacy layouts in memory.
- Phase 3 targets LXFML 2.1, 4.0 and 5.0 in either container. Keep reusable archive reading,
  LDraw parsing and translation into the existing LXFML model in lu-assets. COP2 supplies job
  limits, validates against the assembled client and owns geometry assembly and export.
- Resolve LDR and MPD submodels, inherited colors, nested and mirrored transforms, units, axes
  and part-specific pivots. Accept DAT model references under the same rules. Use explicit,
  traceable part and material mappings with verified LU corrections. Preserve source locations
  through conversion. Allow normalized LXFML export without a temporary XML round trip.
- Only client primitives supply geometry. Diagnose unresolved parts, colors, cycles and unsupported
  custom geometry with the originating model and reference chain. Do not load arbitrary LDraw
  meshes or silently discard pieces. Defer Studio IO containers until after LDR and MPD coverage.
- Resolve the assembled client's effective resources. A project patch may replace geometry or a whole
  `res/brickdb.zip`. Use its effective `Materials.xml`. Preserve custom IDs and edits to existing colors.
  Database palette names assist validation. They do not cover all client materials.
- Resolve each design and its numbered subparts together. Prefer the main primitive library and consult
  `bricks_ldd/brickprimitives` for missing designs. Diagnose conflicting layouts, missing LODs, gaps,
  ambiguous case matches and unknown materials. Avoid filesystem enumeration order as a selection rule.
- Decal rendering is out of scope. The LU brick library does not support decals. Zero-only decoration
  slots are empty. For other slots, keep the brick and materials, omit the decal and report
  the affected part and decoration in the job warnings once across all LODs. Preserve the
  original bytes. For LDraw use a mapped decoration or resolve a recognized print suffix
  against a known base including the mould variant. Warn about the lost pattern. Unknown
  geometry, materials and pivots still require diagnostics and block publication.
- Preserve brick and part references, design and subpart, material slots, transforms, bones and
  the correspondence to generated faces. A zero secondary material inherits the base material.
  Give an actionable source reference for unsupported flex or assembly data.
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
- Protect the exterior in self-occluding jobs. After CPU or GPU tracing, use Embree to check first
  front-facing hits from the 26 nonzero axis and diagonal directions. The 256 × 256 grid is twice
  the standard UGC width per side. Retain hit faces and faces with at least two vertex indices
  marked by direct hits in that mesh. Do this once, without recursively expanding the set. Exclude
  views from below an enabled ground plane and hits at or below it. This check only restores faces.
- Return a mask in original face order before filtering. Preserve surviving attributes and provenance.
  Ray tracing needs no UV unwrap, intermediate texture, lightmap readback or brightness threshold.
- Ground is off by default. Automatic mode uses the minimum Y of referenced vertices in the complete
  transformed LOD0 before filtering, shared across all LODs. Explicit mode retains the numeric elevation
  in model space. Treat the region below the surface as solid and absorbing. A ray leaving the contact
  surface downward is blocked even if its origin bias places it below the floor. Upward escape remains
  possible. The ground participates only in HSR. It adds no exported geometry or lighting occluder and
  never translates the asset.
- Benchmark the vertex pre-pass against the full trace. It may only establish early retention. Skipping a retained face must not change
  the sampling identities of remaining faces.

### NIF

Emit a single multi-LOD NIF with valid range data, LU-compatible shape and material conventions and separate
opaque and transparent batches. Retain authored distance ranges on reimport. Split before either 65,535
vertices or 65,535 triangles per shape would be exceeded. Split even a single oversized subpart on triangle
boundaries, remapping indices and all corresponding attributes. Read back the final file. Check ranges, bounds,
indices, counts, materials and coverage against the post-processing model.

### UGC images

Use the pinned [Squareville UGC renderer](REFERENCE-AUDIT.md#ugc-render-reference) for BrickBuild, Car and
Rocket. Select the highest-detail available geometry. Preserve preset orientation, roll, perspective, light
directions, energies, colors and alpha. Fit the camera to projected geometry without changing the exported model. Support automatic
framing, explicit camera overrides, configurable size, antialiasing, soft shadows and transparent edges.
Target transparent PNG and game-ready DDS. The ordinary inventory item renderer is deferred.

“Let's try softer shadows, LU's colored fresnel rim, 20% roughness and no ambient reflections.”
— Christopher, 2026-12-19. The main sun spans 24° across all presets. Rocket retains its 15° fill.
Use the LU base-color Fresnel term, diffuse ambient visibility and direct highlights at 0.20 roughness
for both opaque and transparent surfaces. Omit the specular environment ray. These choices apply to
standalone icons, integrated icons and the Final panel.

For integrated builds, retain the equivalents of the reference's Lit and Glow attributes until rendering
finishes. Rendering a serialized NIF alone can lose this distinction. The three render presets do not imply
that COP2 owns server-side car and rocket module selection.

“Modular builds require inputting the actual modular parts and then reconstructing the built model
for rendering” — Christopher, 2026-12-19. Resolve saved LOTs against the effective client. Match
the named module connections, apply the build rotation once, and render the assembled NIF geometry
without optimizing it again. Keep player data and database queries outside COP2.

“Move modular assembly into lu-assets, have COP2 accept assemblyPartLOTs directly and get rid of the
build.json intermediary.” — Christopher, 2026-12-19. lu-assets resolves the effective client's FDB
and returns separate NIF instances with offsets and one placement rotation. COP2 handles only
the icon view, including the car half-turn, and flattens the assembly for the renderer.

### Comparison sheet

The optional `--comparison` diagnostic produces a single 1536 × 512 PNG. Place three 512 × 512
panels side by side with labels and statistics inside each panel. Fit the selected UGC camera
once to the original LOD0. Share the projection, pose, framing and scale across all three panels.

“To our comparison breakdown image, let's add the bake device and bake time.” — Christopher, 2026-12-19.
Show the actual tracing backend and combined HSR and lighting time across all LODs under the
optimized title. Exclude icon rendering and export. Keep the Final panel unchanged.
“Let's do seconds instead of ms” — Christopher, 2026-12-19. Display seconds to three decimal places.

| Left | Center | Right |
| --- | --- | --- |
| Wireframe (Unoptimized) | Wireframe (Optimized) | Final |
| Original assembled LOD0 and triangle count | Processed LOD0, triangle count, number removed and percentage reduction | 512 px beauty render with the selected UGC preset, materials and lighting |

Draw thin antialiased orange triangle edges on solid black in both wireframes. Show all edges,
including enclosed geometry, back faces and triangulation diagonals. Disable depth rejection,
back-face culling, hidden-line removal, surface fills and lighting for the lines. Draw edges
directly from indexed triangles. A nearest-surface ray hit would hide the geometry under review.

Count all LOD0 triangles in the two displayed meshes, including transparent parts. Report the
difference between original and processed counts and divide it by the original count for the
percentage. Count triangles independently of edge overlap. Render Final through the UGC path
at 512 px independently of the requested icon size. Requesting a sheet leaves all game assets
and the ordinary icon unchanged.

## Studio handoff

The simplest workflow is import, inspect, revise, reimport in place, then reimport with Optimize enabled.
Use a fresh assembled client for reads. Write the original source, NIF and optional artifacts to the project
overlay, with the source database edited separately. Keep project paths and ID allocation configurable.
Use the existing `LXFMLFolder` and matching file stem where unambiguous. Preserve the source extension and bytes.

Studio owns validation of shared paths and components, recoverable publishing, index refresh, local deployment
and client/server content synchronization. Preserve unrelated database fields and existing collision on
reimport. Warn if geometry has changed beneath it. Leave project changes unstaged. Test projects can use
Wonderland conventions without requiring Wonderland in the converter.
