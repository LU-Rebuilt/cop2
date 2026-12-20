# COP2 reference audit · 19 December 2026

## Summary

- The pinned UGC renderer and the installed add-on have identical Python files and different scene data.
  Use the pinned version. Rocket has a different lens, roll and lighting. BrickBuild and Car share the pinned rig.
- The UGC materials read separate Lit and Glow attributes. Retain those before NIF packing.
- The SDK provides a direct multi-bounce HSR reference and regression cases. Toolbox supplies the LU visual target.
- The Dragon resolves in all three LODs. Treat zero decoration entries as empty. A missing part or oversized
  shape can otherwise turn a seemingly successful build into incomplete geometry.
- These are source and fixture observations. They establish reference targets, not a passing COP2 implementation.

## UGC render reference

Use [Squareville/LU-Toolbox-UGC-Render at dfadd2b](https://github.com/Squareville/LU-Toolbox-UGC-Render/tree/dfadd2b5e0eb2d653fbef13316348cf28e4782bf/LU-Toolbox-UGC-Render).
The values below are measurements in Blender source coordinates. Transform the basis once when composing
the LU scene. Forward and light travel are rotated local −Z. Up is rotated local +Y. Preserve camera roll.

| Preset | Lens | Forward | Up |
| --- | --- | --- | --- |
| BrickBuild and Car | 50 mm | (−0.756203, 0.562398, −0.334462) | (−0.259540, 0.211419, 0.942306) |
| Rocket | 35 mm | (−0.337619, 0.611636, −0.715482) | (0.911378, 0.022336, −0.410964) |

| Preset and light | Travel direction | Linear RGB | Strength | Angular diameter |
| --- | --- | --- | --- | --- |
| BrickBuild and Car sun | (−0.228931, 0.596388, −0.769358) | (1, 1, 1) | 2.5 | 8° |
| Rocket sun | (−0.896296, 0.375597, −0.235753) | (0.999999, 0.938685, 0.930111) | 2.0 | 8° |
| Rocket fill | (0.743997, 0.667839, −0.021427) | (0.313988, 0.603827, 1) | 0.22 | 15° |

- All three use perspective, a 36 mm sensor, zero shift, transparent film, a neutral world with each linear
  channel at 0.192105 and strength 1, Standard view, no look, exposure 0 and gamma 1.
- The saved scenes use 512 × 512, 512 Cycles samples, denoising, 12 total bounces and 4 diffuse bounces.
  The **operator overrides the resolution to 128 × 128 by default**. Match the resulting image. Cycles
  sample counts are reference metadata, not COP2 quality requirements.
- The add-on seeks the highest available LOD. It fits the selected meshes, measures the maximum projected
  distance from image center to the geometry on either axis, then dollies to the initial extent divided by
  the framing scale (default 1.03). It preserves lens and rotation. A fixed world bounding sphere can differ.
- Both render materials use backface culling, specular 0.5, metallic 0 and transmission 0. Opaque uses Lit RGB,
  roughness 0.1576 and Glow RGB into emission at strength 6. Transparent uses Lit RGB and Lit alpha,
  roughness 0.15 and no emission. Test that the reference input actually supplies these layers.
- The separate Toolbox ItemRender scene, bevel/subdivision pass and item palette are outside this target.
  Aaron's native icon renderer uses its own lighting and draws from exported geometry. Keep it as an implementation
  reference rather than a source of reference images.

### Reproducibility

| File | Pinned Git blob ID |
| --- | --- |
| `UGC_Renders.blend` | `193da235208a395537f9eab4c95ad22b98970f6c` |
| `__init__.py` | `d88dc10630d3ffd22f57f2bbb179d4fc58e31a2a` |
| `cam_fit_ui.py` | `90ff977132fd3a3ac83eccef0b306d5fde63f92c` |

Verify with `git hash-object` on the original bytes. The installed scene examined here has blob ID
`1b9de5f83629fe110035c501a39f2defe92b6d10`. It has world RGB 0.25, extra blue fill on BrickBuild
and different sun settings. The scripts alone cannot identify the lighting.

## Conversion and export audit

| Reference | Reuse or compare | Risk to exercise |
| --- | --- | --- |
| `lu-assets` at `94939c2`, LXFML reader and upconverter | v2/v4/v5 parsing and placement | Flattening loses grouping and legacy structure. Store the original verbatim. |
| `lu-assets` brick assembly and Model Tools viewer | Per-vertex bone selection, geometry readers and archive extraction | Partial skin support and missing primitive skips. A merged brick with a primary color cannot represent all material slots. |
| DLU `Bricks/UgcBricks.cpp`, `Model/UgcModel.cpp` | Primitive loading, transform math, material grouping and batching | The reference retries a finer LOD, uses the first v5 bone and can substitute black. Surface these differences explicitly. |
| DLU `Formats/UgcFormats.cpp` and `Processing/UgcJobs.cpp` | Shape construction, LOD groups, distances and per-LOD orchestration | A shape writer returns −1 for oversized geometry. Validate expected pieces, indices and triangles after readback. |
| `lu-assets` NIF and Havok writers | Raw NIF blocks and collision serialization | High-level LOD assembly still needed. Verify HKX root offsets and bounds. The MOPP writer leaves its code pointer empty. |
| LU Renderer `bf3fe79` | Object placement and preview | Check root transform behavior against the game. Shader 19 treats vertex alpha as emission control multiplied by a material factor. Alpha alone does not prove the desired appearance. |

Use the existing UGC service as a read-only comparison. The service can rely on client regeneration for HKX.
A spawned object alone does not demonstrate that the intended authored collision file was consumed.

### Updated dependency baseline

The CLI pins [lu-assets 94b21eb](https://github.com/LU-Rebuilt/lu-assets/tree/94b21eb4d2ece517ad9fe06a61396f567228e744).
The table above describes the older checkout. The pinned XML reader reports unmodeled entries.
Upstream [607b870](https://github.com/LU-Rebuilt/lu-assets/commit/607b870) corrected the HKX root offsets
and preserves supplied MOPP code. A tree without code can fall back to its child. Generating new MOPP
code and proving native collision are still separate concerns. Reproduce any older writer issue against
the pin before spending implementation time on it.

## Wonderland fixture observations

On 19 December 2026 the assembled client had 1,995 main and 39 supplemental geometry files in each LOD.
The earlier workspace audit found 13 overlapping LOD0 names with differing contents. The earlier palette
comparison found 32 changed RGBA entries and added ID 330. Recheck those values when the project changes.

Count each placed subpart separately. Entries below are vertices / triangles from primitive headers before
welding, remapping, optimization or splitting. They are fixture checks, not universal shape-count requirements.

| Source under `res/BrickModels/newcontent` | LOD0 | LOD1 | LOD2 |
| --- | --- | --- | --- |
| `garden_picnicbench.lxfml` | 752 / 724 | 528 / 500 | 304 / 276 |
| `3724_lego_dragon_sculpture.lxfml` | 568,275 / 522,506 | 411,101 / 365,306 | 246,030 / 190,996 |

All 3 bench and 1,534 Dragon parts resolved. All 178 Dragon decoration attributes consist of zero slots.
The bench has material lists including `38,0`. The Toolbox importer replaces secondary zeros with the base ID.
Both `3littlebricks.lxf` and `audreyplant1.lxf` contain `IMAGE100.LXFML`.

Direct design lookup on `40335_space_rocket_ride.lxfml` left 28 of 160 parts unresolved across 10 design IDs
in every LOD. This is a negative fixture for the present library, not a Rocket preset reference model.

## Visual and algorithm references

- Toolbox resets variation state per LOD and adjusts brightness using exponent 2.224, default variation 5%
  and material multipliers. Transparent opacity defaults to 58.82%. Its color conversions and the assembled
  palette both matter. Preserve the client's changed colors when evaluating corrections.
- Toolbox uses an overexposed world (strength 100,000) and thresholds mean face brightness at 0.01.
  Its optional vertex pre-pass defaults to 32 samples and 12 diffuse bounces. The UV bake defaults to 8
  samples per pixel, 8 diffuse bounces, five pixels between vertices and triangle-to-quad conversion.
  Uniform UV cells explain the uneven world-space coverage. DLU's 42 exterior views can miss deep recesses.
- The mature SDK defaults to 64 surface samples per square metre, 16 paths per point and 3 bounces after
  the primary segment. It uses seven anchors, independent sampling identities, geometric normals, position-
  dependent offsets and explicit occluders. It rejects degenerate transformed triangles. Its open-bottom
  fixture changes classification when diffuse continuation is enabled. These defaults do not set LU units.
- Toolbox separates the model processing and lighting operations. AO-only defaults to 64 samples and distance
  5, glow strength 3 and multiplier 2. Vertex smoothing is enabled where applicable and alpha is restored.
  Full-lighting reference settings are 256 samples and 3 fast-GI bounces. Keep these distinct from HSR and
  UGC image settings. Compare seams because Toolbox divides meshes before the lighting operation.

## Evidence and limits

Inspected the pinned GitHub files above through the GitHub connector. Read both scene files with Blender 3.1
in background mode with auto-execution disabled. Compared script and scene blob IDs, camera transforms,
light settings, world nodes and material graphs. No reference images were rendered.

Reviewed [LU Toolbox](https://github.com/Squareville/lu-toolbox/tree/fd02e3240e0dca106ecb10a0a4118650db369ca8/lu_toolbox),
the [standalone driver](https://github.com/Squareville/LU-Toolbox-Standalone/blob/main/lu_batch_driver.py),
[DLU UGC](https://github.com/DarkflameUniverse/DarkflameServer/tree/4d2c9071b6d6cd004f50a2895bf89cec4a293ba0/dUgcServer),
local `lu-assets`, LU Renderer and VASTFRAME-SDK at `8f236c171` under `Native/MeshProcessing`.
Inspected SDK source and tests without running them. Recounted local resource headers and XML directly.
Earlier figures are from the workspace's `LU-Studio-import-feasibility.md`. No new NIF, HKX, build,
gameplay, performance, redistribution or visual parity result is claimed.
