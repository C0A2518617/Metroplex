# Save Compatibility

Current for Metroplex 0.1.0 on 2026-09-08.

The packaged city container is version 1. It combines the authoritative session and world payloads and verifies them before replacing an existing city. Session saves use version 6; versions 1 through 6 remain readable. World saves use format 20 and accept formats 14 through 20. Demo and Full builds share the same container.

Writes use a same-directory temporary file, validation read-back where the city-save layer applies it, and platform atomic replacement. The destination is never deleted before replacement. A failed replacement preserves the last known-good destination, and city saves also retain the previous verified generation as `.bak`. A corrupt or incompatible primary produces `Unable to load save. Save data is corrupted or incompatible.` before backup recovery is attempted.

New saves live below `saves/cities/<city-id>/`. Each city has `city.mplxsave` plus three rotating recovery files, `autosave_0.mplxsave` through `autosave_2.mplxsave`. The opaque city ID survives visible city-name changes. The save picker sends IDs to native code and never accepts filesystem paths from WebView content. Legacy root-level `autosave.mplxsave`, `quick.mplxsave`, and `manual.mplxsave` files remain readable imports and are not deleted during migration.

Each successfully written city save also has a small `.meta` sidecar used by the save picker. It contains only catalog fields such as city identity, visible name, date, population, and structure counts. The sidecar is bound to the save file's size and high-resolution modification token, carries its own checksum, and is replaced atomically. Missing, stale, or corrupt metadata never blocks loading: Metroplex decodes that save once, rebuilds the sidecar when the folder is writable, and uses the verified save or its `.bak` recovery generation. Sidecars are caches rather than part of the city save format and can be deleted safely.

## Current world sections

| Section | Version | Compatibility note |
|---|---:|---|
| World, Roads, Migration, Sewage, TransportDemand, GoodsFlow, Corridors | 1 | Base layouts |
| UtilityFacilities | 2 | Adds editable pocket parks and station plazas; older layouts remain readable |
| Terrain, Zoning, HousingLandUse, Water, Power, Civic, Outcomes, BuildingDevelopment | 2 | Older section layouts are migrated where present |
| ParcelBuildings | 3 | Includes growable asset revision bindings; older bindings receive safe defaults |
| Economy | 4 | Includes office and public-safety feedback added after earlier layouts |
| LandValue | 4 | Includes expanded civic and property signals |
| Chronology | 5 | Includes policy and construction histories while retaining original metric indices |
| MunicipalFinance | 6 | v4 added bond portfolios, v5 citizen fees/support, v6 current/previous monthly cash-flow ledgers |
| Rail | 11 | v9 added station-edge identity, v10 vehicle motion/capacity, v11 logical line IDs and per-service fares |

Rail v10 and earlier services migrate to individual logical lines with the default $2.50 fare. Older station-edge identity is rebuilt by the migration path. Municipal Finance v1-v3 aggregate debt migrates to one compatibility bond. Finance sections before v6 reconstruct a safe current ledger from the persisted balance and pending capital expenditure.

Session version 3 added partial tutorial progress, version 4 stable city identity, version 5 the selected tutorial course, and version 6 sustained programme progress and completion timestamps. Versions before 6 initialize the three City programmes to a three-month duration; already-completed legacy objectives remain complete and their stale final progress sample is normalized before v6 validation. Older tutorial sessions migrate to the complete **Your First City** course and initialize missing partial fields safely.

Compatibility tests cover current round trips, public decoding of reduced legacy layouts, corrupt/truncated input, unsupported versions, bounds, invalid references, atomic replacement failure, backup recovery, and live restoration without mutating the active city on failure.
