# COP2 development tracker

Updated 19 December 2026. [Plan](DEVELOPMENT.md) · [Design](DESIGN.md) · [Pending decisions](OPEN-QUESTIONS.md)

## Current state

The CLI and C++ core inspect trusted raw LXFML. They use the XML and LXFML readers from the pinned
[lu-assets source](https://github.com/LU-Rebuilt/lu-assets/tree/d679049653cf2acceb232dc822f63aaf36fbbbb2).
The dependency is isolated from the artist's working checkout. Replace the reader-only target with the
shared converter target when available.

| Stage | Status and next proof |
| --- | --- |
| 0. References | Source audit and UGC presets recorded. Capture baseline outputs and reference images locally. |
| 1. Plain CLI | Raw XML inventory works. Add LXF archive input, resolved client library and per-LOD geometry coverage next. NIF export pending. |
| Studio handoff | Ready to start after verified plain export. |
| 2. Materials | Pending palette and material fixture comparisons. |
| 3. Tracing | Pending CPU tracing and deterministic sampling tests. |
| 4. HSR | Pending multi-bounce mask tests and visual review. |
| 5. Lighting | Pending AO, glow, SuperEmissive Glow and client comparisons. |
| 6. UGC rendering | Pending BrickBuild, Car and Rocket image comparisons. |
| 7. Hardening | Pending untrusted input limits, cancellation, resource and performance tests. |
| 8. Release | Pending Windows and Linux distribution tests. |
| HKX | Independent late delivery. Verify the current upstream writer and client behavior without delaying visual work. |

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

The inventory counts part records, including unresolved designs. The Rocket remains a negative fixture
for the future library resolver. All three reported zero decorated parts, multi-bone parts and unmodeled entries.

## Working agreement

Keep this repository private during development. Work in tested increments and update the tracker with
evidence and remaining work. Make routine implementation decisions independently. Keep open design choices
in the decision backlog. Use independent implementations of the SDK algorithms by default. Keep private SDK
source, client data, machine configuration and credentials out of this repository. Review provenance and
licensing before adapting third-party code. The Darkflame fork is read-only.
