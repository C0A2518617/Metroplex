# Save Compatibility

Session saves carry `ProductEdition`, `GameMode`, `BuildVersion`, and `SaveVersion`. Versions 1 through 3 remain readable; new saves use version 4. Version 3 added partial interactive-tutorial progress, and version 4 adds the stable city identity used by the save library. Demo and Full builds share the same container and can continue the same city.

Writes use a temporary file, validation read-back, and platform atomic replacement. The previous valid file is retained as `.bak`. A corrupt or incompatible primary save produces the player-facing message `Unable to load save. Save data is corrupted or incompatible.` and then attempts the backup.

New saves are grouped below `saves/cities/<city-id>/`. Each city has one
player-requested `city.mplxsave` and three rotating recovery files,
`autosave_0.mplxsave` through `autosave_2.mplxsave`. The opaque ID is persisted
inside the authoritative session and remains unchanged when the visible city
name changes. The WebView picker groups normal and recovery saves by visible
city name; it never sends a filesystem path back to native code.

The former root-level `autosave.mplxsave`, `quick.mplxsave`, and
`manual.mplxsave` files are legacy inputs. They remain readable (including a
backup-only `.bak`) and are shown as imports until that city is saved into the
new library. No legacy file is deleted during migration. Autosave cadence is
settings-driven and does not alter simulation timing or RNG state.
