# Gojo / 五条ビル — current revision 3 Linux capture

Source: `d70e9227fb404e2eb7868ac00f06e279adc9c98c`, branch `codex/systems-visibility-review`.
Actual catalogue slot45, revision3, name `Gojo Japanese Tenant Building`, imported geometry `assets_source/models/high_commercial/45_letters_v3.obj`. This captures the completed revision3 asset present in user commit `96bb8c921d9fb3b5a87e1b66dbf52f44808b63af`; it does not reuse the older revision2 pictures or Gemini target artwork.

- [Whole-building oblique](gojo-oblique-day.png): roof, water tank, facade, signs and entrance.
- [Front / entrance detail](gojo-entrance-day.png): intentionally closer lower-facade composition, including doorway and pavement.

Rendered from the unchanged production `build_growable_building_mesh` output in Blender 4.3.2 Cycles CPU, daytime 12:00, 900×1000, 48 samples, seed71, no denoising. The existing Linux capture adapter and engine library built with `web-ui-release` were reused. The mesh has 18,215 vertices / 10,797 triangles; scale1, deterministic placement seed13327767708695728069, finish-0.

All five bound source textures were downloaded as actual LFS image objects, decoded and checked against their Git LFS SHA256 hashes: concrete001, wall_sprayed_mortar_japan_02, roof_waterproof_japan_02, wall_brick_narrow_warm_03 and cafe_refine_walnut_v01. The renderer's loaded-texture records were checked against these same bytes. Building textures are resampled to 512×512 in this reference adapter, approximating the runtime array resolution. Japanese lettering comes from the actual production OBJ geometry. No generated concept image was substituted.

Both final images were opened and visually inspected. No Gojo or Minamo model, source texture or game code was changed. Only these two reviewed PNGs, this README and their exact-path non-LFS review exceptions are published. Existing game-asset LFS rules and unrelated rail PNG bytes remain unchanged.

**Limitations:** these are Linux CPU reference renders, not Windows/DX12 screenshots or acceptance. Cycles lighting, glass, emission and shadows differ; HLSL-specific surface wear/interior shading, atmosphere, TAA and post-processing are not reproduced. Neutral review ground, no live city or UI. Cameras are diagnostic compositions using the production 42-degree vertical FOV. No evaluator BAT, check.bat, external evaluator or home Gemini API was run. No game-code tests were rerun for this capture-only change; validation covered current revision/OBJ identity, production mesh export, real texture hashes/bindings and final image inspection.

Working mesh, camera helper, render script, logs, original framing and texture/source verification records remain in `out/visual_review/gojo-linux-2026-10-14/` in the saved Linux environment. Library delivery was unavailable in this environment (HTTP401 during the preceding capture work), so the authorized GitHub fallback was used.

## Camera and image verification

- `gojo-oblique-day.png`: 1,324,474 bytes; SHA256 `86084e491716ed094b3f8decff52847e74fb84fac3d82f32f32c8e43d4baa212`. Camera world-height 39, distance 50.7992367615, pitch 1.16, yaw 2.59159265359, target [0, 14.5, 0].
- `gojo-entrance-day.png`: 1,476,227 bytes; SHA256 `36c558ca3c367d2a576b714de933437927c88718d0b83c81f4b2197be03b71d6`. Camera world-height 22, distance 28.6559797116, pitch 1.4, yaw 3.14159265359, target [0, 6, 0].
