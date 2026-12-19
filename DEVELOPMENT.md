# COP2 development and validation plan

19 December 2026 · [Design](DESIGN.md) · [Audit](REFERENCE-AUDIT.md) · [Decision backlog](OPEN-QUESTIONS.md)

See [progress](STATUS.md) for executed checks. The following stages describe evidence to collect.
HKX is an essential independent delivery. Its failures never block the visual pipeline or its packaging.

## 0. Capture references and audit reuse

- Pin the source revisions in the audit. Compare Aaron's brick loading, material resolution, per-LOD assembly,
  splitting, NIF layout and readback tests with the equivalent functions in `lu-assets`. Account for attribution,
  notices and redistribution before moving code. Leave the server fork untouched.
- Record source hashes, effective primitive and material hashes, settings, seeds, tool versions, transforms and
  per-LOD statistics. Keep client-derived inputs, reference NIFs, images and proprietary code local. Use small
  original procedural test meshes for distributable tests.
- Capture LU Toolbox intermediate geometry, color layers, ordinary lighting and final exports. Produce each
  UGC preset from the pinned GitHub scene. Store the camera, object transforms and output dimensions alongside
  the reference images. Check scene identity before comparing images.
- Keep reference generation separate from normal builds. Reproducing a reference may use Blender. COP2 never
  requires it at runtime.

## 1. Shared plain conversion and CLI

Implement the optional shared converter first. Expose it through a minimal headless COP2 executable. Validate
raw XML, archived input and older layouts. Use the same processing request for CLI and library tests.
Build and run the fixture set on Windows and Linux without a graphics context.

| Fixture | Acceptance evidence |
| --- | --- |
| Picnic bench | All three parts and LODs resolve. Compare the geometry totals in the audit, orientation, scale, normals and origin. |
| Three Little Bricks and Audrey Plant | Read v4 and v5 LXF. Compare equivalent raw XML, preserve archived bytes, report missing or ambiguous model entries. |
| Dragon Sculpture | Resolve 1,534 parts. Match plain per-LOD triangle totals before deliberate processing. Verify all shapes, transparent surfaces and material 194. Zero-only decoration slots succeed. |
| Space Rocket Ride | Report the unresolved designs with part references and requested LODs. Produce no partial asset. Verify the Wonderland-only design in the same input. |
| Controlled palette and overlay | Change one existing color, add a new color and replace a primitive. Confirm each affects only the intended source. Check whole-archive replacement, case handling and subpart gaps. |
| Synthetic geometry | Exercise vertex and triangle limits independently immediately below, at and above 65,535. Include one oversized subpart and seams. Reconstruct triangles and attributes from the emitted shapes. |
| Unsupported data | Check nonzero decoration, multi-bone flex, unknown colors, malformed XML or ZIP, missing LOD, invalid indices, nonfinite data, cancellation and resource exhaustion. Require actionable failure or verified support. |

Read every successful output with the independent reader. Inspect the actual NIF in LU Renderer. Force each
LOD separately in the asset viewer and check boundaries. An LOD0-only zone preview does not validate the rest.

### Studio integration can start here

In a disposable project, preserve the source under `res/BrickModels` and the NIF under `res/mesh`. Allocate
a new LOT and a separate render component ID. Set RenderComponent.shader_id to 100 for Multishader. Register a visual prop in `Objects`, `RenderComponent` and
`ComponentsRegistry` type 2. Verify `render_asset` and the relative `LXFMLFolder`. Rebuild client FDB and
server content data from one source revision. Preserve player state.

Open the asset without loading a zone. On the local Wonderland server enable dev commands with
`/setgmlevel 8`, spawn the new LOT, and compare it to Studio. Reimport a visibly changed model with the
same identity. Test rollback on a failed import and verify shared resources are protected. Repeat with
Optimize once available. An existing Dragon spawn is only a control.

## 2. Material fidelity

Compare a single part, a multi-material part, mixed opaque and transparent pieces, changed palette entries,
glow and metal. Check base, varied and final colors in the correct space. Confirm secondary zero inheritance,
opacity and stable variation between LODs, repeated runs and different worker counts. Keep the plain path
available as the control for every comparison.

## 3. CPU tracing

Test instanced and pretransformed geometry, mirrored winding, uniform and nonuniform scaling, small gaps,
large coordinates and near-surface origins. Check nearest hits, self-hits, explicit occluders, bias,
cancellation and bounded peak memory. Compare serial and parallel results. Record time to build the
acceleration structure separately from tracing.

## 4. Multi-bounce HSR

- Fully enclosed interior faces should be removed. Exterior faces and a tip protruding through a wall stay.
- Use the SDK open-bottom case. Primary rays are blocked, while a bounced path can escape. Include a bent
  passage and a narrow slit. Inspect the face mask and compare rendered silhouettes from inside and outside.
- A visibility box reached before a wall protects the space. One beyond the wall must not count.
- Compare an opaque enclosure with a transparent one. Compare transformed and pretransformed versions.
  Check area scaling, stable original indices, independent LODs and the absence of cross-LOD occlusion.
- Report wrongly removed visible faces before considering reduction or speed. Track input and retained
  triangles, area samples, rays, elapsed time and peak memory. Preserve a failing case for every visible loss.

## 5. Lighting and glow

Use a scene with an emitter, a nearby receiver, an occluded receiver and a transparent surface. Compare
plain, AO-only, ordinary glow and SuperEmissive Glow. Inspect intermediate channels and NIF readback.
Vary RGB, alpha and material emission independently. Compare the original client and LU Renderer with
postprocessing controlled. Check shadowing, smoothing across seams, receiver brightness, clipping, unintended
emission, preserved opacity and LOD transitions. Verify the default bake stays unchanged with the option off.

## 6. Automatic UGC images

Produce BrickBuild, Car and Rocket comparisons using the pinned reference. Include an asymmetric model, a
tall rocket, a wide car and transparent and glowing parts. Confirm the correct preset, pose, projected bounds,
padding, roll, light directions, soft shadows, highlights and preserved alpha. Compare over dark and light
backgrounds. Compare integrated output to standalone NIF input and report attribute loss. Decode PNG and DDS,
check orientation and alpha, and load the game output in the client. Keep image changes out of the model export.

## Independent delivery. Collision

Test a compound and a triangle mesh as separate paths. Inspect packfile root offsets, fixups, shape bounds,
filtering, transforms and acceleration data. Validate with an independent reader and a known working prop.
Keep the visual NIF fixed and swap between two explicit collision files that block and open the same passage.
Confirm both client and server behavior changes. Compare against a missing-file control to rule out fallback.

## 7. Optimization and hardening

Profile the same corpus on both operating systems. Record CPU, compiler, threads, settings, input hashes,
wall time, peak memory, geometry counts and image differences. Check repeated jobs, interruption, failure
cleanup and deterministic output ordering. Compare decoded attributes and images as well as bytes.
Measure the optional vertex pre-pass only after the full trace baseline is trusted. Prove it cannot introduce
new visible losses. Keep CPU processing available on headless hosts.

## 8. Packaging and release

Produce self-contained Windows and Linux distributions with applicable notices. Test each in an empty
directory without a source checkout, display, Blender or development environment. Verify the CPU path.
Capture Windows MSVC and Linux GCC and Clang results, CLI diagnostics and machine-readable reports with each
release candidate. Resolve any failing fixture or document its unsupported scope before claiming coverage.
