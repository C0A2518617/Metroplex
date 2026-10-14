# Minamo Linux confirmation — 2026-10-14

Source: `C0A2518617/Metroplex`, branch `codex/systems-visibility-review`, SHA `96bb8c921d9fb3b5a87e1b66dbf52f44808b63af` (Minamo Building 10/10 Completed). Slot 46, revision 3, production placement seed 12541365197416228632, deterministic finish-0, scale 1. No building redesign or tracked source changes.

These are actual production-mesh reference renders in Blender 4.3.2 / Cycles CPU, 1280×720, 48 samples, seed 71, no denoising, daytime 12:00. They are not Windows/DX12 screenshots or acceptance evidence.

- `near-day.png`: complete building, ordinary ground-target gameplay camera; zoomed out enough to show the roof.
- `street-day.png`: maximum requested gameplay zoom (world height 2), with production terrain-clearance adjustment on flat ground. Oblique entrance detail; maximum zoom cannot show this entire building.
- `front-day.png`: front inspection camera, elevated target; diagnostic composition rather than normal ground-following gameplay.

All 14 textures bound to the exported mesh were decoded from real LFS objects and verified against Git source SHA-256, including all six Minamo textures. The renderer records actual bound texture names/hashes in `renders.json`; no LFS pointer placeholders or generated concept images were used. Textures are resampled to 512×512 to approximate the game's array resolution (Blender scaling differs from Windows WIC). Original source textures are untouched.

The existing high-commercial Cycles adapter was copied into the ignored capture directory. Capture-only additions: material alpha-mask cutoff for the new sign atlases, actual loaded-texture hashes, 512px texture scaling, 48 samples, higher transparent-bounce limit, and a larger neutral ground plane. Camera/export helpers link the unchanged production engine library. Geometry, UVs, material metadata, schedule visibility, placement scale and seed come from production code. The mesh has 9,865 vertices and 5,894 triangles.

Limitations: Cycles lighting, glass/reflections, indirect light and shadows differ from DX12. The adapter does not reproduce HLSL-specific surface wear, specialized material/interior effects, atmosphere, TAA or post-processing. Neutral ground only: no live city, terrain scenery, road traffic, pedestrians or UI. Night omitted because this path cannot faithfully validate DX12 night lighting. The ignored Windows `out/visual_review/minamo-user-polish-2026-10-13/DELIVERY.md` and its screenshots were not accessible or evaluated. No BAT scripts, Gemini APIs or external evaluators were run.

Validation: `cmake --preset web-ui-release` configured; `metroplex_high_commercial_review` and its engine library built with GCC 14.2. The full build preset cannot run on Linux because its `metroplex_web_ui_probe` target is Windows-only. `metroplex_high_commercial_46` CTest fails on unchanged source at `all previous current Near meshes unchanged` before export. A temporary capture exporter calls the same `build_growable_building_mesh` production function without modifying or bypassing the test in the repository. This capture is not a passing test claim.

Capture working files, logs, original attempts, texture proofs, mesh, helpers and render manifest remain under `out/visual_review/minamo-linux-2026-10-14/` in the saved Linux environment. Final images were opened and inspected before delivery.

## Camera values

|Image|World height|Distance|Pitch|Target|
|---|---:|---:|---:|---|
|near|90.000000|117.229008|1.020000|[0, 0, 0]|
|front|48.000000|62.522138|1.400000|[0, 16, 0]|
|street|9.281479|12.089540|1.400000|[-5, 0, 8.6]|

All cameras use the production 42° vertical FOV. The closest view requests world height 2; production flat-terrain clearance raises it to 9.281479 at pitch 1.4 rad, leaving eye clearance 2.054825 m.

## Delivered image hashes

- `near-day.png` (1,133,352 bytes): `49f7c01e0bcfe614b3812eac7053275b7e5a84ce8c28be3689a5368412fff3c8`
- `street-day.png` (1,641,878 bytes): `2e9517efbfb14635f430d776edf9e90d487932fdc6060ee6a868f129ae35671b`
- `front-day.png` (1,333,700 bytes): `c7ba191265db4daa29e7dcdac9eb08772786097717846cc5c1fa619d3c3942ec`

Library attachment upload was unavailable (authentication failure before file upload); these reviewed images are committed as exact-path non-LFS review-image exceptions. Existing game-asset LFS rules are unchanged.
