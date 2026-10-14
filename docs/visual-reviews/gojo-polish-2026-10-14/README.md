# 五条ビル / Gojo revision 4 — Linux comparison

Gojo slot 45 now has floor-specific privacy treatments and sign widths, a smaller sleeve sign explicitly serving **4F 居酒屋 三平**, and a separate **2–6F 共用入口** with a floor directory, visible elevator doors and stair cue. The ground restaurant remains **1F 五条食堂**. The oversized OPEN board becomes the 2F office sign. Side ceramic colours now sit within one restrained clay palette; existing parapet runoff and a downpipe streak provide localized wear.

The six-storey silhouette, rooftop tank, equipment, original building title and tenant typography remain. Revisions 1–3 and Minamo are unchanged. The existing retail pedestrian route remains at x=-1; the new common lobby has a verified continuous 1.6 m clear approach. The elevator/stair detail is visual, not a new simulation system.

- Before source: `8fff6e2ac4a4b1f0f24c1d1f16df60744a546bff` (Gojo revision 3).
- After source: `ee24e680109e0c299756ad608eedb1625f00eec3` (Gojo revision 4).
- Branch: `codex/systems-visibility-review`.

## Reviewed images

[Whole-building comparison](gojo-oblique-comparison.png) · [Entrance comparison](gojo-entrance-comparison.png) · [After, standalone](gojo-oblique-after.png)

![Gojo whole-building comparison](gojo-oblique-comparison.png)

![Gojo entrance comparison](gojo-entrance-comparison.png)

Each comparison contains the original, unscaled 900×1000 before and after pixels, with only a 40px label strip added. Both views were visually inspected. The front view intentionally crops the roof to show the entrance detail.

## Rendering and real textures

Blender **4.3.2 Cycles CPU**, 48 samples, fixed seed 71, no denoising, six bounces, daytime 12:00. The production `build_growable_building_mesh` Combined layer supplies the geometry, UVs, material flags, default deterministic appearance and visibility. Scale 1, seed `13327767708695728069`, finish-0. Before/after cameras, resolution and lighting are identical. Sanitized RoadCamera values are in [cameras.json](cameras.json); these are diagnostic reference captures, not live DX12 screenshots.

All **seven bound texture images** were decoded from actual image bytes and matched to their Git LFS SHA-256 OIDs. The existing five textures are concrete, sprayed mortar, waterproof roof, warm brick and walnut. Two new native Noto Sans CJK typography atlases carry the wayfinding and directory; no generated concept image or evaluator was used. Texture slices are resized to the existing runtime 512×512 convention. See [texture verification](texture-verification.json) and [capture evidence](capture-evidence.json).

Cycles approximates glass, emission and indirect shadows. It does not reproduce the native GPU surface-wear shader, DX12 postprocessing/TAA, city context or GPU performance. No new night acceptance claim is made. Windows/DX12 acceptance and the user's ignored Windows evaluator artifacts remain outside this Linux evidence.

## Validation

- Gojo focused review: PASS — archived revisions, exact rooftop equipment, native masked type bindings, lobby clearance, non-emissive privacy materials, exact Compact + Detail partition, budgets and save/restore for revisions 1–4.
- Minamo focused review and commercial graphic material tests: PASS.
- Storefront pedestrian tests: PASS (82.84s).
- **2,097 historical document/mesh/palette/LOD records unchanged**, with only nine new Gojo revision-4 records. [Preservation summary](preservation-summary.json), [before](preservation-before.txt), [after](preservation-after.txt).
- Production Near: **17,699 vertices / 10,100 triangles** (budget 24,000 / 12,000); Compact: **1,688 / 852** (6,000 / 3,000); Far: **176 / 96** (200 / 100).
- `metroplex_high_commercial_45` retains its pre-existing `all previous current Near meshes unchanged` failure. Its first mismatch is slot 8 revision 6, unrelated to Gojo; its legacy fixture differs from both the identical before/after Linux hashes. The old fixtures were not rewritten. [Mismatch evidence](legacy-fixture-mismatches.json), [test output](validation.txt).

Configured with `web-ui-release` and built explicit Linux targets; the preset-wide Windows probe target is unavailable on Linux. No BAT scripts, external evaluator or Gemini API ran. The seven existing rail review PNG filter-status changes were left unstaged, with their bytes verified equal to HEAD.

## Reproduction and delivery

`export_capture.cpp`, `render.py` and `cameras.json` preserve the capture recipe. With the source checkout and real LFS assets, build `metroplex_engine`, compile the exporter against `libmetroplex_engine.a`, export into a fresh directory, copy the camera file there, then run:

```sh
blender -b -t 4 --python docs/visual-reviews/gojo-polish-2026-10-14/render.py -- /absolute/capture-directory 45 near-day front-day
```

New typography can be reproduced with `python3 tools/generate_gojo_polish_labels.py --font /path/to/NotoSansCJK-Bold.ttc`; provenance accompanies the assets. Published revision-3 files are never regenerated by that script.

Library preparation succeeded, but its upload helper failed with HTTP 401 before transferring bytes. No Library attachment was finalized. These reviewed images therefore use the user-authorized ordinary-Git delivery path with exact PNG exceptions only; game-asset LFS rules stay unchanged. [Image SHA-256 hashes](image-hashes.json) allow independent remote-byte verification.
