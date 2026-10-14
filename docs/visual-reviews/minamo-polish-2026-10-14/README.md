# Minamo revision 4 — displays, entrance, advertisement hierarchy

Before source: `bb9ed3630a988a897a5e8639c96b5e8427985016` (the completed Minamo revision 3).
After source: `c45d2a8422f5273bfccac7681bafb40300845f7f`.
Branch: `codex/systems-visibility-review`. Slot 46; unchanged UUID, lot, scale, silhouette, rooftop equipment and large front/side hero photographs.

## Reviewed images

- [Front before / after](front-day-comparison.png)
- [Closest gameplay entrance before / after](street-day-comparison.png)
- [Oblique before / after](near-day-comparison.png)
- [After, standalone front](minamo-front-after.png)

The comparisons contain original 1280×720 RGB render pixels side by side, unscaled, plus a 40px label strip. All six source images and the four delivery images were visually inspected. Source image hashes, actual loaded texture hashes, matching camera values and renderer settings are recorded in [capture-manifest.json](capture-manifest.json). Every bound texture was checked against real image bytes, not an LFS pointer. Library attachment delivery was attempted and failed with HTTP 401 before upload.

## Changes

- A new, actually generated **1536×1024, 3×2 department atlas** supplies six distinct clothing, accessories, shoe and knitwear displays. It contains no generated lettering. Its original bytes are stored as a new LFS game asset, with provenance in `commercial_minamo_departments_v3.prompt.txt`; existing source atlases remain unchanged.
- Each upper display bay now has one wider backing, with coherent floor assignments and sparse foreground anchors. Upper display mannequins drop from 14 to 6; racks from 7 to 2. A quiet top sales floor avoids the same mannequin/rack rhythm. The original ground-floor merchandise remains.
- Existing entrance returns receive warm timber, the existing slender canopy frame becomes bronze, and the existing common-hours light becomes a restrained continuous strip. The glass canopy, entrance clearance and pedestrian route remain.
- Two repeated upper red discount notices and the two outside campaign flags are removed, including their corresponding native text faces. The single entrance flag, atrium banners, business identity and hero fashion poster remain. Existing Japanese text retains its original typeset alpha atlases and UVs.
- The new OBJ gets one exact-path registration in the existing per-face material/UV importer. Image inspection caught missing lettering before this correction; the new test guards its identity/banner bindings.

The refinement is a revision-4 overlay. Revision 3's document generator, OBJ and textures remain frozen and are archived alongside revisions 1 and 2. Nothing is substituted in old saved bindings.

## Validation

GCC 14.2, `web-ui-release` configuration and relevant target builds succeeded.

Passed:

- `metroplex_minamo_polish_review`: revisions 1–4 can be placed, saved and restored with their exact bindings; revision-3 fixture preserved; actual PNG and texture-slice bindings; native alpha typography; unchanged hero material properties; display/flag counts; site bounds; exact Compact+Detail=Near partition; LOD budgets; current pedestrian route.
- `metroplex_commercial_graphic_material_tests`.
- `metroplex_storefront_pedestrian_tests` (89.21 seconds).
- `metroplex_high_commercial_coplanar_audit`.
- All **2,088** baseline document/mesh/LOD/palette hash records remain identical after the final importer fix; only nine records for slot46/revision4 were added.
- Revision-4 OBJ regeneration is deterministic. `git diff --check` passed.

|Production placed mesh|Before vertices / triangles|After vertices / triangles|Existing budget|
|---|---:|---:|---:|
|Near|9865 / 5894|9293 / 5454|12000 / 6000|
|Compact|—|3052 / 1534|4500 / 2250|
|Far|—|224 / 120|256 / 128|

The pre-existing `metroplex_high_commercial_46` test still stops at `all previous current Near meshes unchanged`, just as it did before this work. Its stored legacy fixture was not rewritten or bypassed. The new focused test separately exercises this revision's downstream guarantees. An initial bug in the new test's archived-placement fixture was corrected to publish revisions in their original order; its final CTest run passes.

The full build preset still includes the Windows-only `metroplex_web_ui_probe` target, which does not exist on Linux. No Windows/DX12 build, performance acceptance, Gemini evaluation, BAT evaluator or home API was run. The user's ignored Windows pass artifacts were not available and were not changed.

## Capture conditions and limits

Blender 4.3.2 Cycles CPU; daytime 12:00; 48 samples; seed71; no denoising; 6 bounces; 32 transparent bounces. Before and after use identical cameras, lighting, resolution and renderer settings. Production mesh, UVs, material metadata, schedule visibility, placement seed `12541365197416228632`, finish-0 and scale1 are used. Textures are resized to the game's 512px array resolution in the reference adapter; Blender resampling differs from Windows WIC.

These are **CPU reference renders, not Windows/DX12 acceptance**. Glass/reflections, lighting, indirect shadows, shader-specific wear/interior effects, atmosphere, TAA and post-processing are not matched to DX12. Neutral ground only; no live city/traffic/UI. Grain is Cycles sampling noise and was not treated as an asset defect. The front shot has an elevated inspection target; the closest oblique shot uses production flat-ground terrain constraints after requesting minimum world-height2. Night was deliberately not asserted.

## Reproduce an after capture

From repository root, after configuring/building `web-ui-release`'s `metroplex_minamo_polish_review` target:

```sh
mkdir -p /tmp/minamo-capture
c++ -std=c++20 -O2 -I. docs/visual-reviews/minamo-polish-2026-10-14/export_capture.cpp build/web-ui-release/lib/libmetroplex_engine.a -lpthread -o /tmp/minamo-export
/tmp/minamo-export assets_source /tmp/minamo-capture
cp docs/visual-reviews/minamo-polish-2026-10-14/cameras.json /tmp/minamo-capture/
blender -b -t 4 --python docs/visual-reviews/minamo-polish-2026-10-14/render.py -- /tmp/minamo-capture 46 near-day front-day street-day
```

Fetch actual required LFS objects first. The renderer rejects LFS pointers. The published renderer differs from the used script only in portable repository-root discovery. Before captures used the unchanged production library at the before source SHA. Detailed run logs, preservation tables, initial attempts and original individual captures remain in the saved Linux environment under `out/visual_review/minamo-polish-2026-10-14/`.
