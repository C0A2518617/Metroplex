# Save Compatibility

Session saves carry `ProductEdition`, `GameMode`, `BuildVersion`, and `SaveVersion`. Versions 1 through 4 remain readable; new saves use version 5. Version 3 added partial interactive-tutorial progress, version 4 added the stable city identity used by the save library, and version 5 stores the selected tutorial course. Older saves migrate to the complete Your First City course. Demo and Full builds share the same container and can continue the same city.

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

World saves use Municipal Finance section v4 for the municipal-bond portfolio:
each issue retains its ID, remaining principal, fixed annual rate, issue fiscal
period, and term. Section v1-v3 saves with aggregate debt remain readable; the
loader represents that balance as one compatibility bond when play resumes.

Rail section v11 persists the logical line ID and fare for every service type.
Section v10 and earlier saves remain readable; each existing service migrates
to its own line with the default $2.50 fare. Section v10 added vehicle motion
and capacity, while section v9 added the station identity carried by
station-internal edges (`station_internal`, `station_id`, and
`station_track_index`). Older station-edge identity is rebuilt by the existing
migration path. The migration tests reduce a current v11 payload to real v3
and v2 byte layouts and load both through the public decoder.
