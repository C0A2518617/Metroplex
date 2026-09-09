# Completion Report

## Perspective Camera / World Surface (2026-08-15)

### Implemented

- Normal play now uses a 42-degree perspective orbit camera from Close through Metropolitan. WASD and right-drag pan in the yaw basis, the wheel zooms continuously, and Q/E rotates horizontally. During building/facility/station placement, middle-drag continuously rotates the preview while its ground position follows the pointer. Orthographic projection remains an explicit map/debug path.
- Camera target and eye collision follow the same read-only render surface: resident terrain, then stored edited terrain outside render residency, then the procedural bilinear surface. A bounded iterative eye-ground constraint preserves clearance even when changing orbit distance moves the eye over a ridge. Camera rendering does not change authoritative simulation or save state.
- The four corner rays define the current ground footprint. Detailed Terrain, the snapped 97 x 97 Overview Terrain core, and its downward horizon curtain form an ordered coverage chain; the overview remains available while detailed LOD pages stream or swap.
- Detailed and overview terrain share world-space material inputs. In overlap bands the overview uses a no-depth-write pipeline, preventing coarse triangles from occluding detailed terrain. District-to-Metropolitan fog unifies terrain, water, roads, rails, buildings, urban density, and hubs into the blue-gray horizon.
- Raised detailed-water pages are Close-only. Block and farther bands use continuous Overview water and release detailed-water GPU pages and pending stream work; returning to Close reconstructs the required pages from retained terrain/hydrology state. Broken Rolling/Ridge headwater quads remain suppressed while coherent Coastal and River Valley water remains visible.
- Overview road and rail work is bounded to the current overview rectangle. Source-index selection, line clipping, station filtering, and a hash of the clipped overlay payload make in-bounds height changes refresh GPU geometry without making cost depend on out-of-bounds topology.
- Static GPU data uses fence-retired, capacity-bounded DEFAULT and upload pools. Pending-copy cancellation preserves resource-state invariants, and telemetry reports counts and bytes for live, retired, and pooled DEFAULT resources plus pooled, pending, and all frame-slot in-flight upload resources.
- The fixed benchmark uses the normal residency radius/keep policy to traverse the same 180 m Close corridor three times: focus + 180 m to focus at -60 m/s, back to +180 m at +60 m/s during a six-second warm-up, then to focus at -36 m/s during the five-second measured pass. Repeating the exact Terrain/Water capacity distribution exercises regeneration/upload of the same pages after normal keep eviction plus existing-buffer reuse, without pre-allocating an enlarged resident set. Shared constants define the six-second warm-up and 46-second schedule. Current-frame timing belongs to the segment that performed the work, and synchronous capture frames are excluded. The run validates the exact 14 non-empty segments, five distinct non-UI captures, HUD/JSON camera and draw metadata, perspective ground coverage, p99/transition gates, correctness counters, total resource bounds, and moving/stopped late plateau.

### Validation

