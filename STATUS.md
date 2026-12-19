# COP2 development tracker

Updated 19 December 2026. [Plan](DEVELOPMENT.md) · [Design](DESIGN.md) · [Pending decisions](OPEN-QUESTIONS.md)

## Current state

The CLI and standalone lu::brick target read LXF and LXFML, resolve client resources and build plain NIFs
with independent typed readback. They use the XML, geometry and NIF code from the pinned
[lu-assets source](https://github.com/LU-Rebuilt/lu-assets/tree/d679049653cf2acceb232dc822f63aaf36fbbbb2).
The dependency is isolated from the artist's working checkout. The current lu::brick target stays
inside COP2. [Phase 2](DEVELOPMENT.md#phase-2) will consolidate the library interface, add GPU support
and automatic ground placement, and benchmark optimizations. The current numeric ground option can miss
downward contact rays after origin bias.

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
| HKX | Fixed LOD0 mesh and authored box compounds passed readback and aperture tests on all three compilers. No MOPP acceleration. Native checks still pending. |

## Evidence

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
Check lighting with bloom controlled and verify the actual DDS. Swap the doorway, blocked and absent
HKX while keeping the NIF unchanged. Verify client and server collision separately. These steps,
Studio reimport, per-platform production limits and validation against untrusted uploads remain open.
The optional vertex pre-pass and general inventory renders remain deferred.

## Working agreement

Keep this repository private during development. Work in tested increments and update the tracker with
evidence and remaining work. Make routine implementation decisions independently. Keep open design choices
in the decision backlog. Use independent implementations of the SDK algorithms by default. Keep private SDK
source, client data, machine configuration and credentials out of this repository. Review provenance and
licensing before adapting third-party code. The Darkflame fork is read-only.
