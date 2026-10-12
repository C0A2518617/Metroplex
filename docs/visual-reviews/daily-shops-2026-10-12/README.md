# Daily shops — staged production review

Baseline branch commit: `ba3a507529f65d9a2c2de74f77b1e4e755c27e22`.
This is a progress record, not completion of the eleven-store request.

| Slot | Published successor | Old revision retained | Status |
|---|---|---|---|
|8|Corner Grocery rev6|all existing|Preserved; previous work|
|9|Neighborhood Cafe rev2|all existing|Preserved; previous work|
|10|Koharu Corner Mart rev2|Market Arcade rev1|First batch|
|56|Bakery Mugi rev2|Shopping Street Hall rev1|First batch|
|59|Family Restaurant Hoshino|rev1|Pending refinement|
|66|Hikari Neighborhood Drugstore rev2|Covered Shopping Row rev1|Second batch|
|67|Sakura Three Shop Row rev2|Market Street Terrace rev1|Second batch|
|82|Teal Tile Shutter House|rev1|Existing model preserved; operations pending|
|91|Nakamura Neighborhood Barber rev1|new ID|Third batch|
|92|Sora Neighborhood Dry Cleaner rev1|new ID|Third batch|
|93|Neighborhood Chinese diner planned|new ID|Pending|

Reusing a slot means publishing a successor revision, not altering its archived revision. Saved bindings resolve the original UUID+revision. New growth and direct catalog construction select the successor. No automatic rewrite of existing buildings. Slots 84–90 remain existing industrial assets. The convenience store currently has the compact corner site only; the optional parking-site variant is not yet implemented.

## First batch

| Store | Metres | Near vertices/triangles | Compact | Far |
|---|---|---|---|---|
|Koharu|10 × 10|3868 / 1942|2308 / 1162|252 / 134|
|Mugi|7 × 9|3672 / 1552|1392 / 700|252 / 130|

Regression ceilings for these small single-store buildings: Near 5000 vertices / 2500 triangles, Compact 3000 vertices, Far 320 vertices / 170 triangles. Far uses opaque sealed massing and identifying roof/canopy shapes, excluding interior fixtures and glass. These counts are geometry costs, not GPU performance measurements.

Koharu opens 24 hours (schedule 3); it has no forced midnight shutter. Mugi uses the existing 08:00–20:00 schedule, exit grace until 20:30, closed sliding door and window blind. Both have a 1.2 m entry, flush path from the lot frontage, authored browse/pay points, and the existing conservative route obstacle sweep. Four rotations, Near/Compact gait clearance, complete visits, closing exit, distance suppression and midnight mart operation are tested. Existing global population limits and disconnected suppression remain unchanged.

Three deterministic finish appearances vary only plaster and trim slots. Glazing, signs, products and equipment are protected. No new bitmap or paid service was used. The bakery's closed gable is a small authored OBJ; all textures reuse existing LFS assets.

## Images and limitations

Each store directory contains 1280×720 daytime, night, 01:00 state, front/rear/sides/roof, medium and LOD diagnostic images. `renders.json` records native mesh and image SHA256 plus sanitized game camera parameters. `near-closed` for Koharu deliberately shows continued trading. `far-day` is the Far mesh enlarged at the medium review camera, not the engine's actual Far switch distance.

These are Blender Cycles CPU reference renders of exported production geometry, colors, UV and operational visibility. They use neutral ground and approximate area lighting; transparent material reflection, indirect lighting and shadows differ from DX12. Windows/DX12 in-game visual and GPU testing remain outstanding. Noise in transparent areas is present at 64 samples. Original pixels were reviewed: bakery gable protrusion and repeated sign UV were corrected; mart corner window and backlit sign were corrected. Roof occlusion at the high camera reduces interior visibility; front views expose the modeled shelves/counters.

- [Koharu day](10/near-day.png), [front/interior](10/front-day.png), [night](10/near-night.png), [01:00 open](10/near-closed.png)
- [Mugi day](56/near-day.png), [front/interior](56/front-day.png), [night](56/near-night.png), [closed](56/near-closed.png)

## Validation

GCC 14.2, Linux. `web-ui-release` configure succeeds. The official build preset stops because `metroplex_web_ui_probe` is not a target on this platform; the log is retained. Relevant executables were built directly. Initial four focused tests passed before changes. The extended tests pass for product taxonomy (checking archived original categories), direct construction, physical bounds, grocery, cafe, retail operations, storefront pedestrians, and both daily-shop review cases.

