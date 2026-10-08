# Two older neighborhood buildings

Two new entries appended after the existing 82 on `codex/systems-visibility-review`.
All prior UUIDs, published revisions, saved bindings and palette documents remain
unchanged, including house44, house81 and the current revisions of 1/37/38/43.

|Slot|Name|Game classification|Complete lot|Published revision|
|---|---|---|---|---|
|82|Teal Tile Shutter House|Commercial / Low / level 1|8.6 × 8.6 m|1|
|83|Ochre Workshop House|Residential / Low / level 1|10.4 × 8.6 m|1|

UUIDs: `41424c97-47524f57-258db81f-820e0504` (82) and
`41424c98-47524f57-c3c531d8-820e0504` (83).

These are game classifications, not claims about the photographed properties.
Slot82 has residential-looking upper floors but only the existing commercial
simulation use. Slot83 has a workshop-looking open bay but only the existing
residential use. No mixed-use economy, construction-era field, wealth/district
system, vehicle, functional driveway or street curb opening is introduced.
The existing Low-density economic default remains two floors for both.

## References and authored assumptions

The parent inspected original Library version-0 photos `IMG_3420.jpeg` and
`IMG_3419.jpeg`. In this executor the supported local transfer failed twice per
photo. The executor did **not** view the original pixels. Geometry follows the
parent-verified descriptions, and final source-photo comparison belongs to the
parent. The original photographs are not copied into Git or uploaded elsewhere.

Slot82 uses two sand-colored shutters, a broad unlettered faded cyan fascia,
small-square dark blue-green tiling with continuous side returns and a projecting
aluminum window, an ivory upper storey, dark hipped roof, a shallow iron balcony,
rain shutters, exposed services,
a small dish, generic red/white vending machine and open stackable crates.

Slot83 uses a wide cream/ochre mortar frontage, shallow red-brown clay roof with a
front triangular gable and a front-to-back ridge, deep timber eaves, two broad
upper sliding windows with shallow iron guards,
a narrow projecting center bay, and a real lower-left open garage/work bay.
Its partly folded blue-gray accordion gate has explicit diagonal lattice.
A separate dark timber door, barred lower window, wall condenser and bracket,
blue-gray pipe, meter boxes and small planted brick bed complete the frontage.

Dimensions, concealed plans, internal partitions and secondary elevations are
authored adaptations. Models depict exterior openings and support, not full
interiors or building-code/structural certification. Weathering is limited to
specific rain traces and a few roof tiles; the buildings remain occupied-looking.
There are no copied commercial logos, address labels or invented era claims.

## Editing, palettes and integration

`engine/assets/older_neighborhood.cpp` authors the AssetDocuments from editable
boxes, cylinders and surface planes. `document()` returns editor revision 0; the catalog publishes
revision 1. The review exports native `.massetproj` files. Existing mortar texture
and semantic materials separate tile, fascia, plaster, roofing, glass, metal,
wood, concrete and services. Arrays stay within the Asset Builder limits.

Each building has two restrained weighted appearances: dark blue-green tile/ivory
82%, soft sage
tile/ivory 18%; warm ochre/red clay 86%, pale cream/red clay 14%. The existing
UUID + saved-seed selection and frozen direct-preview seed apply. Variants change
only architectural colors and corresponding plaster rain traces; appliances,
glass, vegetation and concrete retain their material slots. These are local asset
weights, not neighborhood demographics or a promise about one small sample street.

`photo_building_sites.h` unifies complete-site fitting with the four existing
photo houses without changing their generators or historical resolution. The
shared site planner in `photo_detached_lot.h` provides full-size Pot/Umbrella for
82 and Pot/Cleaning for 83, with their own fixed coordinates. It checks occupied
footprint, rotated bounds, clipped ground boundary, finite support, terrain and
LOD. Missing support or a sampled level difference above 35 mm suppresses props.
This is conservative sampled terrain validation, not an engineered slope solution.
Existing budgets apply atomically; cache keys include slot, support, seed, LOD
and terrain/boundary state. Normal, asynchronous, gallery and direct ghost paths
share this contract. The complete sites suppress competing generic lot furniture.

Both assets require scale 1. Natural selection rejects smaller sites and retains
fitted offsets on larger parcels. Direct placement reserves the complete compact
lot using the canonical cost calculation. Save restoration of occupied compact
lots checks the paid binding, matching UUID/revision/use, dimensions, scale and
offset; demolition remnants remain reloadable. No save-schema change is needed.

