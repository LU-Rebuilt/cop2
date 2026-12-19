# COP2 development tracker

Updated 19 December 2026. [Plan](DEVELOPMENT.md) · [Design](DESIGN.md) · [Pending decisions](OPEN-QUESTIONS.md)

## Current state

The CLI and standalone lu::brick target read LXF and LXFML, resolve client resources and build plain NIFs
with independent typed readback. They use the XML, geometry and NIF code from the pinned
[lu-assets source](https://github.com/LU-Rebuilt/lu-assets/tree/d679049653cf2acceb232dc822f63aaf36fbbbb2).
The dependency is isolated from the artist's working checkout. The shared target lives in this private
repository until upstream integration.

| Stage | Status and next proof |
| --- | --- |
| 0. References | Captured Toolbox bakes and pinned 128 px renders locally for bench, micro car and rocket. V4 rocket normalized to v5 to avoid a reference transform defect. Car transparency needs visual comparison. |
| 1. Plain CLI | LXF and LXFML to NIF working. Asset viewer and native game checks outstanding. |
| Studio handoff | Ready to start after verified plain export. |
| 2. Materials | Seeded variation, stock corrections and effective-client overrides. Eight tests passed per compiler. Bench, micro car and Dragon material builds succeeded on Windows. |
| 3. Tracing | Pending CPU tracing and deterministic sampling tests. |
| 4. HSR | Pending multi-bounce mask tests and visual review. |
| 5. Lighting | Pending AO, glow, SuperEmissive Glow and client comparisons. |
| 6. UGC rendering | Pending BrickBuild, Car and Rocket image comparisons. |
| 7. Hardening | Pending untrusted input limits, cancellation, resource and performance tests. |
| 8. Release | Pending Windows and Linux distribution tests. |
| HKX | Experimental fixed LOD0 mesh and aperture tests passed on all three compilers. No MOPP acceleration. Native checks still pending. |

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

## Working agreement

Keep this repository private during development. Work in tested increments and update the tracker with
evidence and remaining work. Make routine implementation decisions independently. Keep open design choices
in the decision backlog. Use independent implementations of the SDK algorithms by default. Keep private SDK
source, client data, machine configuration and credentials out of this repository. Review provenance and
licensing before adapting third-party code. The Darkflame fork is read-only.
