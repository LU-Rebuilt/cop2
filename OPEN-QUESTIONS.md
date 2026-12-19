# COP2 decision backlog

These items are unresolved. The [development plan](DEVELOPMENT.md) identifies the tests that inform them.

| Before | Decision needed | Evidence to collect |
| --- | --- | --- |
| GPU portability | Which additional devices and drivers can we support? | Run the Vulkan suite on ray-query-capable Linux hardware and additional vendors. Check memory pressure, device choice, fallback and output against Embree. |
| Automatic selection | When does GPU work repay initialization and transfer costs? | Benchmark cold and warm runs at multiple model sizes. Keep proposed speed targets provisional until measured. |
| Code reuse | What can be reused directly and what needs an independent implementation? | Source provenance, licenses, notices and upstream contribution expectations. Keep the project buildable from public dependencies. |
| Plain CLI | Final public API, flag names, TOML keys, JSON report version, job exit codes, overwrite policy and resource caps | Run the same job manually and from an unattended worker. Exercise cancellation and invalid archives. |
| LDraw coverage | Which additional part IDs, pivots and color mappings can we verify and redistribute? | Check the unresolved list against authored placements, native appearance and data provenance. Require a known base geometry mapping and a warning when omitting prints. |
| Model support | Exact rules for legacy assemblies, substitutions, absent material slots, missing LODs and flex | Compare client behavior, Toolbox and source fixtures. Preserve explicit diagnostics during unsupported cases. |
| NIF export | Default LOD ranges, cull distance, shader naming, root orientation and unit conversion for newly authored assets | Compare several functioning client assets and a known-size asymmetric test model. Authored ranges survive reimport. |
| Studio publishing | Project descriptor, writable repositories, ID ranges, legacy source linkage, shared render components and native LXF lookup | Test linked and ambiguous sources and rollback on a disposable project. |
| Materials | How should artistic corrections interact with modded RGBA and special material classes? | Compare edited material 194, added 330, mixed materials, glow, transparent parts and metallic surfaces. |
| Tracing | Offsets, density per square LU unit, path count, bounce limit, seed and quality presets | Validate Embree 4 portability and deployment. Compare SDK fixtures, memory and visible losses. |
| Lighting | Exact RGB and alpha encoding for emitters and receivers, material controls, smoothing and optional full lighting | Inspect shader 19 and native client output. Check unlit, ordinary and SuperEmissive modes with and without bloom. |
| UGC | Standalone NIF fallback for lost Glow data, transparent layer handling, asset-space pose and DDS encoding | Compare integrated and standalone renders against all pinned presets. Inspect alpha, compression, mip levels and actual client loading. |
| Physics | Which collision representations and packfile versions work for the target client and server? | Prove authored collision switches independently of the model. Check MOPP data, list bounds and filter settings. |
| Release | Numeric tolerances, CPU and memory targets, image comparison rules and deterministic output guarantees | Establish the baseline on both platforms before assigning thresholds. |

## CLI examples

These examples are implemented in the [development CLI](CLI.md). The collision example requires an HKX-enabled build.
The complete build example keeps the UGC preset explicit. The settings file can provide the client root.

```text
cop2 inspect Dragon.lxf --client ./Client
cop2 build Dragon.lxf --client ./Client --output Dragon.nif
cop2 build Dragon.lxf --client ./Client --output Dragon.nif --optimize
cop2 build Dragon.lxf --config project.toml --output Dragon.nif --optimize --collision Dragon.hkx --icon Dragon.png --preset brickbuild --report result.json
cop2 render Car.nif --preset car --output Car.png
cop2 render Rocket.nif --preset rocket --output Rocket.dds
```