Near retains grout, lattice, service fixtures and props. Slot82's hipped roof
courses use `[face +Y]` so Compact retains their sloped top faces. Slot83's front
gable and front-to-back ridge remain consistent in Near, Compact and Far.
Flat grout ribbons continue around both tile-clad side returns while reducing
Near vertices. Compact uses the existing
complementary facade/detail split and reduced shared props. Far drops fine
equipment and household items, retaining large volumes, roof silhouette, primary
window patches, cyan fascia and the open workshop bay. Fixed vertical dimensions
keep fixtures aligned. Under-construction Far rendering retains the existing
progressive proxy instead of the completed asset silhouette.

## Geometry checks and production budgets

Both pedestrian doors use full-size 2.08 m leaves, low thresholds and independent
clear approaches. The mesh-triangle clipping test checks at least 2.0 m headroom
along the selected entrance routes and slot82's balcony standing strip. Slot83's
work-bay sweep reserves X=[-3.22,-.98] m from the interior to the street, with
at least 2.40 m clearance, outside the folded gate and service conduit. Lower
piers/partitions and continuous floor slabs support the upper mass. The garage
is visually open; these checks do not create a traffic or vehicle parking route.

|Production output|82 vertices / triangles|83 vertices / triangles|
|---|---:|---:|
|Near, including full-size shared props|16,136 / 8,552|14,548 / 7,612|
|Compact, including reduced shared props|2,148 / 1,472|1,754 / 1,112|
|Far box silhouette, props omitted|800 / 408|740 / 372|

Near bodies alone are 15,684 and 14,212 vertices. Tests bound bodies below 20,000,
Compact below 10,000, Far below 1,500 and shared props below 6,000 vertices.
These are geometry checks, not measured frame-time budgets. Reference review
images use seed2 for slot82 (`teal-reference`) and seed83 for slot83
(`ochre-reference`); each is resolved through the production appearance selector.
A 10,000-seed sample per building selected the reference appearances 8,174 and
8,578 times, respectively, consistent with their authored 82% and 86% weights.

## Reproduction and acceptance boundary

```sh
cmake --preset web-ui-release
cmake --build build/web-ui-release --target metroplex_older_neighborhood_review -j 6
ctest --test-dir build/web-ui-release --output-on-failure -R '^metroplex_older_neighborhood_review$'
python3 scripts/review_older_neighborhood.py --output out/older-neighborhood
```

The renderer requires Blender, Pillow and checked-out existing building textures.
It consumes the actual production Near/Compact/Far mesh, UVs and material flags.
Front, three-quarter, rear, LOD sheets and a matched-scale modern/older comparison
are **Blender Cycles CPU** images. They do not reproduce DX12 reflections, runtime
lighting/postprocessing or GPU performance. Windows/MSVC, WebView2, DXC and native
`web-ui-release` acceptance remain unrun in this Linux environment.
`evaluate*.bat`, `check.bat` and local Gemini are not used.

Focused verification covers unchanged existing document hashes against clean
`6b07324` with GCC 14.2, new catalog identity, project/runtime roundtrips, natural
selection and real fitted bindings, direct pricing/payment rollback, rotation,
save/undo/redo and frozen palette identity, nondegenerate geometry, bounds,
pedestrian/garage headroom, terrain/clipping rejection, atomic budgets, cache
invalidation, production worker parity, LOD and construction stages. Hash equality
is a same-compiler check, not a cross-compiler determinism guarantee.

Review evidence is stored under `docs/visual-reviews/older-neighborhood-2026-10-08/`.
Only exact generated review-image paths receive ordinary-Git exceptions. Game
asset LFS rules remain unchanged. The test logs and evidence file record actual
results and any remaining platform blockers.

Final Linux verification built 162 CPU executable targets. CTest ran 180 cases:
166 passed, 13 failed and one was not run. Clean baseline `6b07324` had 165 passed,
the **same 13 failed names** and the same one not-run case among 179 cases.
No new failing or not-run names remain. The suite is not fully green; this is a
baseline comparison, not a waiver of the existing failures. Both the dedicated
older-neighborhood review and the aggregate asset-preview test passed.
See [test comparison](visual-reviews/older-neighborhood-2026-10-08/test-comparison.json)
and the adjacent complete CTest logs/XML. The 12 canonical mesh exports and four
native documents are byte-identical to the renderer inputs, recorded in
`canonical-mesh-verification.json`.

The [parent contact sheet](visual-reviews/older-neighborhood-2026-10-08/older-buildings-parent-qa.jpg)
stays under 1 MB for GitHub connector reads. Full views, the LOD sheet,
matched-scale comparison and two editable projects are adjacent. The full view
sheet is also Library `libfile_04b149e405588191abf74258187fb34e`, version 1.
