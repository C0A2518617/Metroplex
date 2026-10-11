# Low-density offices: production mesh CPU review

The 70 archived frames are actual exported production meshes rendered in Blender Cycles CPU, with production texture slices and semantic material colours. They are not generated concept images or Windows/DX12 captures. The four offices preserve IDs 22, 23, 24 and 57 and publish revision 2; revision 1 remains available for old saves.

## Evidence

- `low-offices-overview.jpg`: four final buildings under the same daylight setup.
- `office-*-comparison-contact.jpg`: front, oblique, rear, both sides, roof, street-height, three night views, Compact, Far and appearance variants.
- `office-*-before-contact.jpg`: archived revision 1 in its actual preserved reservation, using the same camera as the matching new front, oblique and rear views.
- `render-evidence*.json`: camera, light, sampling, seed, scope and source mesh SHA-256 for each image. All final frames use 32 samples at 1000×1000, Cycles seed 44. Day/night use matching cameras. Palette frames intentionally show the authored body without shared parcel-life props; other current Near/Compact frames include those props.
- `archive-manifest.json`: source hashes, raw PNG hashes and quality-94 JPEG hashes. `base_commit_at_capture` identifies the checked-out base before the final source/evidence commit; source hashes identify the actual rendered implementation. Raw PNG files remain in the executor's `out/visual-reviews/low-offices` directory; the repository contains JPEG derivatives.
- `office-*-metrics.txt` and `validation.log`: measured meshes and executable checks.

## Pixel review and corrections

Actual initial images exposed coplanar paving intersections on 24/57, coping corners and floor bands on 22/23. These were replaced with disjoint slab and butt-joint geometry. Side views then exposed a roof deck sharing an exterior wall plane; the deck was inset while retaining bearing. Compact views exposed thin structural wall end caps and coping faces being pruned, corrected with model-specific structural thicknesses and corner-ray regression checks. Thin window jambs now explicitly retain their visible front face in Compact. The final right elevation of 24 exposed two coplanar clerestory sill tabs; the sill upstand was inset 30 mm, then all 15 current images for 24 were rerendered. Final images supersede the earlier review passes.

## Reproduction

Run the formal `web-ui-release` target `metroplex_low_office_review`, then:

```sh
build/web-ui-release/bin/metroplex_low_office_review assets_source out/visual-reviews/low-offices
python3 scripts/review_low_offices.py --reuse-exports --comparison --palettes --samples 32
python3 scripts/review_low_offices.py --reuse-exports --before --comparison --views front three-quarter rear --samples 32
python3 scripts/review_low_offices.py --reuse-exports --archive-only --archive docs/visual-reviews/low-offices-2026-10-10
```

The final capture used disjoint slot batches for throughput, merged by slot and guarded against stale mesh hashes. The archive operation requires 58 current and 12 legacy records, 32 samples and identical matching comparison cameras. No Gemini evaluation batch was run.

## Validation scope and limits

The review executable checks natural office growth, paid direct construction and rollback, saved revisions and reservations, stable scale, rotations of 0°, 0.37 radians (approximately 21.2°), 90° and 180°, deterministic meshes, terrain support, collision, exterior approach continuity in Near/Compact/Far, structural corner closure, supported shared props and construction proxies. On 24/57, the approach ends at the closed door front; it does not establish interior walkability. Upper-floor circulation on 22/23 is not modeled.

The CPU coordinate conversion preserves triangle winding but its frontage screen convention differs from the native left-handed view. Exported UVs are preserved; Japanese sign lettering consequently appears horizontally mirrored in these CPU frames. The actual sign texture has normally oriented lettering. These CPU frames are not sign-legibility acceptance evidence; native orientation and readability still require Windows/DX12 inspection. CPU rendering approximates native material alpha and night emission; it does not reproduce the DX12 lighting, shadows, transparency pipeline or GPU performance. These images and tests do not establish a fix for unrelated vertex corruption, whole-city GPU cost, baseline test failures or a passing master branch. Aggregate results and baseline comparisons are recorded separately in the project production record.
