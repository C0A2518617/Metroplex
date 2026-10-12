# Storefront pedestrian trial — 2026-10-12

Base: `1770b2866068b4300c80a20a8ee73cc24babbf41`, branch `codex/systems-visibility-review`. [Implementation / reuse guide](../../storefront_pedestrians.md).

![Grocery: sidewalk, browse, payment, exit](grocery-routes.png)
![Cafe: entrance, order, chair-side dwell, exit](cafe-routes.png)

These are CPU diagnostics of the **production building meshes and actual runtime pedestrian poses**, with roofs/high geometry omitted for legibility. Blue lines include the resolved real sidewalk approach; the road surface itself is omitted from the image. Textures, DX12 materials, lighting, shadows and GPU performance are not represented. They are not live-game screenshots. Cafe dwell is beside a chair; seated animation is not implemented.

## Delivered behavior

Only grocery ID8/rev6 and cafe ID9/rev2. Fixed 20Hz; one guest per store; maximum12 stores/guests; store centers within100m of camera focus and camera world height below200. Actual shared road sidewalk discovery and shared citizen rendering. Entry → activities → retraced exit. Closing stops arrivals and releases dwell; abrupt Closed changes suppress guests safely. Geometry/content changes invalidate paths; unchanged geometry reuses them, including the mutable-reference fallback. Economic demand/customer counts and saves are untouched.

## Validation

- **21/21 targeted regressions passed**: all five station pedestrian suites, new storefront tests, building placement, direct construction, product geometry, authored preview, cafe LOD/state/save/rollback and grocery/material/retail suites. See [tests.log](tests.log), [tests.xml](tests.xml).
- Both stores: four rotations (0,0.63,π/2,π), Near and Compact meshes, Open and Closing geometry, full continuous swept gait prisms against actual triangles, and sampled actual floor support. Thin mid-segment obstruction has clear endpoints but is rejected by the sweep.
- Actual rendered boot vertices tested against supporting meshes during arrival/closing exit: **37,170 grocery / 42,840 cafe samples**. Curb transitions use the shared renderer's foot/shin lift. Step zones use a separate lower-leg allowance in the continuous volume test and actual boot positions for foot contact.
- Fixed-tick displacement bound, deterministic poses, all activity states, full exit, closing arrivals disabled, paused clock changes, missing road, foreign obstruction, offset, rotation/elevation, content invalidation, camera/LOD suppression, mutable snapshot reuse and15-candidate/12-guest cap all passed.
- Existing aggregate `metroplex_tests` completed with **17 failures in both baseline and changed builds, identical assertion multiset; zero new failures**. [Comparison](aggregate-comparison.json), [baseline log](aggregate-baseline.log), [changed log](aggregate-final.log), [baseline construction method](aggregate-baseline-method.txt). Existing failures concern stale texture counts, station mesh budgets, Linux glyph/UI output and Windows-path classification. They are not waived as passes.
- Initial Linux checkout contained LFS pointers. Required game assets were fetched and hydrated before the completed aggregate comparison. For Linux runtime lookup, build-local `assets -> bin/assets` was used; no source/runtime path policy was changed.
- Official `web-ui-release` configuration succeeded. Its stock build preset failed because Linux has no `metroplex_web_ui_probe`; the full default build also hits `Windows.h` in the Windows application. Applicable library/test targets compiled. Native Windows compilation of the application integration, live DX12 behavior and GPU timing remain unverified.

## CPU evidence

Linux Release / GCC, Intel Xeon Platinum8573C, shared execution host. Timings are microbenchmarks, not game frame time guarantees. [Raw output](prototype-metrics.txt).

|Work|Measured CPU time|
|---|---:|
|Warm fixed tick,12 resident stores|0.77µs/tick|
|Cached synchronization,15 candidates|0.073µs/call|
|Invalidated synchronization,12 route rebuilds|1.34ms/call|
|12-actor mesh generation, warm shared templates|0.404ms/call|
|One-store warm tick|0.075µs/tick|

The12-actor sample emitted7,126 vertices /12,400 triangles. This excludes GPU upload, draw, shadow and GPU execution costs. Rebuilds scan buildings and nearby obstacles; cost can grow with city size. Mutable building references require a current geometry scan, although equal snapshots retain paths. No city-scale synchronization benchmark or crowd-avoidance claim is made.

## Preservation and limits

No building generator, material, archive, `assets_source` file, old revision or save schema changed. Cafe remains Near **7,324v/3,368tri**, Compact **2,932v/1,336tri**, Far **288v/146tri**, within Far320v/180tri. [Preservation record](preservation.json), [cafe review](cafe-preservation.txt).

This is a two-asset trial: no seated pose, multi-guest queue/avoidance, arbitrary building scale, unsupported access fallback crowd, eight-store content batch or large UI. Conservative blocked connections disable decoration. Road changes can remove existing decorative guests instead of replaying unsafe motion. See [source/image hashes](source-and-image-hashes.json).

## Reproduce images

```sh
cmake --build build/web-ui-release --target metroplex_storefront_pedestrian_tests -j 4
build/web-ui-release/bin/metroplex_storefront_pedestrian_tests assets_source /tmp/storefront-review
python3 docs/visual-reviews/storefront-pedestrians-2026-10-12/render.py /tmp/storefront-review docs/visual-reviews/storefront-pedestrians-2026-10-12
```

Only the exact two review PNG paths are LFS-exempt. Game assets remain LFS.
