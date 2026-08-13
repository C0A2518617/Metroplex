# Save Compatibility

Session saves carry `ProductEdition`, `GameMode`, `BuildVersion`, and `SaveVersion`. Version 1 saves remain readable; new saves use version 2. Demo and Full builds share the same container and can continue the same city.

Writes use a temporary file, validation read-back, and platform atomic replacement. The previous valid file is retained as `.bak`. A corrupt or incompatible primary save produces the player-facing message `Unable to load save. Save data is corrupted or incompatible.` and then attempts the backup.

Slots are `autosave.mplxsave`, `quick.mplxsave`, and `manual.mplxsave` under the user save directory. Autosave cadence is settings-driven and does not alter simulation timing or RNG state.
