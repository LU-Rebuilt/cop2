# Format source overlay

This directory carries the format modules and LDraw test from the local lu-assets
`feature/brick-model-formats` commit `e3ff20d`, based on the pinned `d679049`. It keeps
a private checkout reproducible while those changes await upstream integration. No client,
third-party conversion table, LDraw primitive or reference asset is included.

The standalone shared build selects each upstream module when present. Otherwise it compiles
the corresponding source here as part of `lu_assets`. A parent supplying its own `lu_assets`
target must include both modules. After upstream integration, update the pin and remove
the fallback. Keep these files synchronized with the format branch until then.

The LDraw module reads model references and emits an in-memory LXFML 5.0 document. Its
caller owns filesystem access and client validation. The LXF reader extracts a bounded
root entry and checks its ZIP directory, size and checksum. COP2 enforces XML and job limits.