The aggregate `metroplex_tests` already aborted before changes on missing runtime UI icon atlas/texture-count expectations. `photo_detached_review` and `older_neighborhood_review` also fail on existing slot 9 hash expectations. Both failures were reproduced by compiling the original HEAD catalog and original corresponding test source against otherwise unchanged engine components; their logs are retained. These are not claimed as passing.

All 170 baseline documents remain resolvable and retain their GCC14 deterministic hashes. The native review tool checks this baseline on GCC14; other toolchains check archive presence because floating procedural math hashes are compiler-dependent. The two mesh-hash files compare all 170 legacy Near outputs using the original catalog and original preview generator reconstructed from the baseline commit versus current code, linked against unchanged supporting engine code. The zero-byte diff confirms matching vertex position/color/UV/profile/material flags and indices in this environment. This is not a Windows cross-compiler result.

Reproduction: configure `cmake --preset web-ui-release`; build `metroplex_daily_shop_review` and associated test targets; run CTest daily-shop cases; invoke `blender -b -t 4 --python docs/visual-reviews/daily-shops-2026-10-12/render.py -- build/web-ui-release/daily-shop-10 10` (and 56). The review test generates the production mesh and camera data required by the renderer.

## Second batch

Hikari's 10×11 m site includes tiled portal piers, stepped service roof, pharmaceutical shelving, consultation counter, protected fictional sign and an outside paper-goods display away from the arrival aisle. The rolling shutter closes after the 20:00–20:30 exit window. Sakura's 16×10 m site has three separate shopfronts (property office, diner and general store), individual canopies and signs, party walls, upper rooms and rear service doors/equipment. Each room has bounded lighting. Visible pedestrian visits use only the central diner; the three doors are not treated as three economic buildings. Both follow the existing 08:00–20:00 trading schedule with closing grace.

| Store | Near vertices/triangles | Compact | Far |
|---|---|---|---|
|Hikari|3476 / 1746|1700 / 858|156 / 86|
|Sakura row|3524 / 1770|2876 / 1446|252 / 134|

Regression ceilings: Hikari Near 6000/3000 and Compact 3200 vertices; the three-unit/two-storey row Near 6500/3300 and Compact 4500 vertices. Both Far ceilings remain 320/170. The headroom accounts for their larger shelf inventory / repeated shop openings; current measured counts are recorded separately above.

- [Hikari day](66/near-day.png), [front](66/front-day.png), [night](66/near-night.png), [closed](66/near-closed.png)
- [Sakura day](67/near-day.png), [front](67/front-day.png), [night](67/near-night.png), [closed](67/near-closed.png)

Pixel review caught generic sign ID46 substitution into an unrelated tenant brand. The new authored-retail flag now preserves the intended Sakura sign; pre-existing assets retain their selection behavior. Rear doors, condensers and upper frosted panes were added after reviewing the row's initially empty rear elevation. The final row reference renderer illuminates each of its three rooms.

Additional tests now reconstruct a standalone catalog containing the archived revision1, create a building using its original lot specification, serialize it, and restore it with unchanged UUID/revision bindings. Current appearance seeds survive the same codec. Exact triangle-and-metadata multiset comparisons verify that Compact + Detail partition Near without lost or duplicated surfaces. `tools/verify_daily_shop_legacy_meshes.sh` reproduces the 170-archive mesh comparison against the baseline source using GCC14 Linux. The 24 first-batch remote image blob hashes match local files (`remote-image-blobs-batch1.txt`).

## Third batch: barber and dry cleaner

ID91 rev1 is Nakamura Neighborhood Barber on a 6.4×8.4 m site. Its two-storey silhouette, protected red/white/blue pole, two barber chairs and mirror workstations distinguish it from the single-storey shops. The upper storey remains a visual building component within the unchanged commercial classification. ID92 rev1 is Sora Neighborhood Dry Cleaner on a 6×8 m site: receipt counter, original SORA CLEAN raised lettering, garment rail, hanging clothes with sleeves and parcel storage. No coin-laundry machines are used. Both trade 08:00–20:00 with the existing closing grace until20:30. Their 1.2 m doorways and separate right aisles pass the four-rotation actual-triangle gait sweep in Near and Compact.

Final pixel inspection covered all24 images. Corrections before publication: garment sleeves for legible clothes, palette-protected blue pole rings, barber upper rear window and full-height rainwater pipe. No additional geometry correction was needed after the final render. There is visible Cycles sampling noise in glass, and the high game camera's roof/header occlusion hides much of the interior; front views show the workstations and garments. These reference images do not establish DX12 visual parity.

