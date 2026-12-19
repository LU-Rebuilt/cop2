# COP2 development tracker

Updated 19 December 2026. [Plan](DEVELOPMENT.md) · [Design](DESIGN.md) · [Pending decisions](OPEN-QUESTIONS.md)

## Current state

COP2 0.5.0 adds dashboard icon controls, PNG previews and modular assembly export.
Use this version or newer for the Wonderland UGC worker.

COP2 0.4.0 removes collision export from the CLI, configuration and C++ API.
Earlier collision results below describe archived builds. See [ownership](DESIGN.md#boundaries).

Windows Vulkan passed 19 tests and Linux CPU passed 18. The Windows package produced
byte-identical DDS files for three modular rockets and a seven-part car compared with
the archived build. Plain and optimized `3littlebricks.lxf` NIF and DDS outputs also
matched byte for byte. The old CLI flag and TOML key fail before output publication.

The CLI and standalone lu::brick target read LXF and LXFML, resolve client resources and build plain NIFs
with independent typed readback. They use the XML, geometry and NIF code from the pinned
[lu-assets source](https://github.com/LU-Rebuilt/lu-assets/tree/d679049653cf2acceb232dc822f63aaf36fbbbb2).
The dependency is isolated from the artist's working checkout. COP2 0.3.1 keeps lu::brick inside
the repository. Plain and optimized jobs share [cop2::run_job](include/cop2/job.h). The CLI owns
files and publication. Optional Vulkan tracing accelerates HSR and lighting. Automatic ground uses
the transformed LOD0 minimum for every LOD and blocks biased downward contact rays. Ground defaults
to off. See the [Phase 3 plan](DEVELOPMENT.md#phase-3) and [CLI guide](CLI.md).

| Stage | Status and next proof |
| --- | --- |
| 0. References | Captured Toolbox bakes and pinned 128 px renders locally for bench, micro car and rocket. V4 rocket normalized to v5 to avoid a reference transform defect. Retained glass instead of replicating the missing layer. |
| 1. Plain CLI | LXF and LXFML to NIF working. Hidden LU Renderer checks passed. Native game checks outstanding. |
| Studio handoff | Ready to start after verified plain export. |
| 2. Materials | Seeded variation, stock corrections and effective-client overrides. Eight tests passed per compiler. Bench, micro car and Dragon material builds succeeded on Windows. |
| 3. Tracing | Embree CPU path passes nearest-hit, origin bias, transparency, scale and cancellation checks. |
| 4. HSR | Per-LOD masks tested on enclosed, protruding, open-bottom, bent, narrow-slit, ground and protected-volume cases. |
| 5. Lighting | AO, direct glow and SuperEmissive Glow implemented. LU Renderer verified shader selection. Native appearance pending. |
| 6. UGC rendering | All three presets compared with the pinned scene. Car glass differs. See measurements below. |
| 7. Hardening | Ray and geometry limits, Linux interrupt, publication rollback and repeatability tested. Use trusted inputs only. |
| 8. Release | Development ZIP and TGZ built, extracted, smoke-tested and verified on x86-64. |

## Decal compatibility, 19 December 2026

COP2 0.3.1 keeps the plain geometry, omits decal artwork and identifies affected parts in
the JSON warnings. Empty slots remain quiet. LDraw supports mapped decoration records and
two-character print codes on known base parts. Unsupported geometry still fails.

The Windows and Linux NUC plain-build sweeps each completed 9,471 of 10,012 files, up from
9,413. Each input matched across platforms on status, warnings and successful LOD counts.
Each platform retained all 9,413 of its previous successful NIF CRC32 values. All 58 new
successes issued a decal warning. They include 50 LXFML files, five LXFs and three MPDs.

| Outcome for the 146 prior LXF/LXFML decal failures | Files |
| --- | ---: |
| Converted with warnings | 55 |
| Missing client designs | 74 |
| Missing transform or unsupported flex | 9 |
| Unknown material | 7 |
| Missing base material | 1 |

Counts reflect the first remaining diagnostic. Synthetic cases cover 4.0 surface overrides,
5.0 slots, archive input, quiet zero IDs and identical NIF and icon bytes with decals omitted.
Three recovered real models also produced optimized NIF, HKX, DDS and comparison sheets on
Windows. Native collision remains unverified. The 0.3.0 measurements below are historical.

## Phase 3 results, 19 December 2026

The 0.3 CLI derives requested output names from the outer source filename. The input directory
is the default. A common output directory can redirect the set and each individual file can
have its own path. The [format overlay](shared/upstream/README.md) carries the lu-assets LXF and
LDraw modules while the upstream work is on a local feature branch.

### Plain model coverage

Each row counts files, including duplicate models in different collections. A successful build
requires client resources, assembly, NIF export and typed readback. The Windows CPU package
ran against the assembled Wonderland client and used a locally supplied Studio mapping for LDraw.
The pre-legacy baseline ran the 9,968 XML and archive files with the same client.

| Inputs | Files | Successful NIFs |
| --- | ---: | ---: |
| Wonderland LXFML and LXF | 2,524 | 2,426 |
| Squareville LXFML and LXF | 7,444 | 6,984 |
| Squareville LDR and MPD | 12 | 2 |
| Official Model Repository LDR and MPD | 32 | 1 |
| Total | 10,012 | 9,413 |

The NUC repeated all 10,012 plain builds at low priority with GCC. Every per-source result
category and all successful LOD triangle counts matched Windows. Of the 9,413 successful
builds, 4,703 had differing NIF CRC32 values. The 17 gallery fixtures used for byte comparisons
had equal file lengths and 24,118 differing bytes out of 109,929,921. The exact cause of each
difference was not established. Treat byte equality across compilers as unverified.

LXF and LXFML coverage increased from 9,388 to 9,410, with no previously successful source
failing. All 8,436 previously successful 5.0 outputs retained their NIF checksums. Of the 952
previously successful 4.0 inputs, 885 checksums changed after composing group transforms
and rebuilding poses at double precision. This includes rounding changes. A changed checksum alone does not establish correct placement.

The 558 remaining XML/archive failures include 334 missing design cases, 146 decorations,
41 unknown materials, 16 missing transforms or flexible parts, 11 missing base colors,
eight invalid or nonnumeric design fields, one invalid rotation axis and one empty model.
The 146 decal rejections remain in the measured totals for comparability. Decal rendering is
outside the development scope.
The five successful client 2.1 models include the Ninja Detector. The loader recognizes the
verified 75535 rigid tube assembly when its exact component pair is missing and reports the
replacement. Ninja Training Mech has no material on part 56. No default color was assigned.

For the 44 LDraw files, eight translated and three built against the client. Five translations
still required missing client designs. The first errors in the other 36 files were 24 missing
part transforms including printed variants, eight raw geometry cases, three duplicate sections
and one unresolved color. No external conversion table is bundled. External references stay
under the input tree. MPD names, transformations, inherited colors, mirrored placements, cycles,
archive limits, explicit mapping overrides and direct vs translated builds have regression tests.
A manually authored 3005 placement produced the same NIF checksum as the corresponding LDraw input.

### Rendering and deployment

The optional PNG uses two black panels of orange lines and a UGC beauty panel. An enclosed
triangle regression verifies interior visibility and removal. The 512 px beauty render matched
the bench icon byte for byte outside the title area on Windows and Linux for BrickBuild, Car
and Rocket. The private gallery contains 19 sheets with 64 samples and framing 1.27. Counts
match the exported LOD0 geometry and mask totals. A 17-model subset also built on the NUC,
with matching triangle counts across all LODs. Four of those ran optimized comparisons there.

MSVC passed 19 Vulkan, 18 CPU and 11 tracing-disabled tests. The Linux GCC build passed 18 and
skipped the unsupported GPU hardware test. Linux Clang passed 18 CPU tests. Both variants on
each OS passed extracted package checks for outputs, format round trips, optimization, collision
and backend selection. The four archive checksums verified. The CPU-only build also works with the
local lu-assets module sources in place of the overlay. Native game and server checks remain open.
The gallery and corpus are development evidence. They do not establish fidelity for every model.

## Phase 2 results, 19 December 2026

### Replay

Used the Windows Release CLI from `5e81de0` and 0.2.0 against the same assembled client, without
a separate palette baseline. Each job starts a fresh process, including device startup, validation
and publication. OS caches may be warm. Optimized jobs write the NIF, original-order masks and 128 px
icon. Default seed, ground off, automatic workers and automatic backend unless specified. Timing
varies with machine load. These observations are development measurements, not performance targets.

| Optimized example | Baseline ms | 0.2.0 ms | Selected tracing |
| --- | ---: | ---: | --- |
| Bench | 514 | 594 | CPU |
| Three bricks | 587 | 617 | CPU |
| Plant archive | 824 | 594 | CPU |
| Micro car | 337 | 467 | CPU |
| Rocket, normalized | 1308 | 1040 | RTX 4080 |
| Mixed materials with SuperEmissive Glow | 639 | 619 | CPU |
| Dragon Sculpture | 17332 | 1571 | RTX 4080 |

Dragon plain export took 497 → 545 ms. Optimized wall time improved about 11× with automatic
selection. Process peak resident memory rose from 164 to 358 MB, excluding separate device memory.
HSR took 991 ms including 266 ms of device startup. LOD0 upload, acceleration build, dispatch and
readback took 13.9, 9.4, 92.9 and 3.6 ms respectively. Lighting across all LODs took 72 ms.
Four CPU workers with automatic device selection took 1.38 s. Smaller models can regress because
the new exterior check has a fixed cost. The provisional crossover is described in [CLI.md](CLI.md).

### CPU work

In three paired Windows Dragon replays with automatic workers and CPU tracing, baseline times
were 20.06, 20.32 and 20.79 s. New times were 19.39, 19.77 and 20.01 s. The median improved
2.7%. An independent four-worker run regressed from 94.46 to 115.87 s. Load was uncontrolled.
There is no consistent CPU speedup across these settings.
The last segment of an unprotected path only needs an occlusion query. AO can also skip hit
attributes without emitters. The seven CPU cases gave byte-identical artifacts immediately before
and after those shortcuts. The CPU reuses its acceleration structure for exterior protection.
An AVX2 trial finished in 16.10 s but changed masks, so the default instruction set stayed unchanged.

- Dragon LOD0 at four workers took 49 ms to build its scene. Vertex probes took 50 ms for 567,957
  distinct in-mesh indices and flagged 33,012 candidate faces. Edge probes took 81 ms for 1,062,727
  pairs and flagged 27,232. At least 94% of baseline LOD0 rays went to fully removed faces. Early
  retention cannot eliminate that work. Kept both experiments in the optional `cpu_study` target.
- In a 1,024-copy tiled test, instancing reduced setup from 12.85 to 0.96 ms. A million vertical
  queries took 65.59 vs 63.70 ms with 284,293 hits each. This isolated setup result does not
  establish a benefit for assembled, filtered models. Production still traces expanded geometry.
- Median assembly time over 11 alternating uncached and cached imports fell from 7.64 to 5.82 ms
  for three bricks, 6.07 to 4.36 ms for the bench and 77.99 to 74.35 ms for Dragon. The caller owns
  the cache. Tests cover replacement of the palette and primitive data.

### Fidelity and coverage

All 14 plain outputs matched baseline bytes. Worker counts 4 and automatic produced identical NIF,
mask and PNG bytes within the final Windows run. All seven optimized silhouettes matched the baseline
at alpha 128. GPU floating-point intersections and sampling can change individual decisions.
Dragon kept 1,268 / 1,310 / 1,098 additional faces and removed 511 / 478 / 362 others relative to
baseline. Final triangle counts were 111,275 / 83,047 / 53,393. Mean absolute RGBA change was
0.14 on a 0–255 scale. The largest mean across the seven icons was 0.22 for Rocket.

The independent `measure_visibility` check traces 32 spherical views at 193 × 193 for each LOD.
Across 5,860,809 front-facing opaque hits, 245 previously missing samples were recovered and no
new misses were detected. Both versions missed 43 samples (Rocket 7, Car 24, Dragon 12).
These are ray counts, not distinct triangles. Finite testing cannot rule out holes in other views.

Compared the final NIFs rendered on Windows and Linux against the pinned Squareville images from
the Toolbox reference set below. Same alpha threshold and premultiplied RGB metric as Phase 1.

| Preset | LOD0 COP2 / Toolbox | Intersection over union | RGB error Windows / Linux |
| --- | ---: | ---: | ---: |
| BrickBuild | 647 / 672 | 99.53% | 0.977 / 0.977 |
| Car | 2065 / 1999 | 95.52% | 15.793 / 15.795 |
| Rocket | 9110 / 8944 | 99.35% | 2.484 / 2.484 |

Windows MSVC passed 18 Vulkan tests, 17 CPU tests and 10 tracing-disabled tests. Linux GCC passed
17 tests and skipped the hardware test on the NUC. Linux Clang passed all 17 CPU tests. The Intel
GPU lacked the required ray queries. Automatic CPU fallback and explicit GPU failure worked.
The NUC completed the four-worker Dragon in 109.96 s at 248 MB with 110,986 / 82,708 / 53,126
triangles, matching the Windows CPU counts. Only Windows RTX 4080 ran the hardware tracing tests.
Those cover masks, ground, protected volumes, lighting, cancellation and limited memory.

Both CPU and Vulkan packages on each OS passed extraction, smoke, optimized integration, collision
and backend checks. All four SHA-256 files verified. Development packages are local. Client data
and reference artifacts stay outside Git. Use `tools/benchmark.py`, `tools/compare.py`,
`tools/test-optimized.py` and `tools/test-backend.py` for private replays.

## Phase 1 evidence

Four CTest cases passed on MSVC 19.43, GCC 11.4 and Clang 23 on x86-64. The tests cover a synthetic
multi-part model with decoration slots, no parts, malformed XML and a missing file. Windows used Ninja
and both the normal dependency fetch and the offline override. Linux used the same pinned reader sources
offline. Use `bash tools/test-linux.sh` on an isolated Linux builder with both compilers on PATH.
Set `LU_ASSETS_SOURCE` to an absolute source directory for offline use. Keep host configuration outside Git.

Windows inventory checks against the local Wonderland client

| Model | Bricks | Parts | Unique part designs |
| --- | ---: | ---: | ---: |
| Picnic bench | 3 | 3 | 2 |
| Dragon Sculpture | 1,530 | 1,534 | 43 |
| Space Rocket Ride | 160 | 160 | 58 |

Six tests passed on each compiler after adding the source and NIF suites. Both Linux compilers and Windows
exported the Dragon, bench and both example archives. The Dragon has 14, 12 and 9 shapes with all expected
triangles preserved. Grouping opaque meshes by UV layout reduced an initial 297 shapes per LOD.
Niftools independently read the bench with 724, 500 and 276 triangles. Windows integration tests checked
repeatability, TOML ranges, report contents and refusal to overwrite. The Rocket reports the ten missing
designs and leaves the previous output intact. Real flex, decorations and legacy overrides fail explicitly.
Glitter uses a diagnosed fallback. Use trusted inputs during development.

### Optimization and release checks, 19 December 2026

14 CTest cases passed on Windows MSVC and Linux GCC and Clang with collision enabled.
A separate MSVC build with tracing and collision disabled passed its eight tests.
Both integration scripts passed with all three compilers. The unpacked MSVC ZIP and GCC TGZ
also passed the optimized bench integration suite including both collision paths. Archive
SHA-256 files matched. Artifacts are local development builds. No game data goes in the packages.

Run `python tools/test-optimized.py path/to/cop2 path/to/Client --dragon` against a private
client. Omit the final switch for the smaller suite. Tests include byte-identical bench output
with one and two workers, readback via standalone DDS rendering, mask arithmetic, invalid settings,
budget exhaustion, interruption on Linux, mesh and box collision swaps and unchanged prior outputs.
For the bench, mask, NIF and image matched across worker counts. Windows and Linux produced matching
bench NIF and RGBA checksums. Some plain and optimized models have different bytes across platforms.

| Dragon | Windows MSVC | Linux GCC |
| --- | ---: | ---: |
| Plain triangles, LOD0 / 1 / 2 | 522506 / 365306 / 190996 | 522506 / 365306 / 190996 |
| Optimized triangles, LOD0 / 1 / 2 | 110518 / 82215 / 52657 | 110518 / 82215 / 52657 |
| Four workers including mask and icon | 116.2 s | 114.5 s |
| Peak resident bytes | 152174592 | 200060928 |

These are single development runs with other work on the machines. Windows automatic worker
selection without mask or icon finished in 22.6 s. A separate comparison of Windows automatic
workers and Linux four workers found identical masks across every LOD. The two NIFs differed in
3500 of 14607047 bytes. Only two RGBA channel values differed in the 128 px renders, maximum delta
3/255, with identical alpha. Do not assume binary reproducibility across compilers.

### UGC evidence

For a common effective client and clean palette baseline, optimized Windows builds used seed zero,
128 px, 16 samples, default framing and preset cameras. The Linux comparison rendered these same
NIFs through the standalone path. Intersection over union uses alpha at least 128. Error is mean
absolute premultiplied RGB difference on a 0–255 scale. Reference images are the pinned Squareville
scene with Toolbox models. These measurements are observations, not acceptance thresholds.

| Preset | LOD0 input → COP2 / Toolbox | Mask overlap with reference | RGB error Windows / Linux |
| --- | --- | ---: | ---: |
| BrickBuild, picnic bench | 724 → 647 / 672 | 99.53% | 0.977 / 0.977 |
| Car, micro vehicle | 4004 → 2057 / 1999 | 95.52% | 15.792 / 15.795 |
| Rocket, normalized | 27879 → 8995 / 8944 | 99.35% | 2.683 / 2.683 |

Every tested preset matched the silhouette of its materials-only control at this resolution.
Other views and small openings can still expose losses. The reference Car shader reads a missing
Lit layer on glass. COP2 preserves transparent surfaces. Integrated and standalone Windows renders
had identical thresholded silhouettes and at most 0.006 mean RGB difference on these models.
The CPU renderer approximates the scene lights and shading. It lacks Cycles indirect lighting
and denoising. Do not infer parity for every material or lossless reconstruction of Glow.

### Renderer and native limits

Hidden Direct3D 11 viewer checks opened the optimized Dragon upright and rendered three bench
exports with distance ranges chosen to select each LOD. The viewer reported two opposed triangles
in both plain and optimized bench geometry, and four in the optimized Dragon. No automatic flipping
was applied. A local bench variant using material 50 on the seat recorded 421, 307 and 161 receiver
vertices. Loose NIFs fell back to shader 1. In a disposable res directory with a copy of the FDB
and an existing Multishader asset path, the viewer resolved S01 and S72 in ordinary mode and S19
on all three levels in SuperEmissive mode. The installed client and database were untouched.

Native acceptance remains separate. In a disposable project register a fresh LOT with shader 100,
preserve the source, build matching client and server data, enable GM level 8 and spawn the prop.
Check lighting with bloom controlled and verify the actual DDS. These steps,
Studio reimport, per-platform production limits and validation against untrusted uploads remain open.
The optional vertex pre-pass and general inventory renders remain deferred.

## Evidence and limits

The measurements above use local trusted inputs. See the [reference audit](REFERENCE-AUDIT.md),
[synthetic tests](tests) and [replay tools](tools). Hardware coverage is limited to the devices
listed above. Native game and untrusted asset handling remain unverified.

### Working agreement

Keep this repository private during development. Work in tested increments and update the tracker with
evidence and remaining work. Make routine implementation decisions independently. Keep open design choices
in the decision backlog. Use independent implementations of the SDK algorithms by default. Keep private SDK
source, client data, machine configuration and credentials out of this repository. Review provenance and
licensing before adapting third-party code. The Darkflame fork is read-only.
