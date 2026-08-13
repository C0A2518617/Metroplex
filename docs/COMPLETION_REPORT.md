# Visual Polish / Asset Expansion / Audio Vertical Slice

## Implemented

- Terrain/water/road/rail remain paged and instanced; building pages retain resident LOD and batch metrics.
- Generalized building catalog expanded to 20+ reusable archetypes with rectangle, L-shape, stepped, podium/tower, warehouse and pitched-house shape metadata.
- Materials retain BaseColor/Normal/ORM/Emissive slots, world-scale tiling metadata, category defaults and optional-map fallback resolution.
- Building shader now applies a bounded directional/hemisphere lighting baseline. Window lighting is derived from building ID, land use and day phase.
- Audio Runtime supports data-driven clips, built-in placeholder cues, category volumes, mute, missing-file fallback, representative spatial emitters and a 64-emitter safety cap.
- Production UI includes a Settings screen for audio levels and mute. Build and notification commands emit UI/build/notification cues through the runtime.
- Camera sanitization clamps NaN, invalid altitude, pitch and distance before terrain queries and picking.
- Demo mode uses the normal GameSession rules with configurable elapsed-tick limits, explicit ending states, retained saves, and Demo-to-Full continuation.
- Main Menu and Pause Menu are rendered player-facing flows with Continue/New/Load/Settings/Credits/Quit and Resume/Save/Load/Settings/Return/Quit actions.
- GUI playtest verified a fresh-user Main Menu → New Game → Pause → Settings → Save → Return to Main Menu flow; menu screens are simulation-quiescent and do not age a session.
- Demo mode disables only critical auto-pause so its timed ending remains reachable even when the starter city enters fiscal distress; Standard retains critical auto-pause.
- Normal terrain no longer displays hydrology diagnostic stream colors; those colors are now opt-in via `--hydrology-debug`.
- Shader-only rebuilds now synchronize generated CSO files into each executable's `bin/shaders` directory before packaging.
- The Golden Scene parcel fixture now uses the same 16-unit district scale as the starter road network, keeping residential/commercial/industrial silhouettes inside the default viewport.
- Session and city saves carry ProductEdition/GameMode/BuildVersion/SaveVersion, use validated atomic replacement, retain `.bak`, and recover corrupted primary saves.
- Settings persist below the platform user-data directory with default fallback (including malformed files); autosave is cadence-controlled and does not affect simulation determinism.
- Runtime asset lookup is executable-relative; Release packaging copies only runtime assets/shaders and validates manifests and developer-path absence.

## Validation

- Debug build and Release build succeed.
- Debug CTest: 7/7 passed, including DX12 smoke, lifecycle, building long smoke and fresh-process save validation.
- Release `metroplex_tests` passed.
- Demo Release build and CTest passed.
- Native GUI audit passed for Continue, Load, Settings, manual Save, Demo ending, and Demo → Full continuation; screenshots are retained under `out/gui-*.png`.
- Golden Scene documentation and the Near/Medium/Far DX12 capture set are present in `docs/VISUAL_GOLDEN_SCENE.md`, `docs/WORLD_SCALE.md`, `docs/VISUAL_STYLE.md`, and `out/visual-golden-*.png`.
- Portable Release capture confirms no magenta checker in the rendered building pages; direct build output intentionally retains the development fallback when assets are absent.
- City `--save-self-test` passed (capture/save/load/restore from a fresh startup); Demo ending serialization, Demo→Full compatibility and corrupted-primary backup recovery are covered by shipping tests.
- Fresh-process save create/load CTest passed; a copied portable package launched from a different working directory and passed DX12 smoke plus session and city `--validate-save`.
- Release lifecycle benchmark passed with `stable=true`, `deterministic=true`, and `save_continuation=true`.
- Release lifecycle benchmark passed for all 12 scenarios at both the shipping 64-tick gate and the 10,000-tick stability gate.
- Asset catalog, material fallback, window determinism, audio registry/missing fallback/emitter cap, UI settings and camera safety are covered by unit tests.

## Known limitations

- Audio Runtime is backend-neutral; platform playback (XAudio2/WASAPI) is intentionally deferred. Built-in cues provide production-safe event plumbing without shipping binary clips.
- Full PBR normal/ORM sampling and advanced shadow/AO passes remain outside the low-cost baseline; the fallback and shader interfaces are ready for a later renderer pass.
- Screenshot capture, VRAM telemetry and automated image regression remain validation tooling rather than gameplay dependencies.