- [Barber day](91/near-day.png), [front/interior](91/front-day.png), [night](91/near-night.png), [closed](91/near-closed.png)
- [Dry cleaner day](92/near-day.png), [front/interior](92/front-day.png), [night](92/near-night.png), [closed](92/near-closed.png)

### Consolidated six-store geometry counts

All cells are **vertices / triangles**, from the production placed-building export, not GPU timings. Each includes the complete site. Near/Compact counts include operational state alternatives; hidden closed/open geometry is still in the uploaded mesh.

| ID / revision | Near | Compact | Far |
|---|---|---|---|
|10 / 2 — mart|3868 / 1942|2308 / 1162|252 / 134|
|56 / 2 — bakery|3672 / 1552|1392 / 700|252 / 130|
|66 / 2 — drugstore|3476 / 1746|1700 / 858|156 / 86|
|67 / 2 — three-shop row|3524 / 1770|2876 / 1446|252 / 134|
|91 / 1 — barber|3112 / 1454|2800 / 1298|180 / 98|
|92 / 1 — dry cleaner|2852 / 1434|2396 / 1206|132 / 74|

Each directory now includes `far-inventory.txt`. A regression check rejects furniture/equipment object names, nonarchitectural primitives and used transparent materials; generated Far vertices are also checked for the transparency flag. Manual inventory/code review confirms only sealed body/upper mass, site/apron, roof/coping, canopy/sign housing and opaque storefront patches remain. Unused Near material definitions are still present in the temporary Far document, but do not emit geometry. Mugi alone retains its external closed gable OBJ (six vertices, eight triangulated faces), inspected at y=3.035–3.760 m; it contains no furniture. Far is not an empty mesh: it deliberately retains architecture. The enlarged Far diagnostic images are not an in-game Far-distance performance test.

### Exact test scope and failure units

The current CTest registry contains204 cases. The final batch3 selection ran16, with15 PASS and one **subprocess abort**, `metroplex_tests` (CTest #100). The fifteen passing cases are physical bounds, product geometry, direct construction, photo-detached review, older-neighborhood review, cafe refinement, retail operations, grocery market finish, storefront pedestrians, and daily-shop review for10/56/66/67/91/92. This is not a claim that all204 cases pass or were run. See `batch3-delivery-tests.txt`.

The before-change comparison log selected4 CTest cases:3 PASS and the same `metroplex_tests` abort. Inside that one aggregate executable, both before and after logs contain685 literal `FAIL:` lines from12 distinct expressions. For example, the icon-entry identifier assertion repeats370 times and its raster-size assertion repeats300 times; two texture-count assertions, icon codec/fallback checks and six zoning-icon hash assertions also occur. These are repeated assertion output lines, **not685 failed CTest cases**. Ordered failure lines are exactly equal, with SHA256 `05992baa20b4ad50a64741e143b531790538176f9de6f417cb34970679ca17e7`. `batch3-failure-units.json` records all counts and expressions. The aggregate abort prevents checking anything that would execute afterward. A prior report of17 failures has not been mapped to these logs, so no equivalence or improvement is claimed against that number.

### Historical review correction and compatibility limits

`photo_detached_review` and `older_neighborhood_review` had an old slot9 hash in their original hash tables, but selected the current cafe rev2 document as the operand. Other revised slots already resolved their archived rev1. The correction adds slot9 to that archived-revision selection. **No expected hash constant was changed, no hash check removed, no tolerance introduced.** The operand is now the matching UUID+rev1. Both review executables pass (`batch3-archive-review-tests.txt`), while the cafe refinement test separately protects current rev2. Thus the historical protection is aligned with its original target, not disabled.

All170 baseline published/archived Near meshes were compared again on GCC14 and matched (`batch3-legacy-parity.txt`), and their document hashes remain checked. Current exports for the first four newly published shops match all saved Near/Compact/Far mesh SHA256 values at the recorded direct-placement seeds (`batch3-render-verification.txt`); all72 render-image hashes also match their manifests. Save tests exercise current revision/appearance seed roundtrip and original revision1 documents in reconstructed standalone catalogs. They are not a claim that every arbitrary historical city save, every procedural seed, or another compiler/GPU has been tested. No Windows/DX12 run or GPU performance measurement has been performed.

The official web-ui-release preset limitation remains `metroplex_web_ui_probe` absent on Linux. Related targets were built directly. Final11-store completion, ID59/93/82 work and optional convenience parking variant remain outstanding.