- Release CTest: 7/7 passed in 6.21 s, including unit, determinism, lifecycle, save, long-building, and DX12 smoke tests.
- Debug was rebuilt from the final sources with `/W4 /WX`; Debug CTest: 7/7 passed in 78.70 s.
- Direct Release `metroplex.exe --smoke-test --flat-terrain`: passed with exit code 0.
- Unit coverage includes perspective finite/inverse projection, divergent rays and legacy orthographic behavior; flat/ridge eye clearance; shared page edges; LOD coverage fallback; maximum-yaw footprint containment; pan-without-rebuild; localized terrain edits and overview invalidation; render-residency-independent save bytes/load hash; and unchanged authoritative simulation hash after render work.
- The formal Release renderer benchmark ran three times at 1920 x 1080, Medium, VSync off, fixed seed `5567949226808200280`, and the River Valley fixture on an NVIDIA GeForce RTX 3080 (driver `32.0.16.2002`). The executable SHA-256 was `b6d664ee886956f5ab768c079e7229cdc534d27c13ca32c7751656bdabe8fc99`.
- Every raw run and the aggregate report `correctness_failed=false`, `performance_failed=false`, `resource_plateau_failed=false`, and `validation_failures=[]`. Aggregate min/median/max values exactly reproduce all three raw runs. Terrain holes, invalid pages, and NaN detections are zero; Block transition's 4 / 3 / 4 fallback frames retain the Overview-only safety surface while detailed LOD swaps.
- Worst raw p99 was District transition Run 2 at 13.4468 ms; the three raw values were 13.0196 / 13.4468 / 9.6418 ms and their median was 13.0196 ms (16.67 ms budget). Worst transition and overall maximum was City transition Run 2 at 23.1659 ms; District transition had the worst median maximum at 18.1595 ms (33.3 ms budget).
- Maximum GPU-buffer footprint was 668 resources and 8,883,200 bytes (Run 1/3; Run 2 used 8,670,208 bytes). Across the final quarter of all 30 moving/stopped phase-runs, 40,795 samples had 0 creation frames and 0 non-UI creations.
- All 15 stopped captures have matching JSON/BMP trailers, HUD metadata, valid perspective footprints, complete overview coverage, and final-frame identity. Each run reproduces five distinct non-UI hashes (`f7f9ad9dc3ec47f5`, `fef31acd238d6924`, `ca3fe16bca9183fc`, `c4c25caaa1871ef5`, `ccff010565af26ec`); Close is 104 draws / 62,540 triangles, City 2 / 29,534, and Metropolitan 2 / 29,496.
- The final Run 3 BMPs were inspected at 1920 x 1080. The River Valley surface and water remain continuous across all bands, Close has no resident-water page outline, City/Metropolitan overlays are intentional and bounded, and no world backside, finite overview edge, black side margin, ground hole, page crack, severe Z-fighting, unexplained blue fragment, band mislabel, or stale HUD was visible.
- Reproduction conditions, every raw timing triple, resource metrics, camera/coverage values, all 15 hashes, and the preserved old-baseline comparison are recorded in `benchmarks/CAMERA_WORLD_SURFACE_BASELINE.md`.

### Known limitations

- Orthographic projection is retained as an engine-level map/debug mode; a separate player-facing map screen is not part of this phase.
- The far representation intentionally uses aggregate density/hub and major-network geometry rather than retaining local buildings and streets at City/Metropolitan scale.
- No acceptance-blocking renderer, coverage, performance, or correctness issue remains in the fixed benchmark configuration.

## Visual Polish / Asset Expansion / Audio Vertical Slice

## Implemented

- Terrain/water/road/rail remain paged and instanced; building pages retain resident LOD and batch metrics.
- Generalized building catalog expanded to 20+ reusable archetypes with rectangle, L-shape, stepped, podium/tower, warehouse and pitched-house shape metadata.
- Materials retain BaseColor/Normal/ORM/Emissive slots, world-scale tiling metadata, category defaults and optional-map fallback resolution.
- Building shader now applies a bounded directional/hemisphere lighting baseline. Window lighting is derived from building ID, land use and day phase.
- Audio Runtime supports shipped effects and ambient loops through XAudio2, category volumes, mute, missing-file fallback, representative spatial emitters and a 64-emitter safety cap. The click sample is UI-confirmation-only. Train motor, regenerative-braking, wheel/rail/body and aerodynamic sound are synthesized from live rail speed and acceleration, with seam-safe loops, smoothed pitch/gain and stable near-field stereo. The supplied level-crossing WAV is converted to a positional warning loop and triggered from the exact rendered crossing coordinates.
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
- Asset catalog, material fallback, window determinism, audio registry/missing fallback/emitter cap, motor-acoustic response, UI settings and camera safety are covered by unit tests. The XAudio2 audio probe validates effects, six ambient layers, the level-crossing loop and procedural train voices against staged release assets.

## Known limitations

- The six adaptive BGM states remain silent placeholders until licensed music tracks are supplied. Effects, ambience and procedural rail traction are playable through the Windows XAudio2 backend.
- Full PBR normal/ORM sampling and advanced shadow/AO passes remain outside the low-cost baseline; the fallback and shader interfaces are ready for a later renderer pass.
- Screenshot capture, VRAM telemetry and automated image regression remain validation tooling rather than gameplay dependencies.
