# Terrain Blueprint V4

Terrain Generator V4 is split into independent stages. V4A is the semantic
blueprint prototype and V4B1 exposes that surface through an explicit heightfield
version. The first playable integration now makes the river-terrace preset the
recommended selection in New World, gives its authored river authority over
standing water, and starts the camera and simulation on its validated terrace.
New World also renders a deterministic seed map before creation so the river,
land-cover bands, relief, and validated start site can be compared without
creating disposable cities.
The same semantic pipeline now also exposes **Mountain Basin V4** and
**Lakeside Basin V4**. Both keep the buildable river terrace and surround it
with 600–1,000 m mountain ranges; Lakeside adds an authored downstream lake and
wet shoreline instead of classifying a low height-map patch after generation.
The default `TerrainConfig` remains V3 so old fixtures, tests, command-line
captures, and saved terrain do not silently change generator.

## V4A river-terrace prototype

The blueprint is deterministic derived data built from `seed`, `preset`, and
`blueprint_version`. Its generated features are not serialized. Saves retain
only the compact generator configuration, including the one-byte preset tag,
plus edited terrain pages; they do not duplicate generated geometry.

The river-terrace prototype generates the following semantic features before a
preview surface is evaluated:

1. a 3-by-3 authored macro atlas and shared inlet/outlet boundary contracts;
2. mountain masses;
3. paired ridges with explicit saddles;
4. a main valley and twelve tributary valleys;
5. a monotonically descending, self-intersection-free main river;
6. a floodplain and two terrace levels on both banks;
7. an irregular buildable start site on the first terrace; and
8. coarse land-cover regions and per-sample moisture/land-cover semantics.

The visible river is part of the blueprint rather than water classified after
height generation. D8 hydrology remains the local drainage/accumulation source,
while the playable V4 integration uses Blueprint channel membership and its
monotonically descending water profile for standing-water classification.

## Diagnostic atlas

The benchmark can generate comparable elevation, slope, landform, and
buildability panels for 1 to 256 consecutive seeds:

```powershell
build\web-ui-release\bin\metroplex_benchmark.exe terrain_blueprint 16 `
  --preset river-terrace `
  --seed 1000 `
  --extent 8192 `
  --map-resolution 256 `
  --output build\terrain-blueprint-audit `
  --json
```

The output directory contains `atlas.html`, `summary.json`, `summary.csv`, and
one four-panel BMP for each seed. The white marker in each panel is the selected
start site.

The following are hard failures in V4A:

- nondeterministic feature hashes;
- an uphill or self-intersecting main river;
- missing water or roadable land;
- no slope-8%-or-less route from the start component to the diagnostic edge;
- invalid or non-finite geometry.

Buildable, challenging, steep, water, and relief ratios are tuning observations,
not final gameplay acceptance limits. The first review gate is the 16-seed atlas.

### Prototype result (2026-09-09)

The first 256-sample-per-axis atlas used seeds 1000 through 1015. All 16 passed
the structural hard checks:

| Observation | Range |
|---|---:|
| Dry land at or below 8% slope | 63.2%–75.6% |
| Dry land from 8% through 15% slope | 17.6%–27.7% |
| Dry land above 15% slope | 4.6%–10.9% |
| Authored river water | 0.9%–1.1% |
| Elevation relief | 160–277 m |

A second property sweep used 256 seeds at 64 samples per axis. All 256 passed
the same structural checks; buildable land ranged from 59.8% to 80.6% and
relief from 164 to 295 m.

The first atlas used an unindexed preview sampler and averaged about 231 ms per
256-by-256 raster. V4B1 added immutable, derived spline-block indices; those
indices are not saved or hashed because they can be rebuilt from the canonical
feature geometry.

The completed 3-by-3 sweep covers a 49,152 m square. A 16-seed, 128-sample
audit over the full 24,576 m half-extent passed every structural hard check;
dry land at or below 8% slope ranged from 84.1% to 87.3%, and total relief
ranged from 286 m to 371 m. These wider-grid ratios are not directly comparable
to the earlier 8,192 m prototype raster because they include the outer mountain
and terrace strips at a different sample spacing.

## V4B1 experimental heightfield

`TerrainHeightfield` accepts `generator_version = 4` only together with the
`RiverValley` fixture. The default and `terrain_generator_current_version`
remain V3. The V4 object retains one immutable blueprint and uses it for page
generation, continuous render fallback, and overview sampling. The blueprint is
derived from the saved seed after load; it does not add a new save payload.

Run the integration/performance probe with:

```powershell
build\web-ui-release\bin\metroplex_benchmark.exe `
  terrain_blueprint_heightfield 100000 --seed 1000 --json
```

The 2026-09-09 release-build probe for seeds 1000–1002 reported:

| Observation | Range |
|---|---:|
| Height samples | 1.33–1.41 us/sample |
| 33x33 pages at 16 m spacing | 1.11–1.19 ms/page |
| Adjacent page seam delta | exactly 0 |
| Blueprint/heightfield delta on grid | exactly 0 |

This is approximately 2.5 times faster than the initial direct spline walk
(about 3.5 us/sample in the same probe). A regenerated 16-seed, 256-sample atlas
still passed all V4A hard checks and retained the prior diagnostic ranges.

Compatibility tests pin the release-build state hashes of every V1–V3 fixture,
verify that V4 cannot be paired with unrelated legacy fixtures, and round-trip
the V4 terrain configuration through `TerrainPersistentState`. A render-staging
smoke test also sends four adjacent V4 pages through the production terrain
mesh and terrain-visual encoding path, requiring finite, non-flat geometry.

## First playable New World integration

Selecting **New Game** or a tutorial now opens with **河岸段丘（日本） / River
Terrace V4** selected. Other legacy presets remain available with the arrow
buttons. V4 water level is shown as automatic and cannot be adjusted as one
scalar: every river sample follows the authored downstream profile instead.

Runtime coordinates are translated so the Blueprint's validated start plain is
world origin. This preserves the existing origin-based zoning, utilities,
starter roads, simulation chunks, and save format instead of creating a second
coordinate convention. The initial camera pulls back far enough to introduce
the adjacent river/scarp while keeping the buildable terrace central.

The production water pipeline now checks Blueprint semantics in resident water
geography, detailed water mesh fallback, metropolitan overview classification,
vegetation exclusion, and buildability diagnostics. Edited ground remains
authoritative: filling a river cell above its authored water surface makes the
sample dry. Save/load serializes the seed, generator version, semantic preset,
and edited pages; the Blueprint and acceleration indices are regenerated.

Acceptance evidence from `web-ui-release` is stored in local build artifacts:

- `build/terrain-v4-new-world-preview-final.png` — shipped New World WebView
  showing the seed-derived terrain map, exact 64-bit seed, start site,
  buildable/steep ratios, relief, V4 preset, and automatic river profile;
- `build/terrain-v4-new-world-capture-final/` — five production DX12 zoom-band
  captures and benchmark JSON; geometry correctness passed with zero terrain
  holes, invalid pages, or NaN detections. The fixed performance gate returned
  exit 4 because its frame budget is calibrated to V3, not because correctness
  failed.

The final `web-ui-release` build passed all 45 CTest cases, including terrain
Blueprint/render staging, complete world-save V4 round-trip, Web UI startup,
DX12 smoke, and live save restore. The Web UI TypeScript/JavaScript suite passed
69/69 tests and packaged-Web-UI verification passed all 73 semantic icons.

The playable authored integration now covers a continuous 3-by-3 macro atlas.
Remaining work is deliberately kept in separate stages:

- V4B3: stream further macro rings on demand from the same keyed boundary
  contract. Outside the current 49,152 m square, the physical heightfield blends
  continuously into deterministic rolling relief, but authored river and
  land-cover semantics intentionally stop at the atlas boundary;
- V4D3: engineered-bank and shoreline geometry such as levees, revetments,
  flood-control terraces, and edit-driven channel reconnection. Authored main
  and tributary water, continuous far ribbons, and detailed animation are now
  connected;
- additional semantic presets beyond River Terrace and Mountain Basin, with
  their preview palettes. V4F is connected: roads and rails already consume the
  active heightfield and New World has an interactive seed preview.

## V4B2 3-by-3 atlas, exact boundary contracts, and river overview LOD

V4B2 defines stable integer `TerrainMacroCoord` and
canonical `TerrainMacroBoundaryKey` types. Macro `(0,0)` is centered on the
existing world origin and occupies the canonical Blueprint square. A vertical
or horizontal boundary is addressed by its grid line and segment, so the east
key of `(x,z)` is exactly the west key of `(x+1,z)`, including negative world
coordinates. Region seeds are derived from `(world seed, macro coordinate)`;
boundary seeds are derived from `(world seed, canonical boundary key)` rather
than from either owning region. The generator now authors radius 1: three
longitudinal river/terrace strips crossed by three lateral macro columns. It
contains 12 mountain masses, two continuous ridges, one main valley, 12
tributary valleys, and one descending main river. The established central
region retains its prior control points and salts, so expanding the atlas does
not re-roll the New World start.

Every river crossing of a vertical or horizontal macro grid line is solved at
the exact spline intersection. The two neighboring owners store the same
canonical key, boundary seed, portal position, water elevation, width, and
feature ID, with opposite edges and inverted inlet/outlet direction. Tests
pair every internal crossing and also require bit-identical generated heights
on adjacent terrain-page edges. Outer-edge contracts remain available for a
future streamed ring.

V4 page generation uses an immutable 32 m height lattice for smooth cells in
the primary macro. Cells containing more than 0.5 m of local relief
fall back to the canonical sampler, preserving narrow river banks, terrace
scarps, and ridge shoulders. The canonical inspection API and authored water
semantics bypass this render acceleration. The release probe for seed 1000
uses a 0.55 m maximum generated-page deviation as a hard fidelity gate, with
exactly zero page-seam and canonical inspection deltas. The seed-1000 probe
measured 0.361 ms per 33-by-33 page (previously 1.11-1.19 ms) and a 0.504 m
maximum generated-page deviation. In the final production DX12 zoom test,
maximum terrain-cache work fell from 132.63 ms to 39.39 ms, with zero terrain
holes, invalid pages, or NaNs. The overall fixed performance gate still failed:
a 110.06 ms District transition remained, while the recorded terrain work was
0.004 ms and rail-mesh build reached 89.99 ms in that segment. That remaining
non-terrain spike is tracked separately rather than attributed to V4 sampling.

The first 97-by-97 overview implementation appended the authored main-river
centerline as a physical-width ribbon at City and Metropolitan zoom. V4D2 below
supersedes its independent quads with a shared-vertex strip and adds tributary
channels. The main-river minimum screen-readable widths remain 90 m at City and
160 m at Metropolitan, not kilometre-scale grid cells. The V4B2 production
capture in `build/terrain-v4-complete-capture-release/` records five distinct
zoom-band images and all 14 expected measurement segments with zero terrain
holes, invalid pages, or NaNs. Renderer correctness, capture metadata, resource
plateau, and the active rail-runtime probe pass. The legacy fixed 60 fps gate
still fails on a District transition: rail-mesh build reaches about 179 ms,
while terrain-cache work peaks at about 5.7 ms. The final `web-ui-release`
build passes all 45 CTest cases.

## V4E land-cover materials and biome vegetation

The finite authored atlas now carries `TerrainLandCover` and moisture through
`TerrainHeightfield::sample_authored_surface` into both resident page meshes
and the 97-by-97 overview. The existing eight-bit terrain visual value remains
the only GPU attribute: wet vertices retain water type and proximity, while
the otherwise-unused dry proximity bits encode wetland, open land, grassland,
riparian forest, forest, sparse forest, or rock. Code 7 is reserved as the
legacy-neutral value, so V1-V3 terrain and existing diagnostic fixtures keep
their previous material response.

The terrain shader continuously interpolates the authored dry value across
coarse overview triangles instead of rounding it back to a category. Hard
classification produced visible nested polygons at City and Metropolitan
scale; the final capture preserves the broad river-terrace bands without a
second low-resolution mask. Wet floodplain is cooler and darker, terrace
grass/field is warmer and open, wooded scarps and tributaries are deep green,
and exposed summits retain the slope/rock material. The ordinary material
textures, noise, lighting, fog, and LOD path still applies; V4 does not add a
parallel terrain renderer or a save payload.

Countryside clusters now use deterministic cover-dependent density. Forest and
riparian forest receive dense clusters with distinct upland and river foliage
palettes; sparse forest remains open; grass terraces and floodplains receive
only occasional trees; wetland, water, and rock are strongly suppressed. Road
clearance, slope rejection, water exclusion, mesh ownership, and regeneration
behavior are unchanged. Metrics expose biome rejection and forest/open cluster
counts for regression diagnostics.

Release evidence is in `build/terrain-v4-land-cover-capture-final/` (roadless
material inspection) and `build/terrain-v4-land-cover-product-final/` (normal
renderer workload). The latter records five distinct zoom bands, all 14
segments, terrain holes 0, invalid pages 0, NaNs 0, renderer correctness pass,
and resource plateau pass. Terrain-cache work peaks at 6.1341 ms. The legacy
performance gate still fails independently: City transition reaches 185.738 ms
and District rail mesh build reaches 153.00 ms. Required `web-ui-release` all-
target build and shader compilation succeed, and all 45 CTest cases pass.

## V4D2 authored tributary hydrology and continuous water LOD

The 12 tributary valleys now carry real downstream channel semantics instead of
decorative blue lines. Each valley remains a dry wooded headwater for its first
38 percent, transitions into a channel through 56 percent, and then joins the
main river. Physical water width is ten percent of the valley width, clamped to
6-18 m. The surface follows the descending valley profile 2.9 m below its
centerline and the authored bed is 1.15 m below that surface. `water`,
`TerrainLandform::River`, `TerrainLandCover::Water`, moisture, signed bank
distance, and water surface are emitted together by the Blueprint sampler, so
buildability, vegetation rejection, `WaterGeographySnapshot`, and detailed
water pages all see the same channel.

`TerrainHeightfield::authored_waterways` exposes the main river and tributaries
as one immutable runtime view regenerated from the saved seed; it does not add
a second save payload or procedural model. City and Metropolitan overview
geometry resamples each clipped spline at no more than 120 m and 220 m per
segment respectively and builds a shared-vertex triangle strip. This removes
the turn cracks and distant dashed gaps caused by independent quads. The main
river retains 90/160 m map-readable minimum width. Tributaries use a restrained
24 m City minimum and their physical 6-18 m width at Metropolitan scale, so
they read near the city without becoming map-spanning spokes. An overview-only
48/96 m depth clearance keeps the water above the coarse bilinear relief under
the deep far-camera projection; detailed water stays at its authored elevation.

No parallel near-water renderer was added. Resident tributaries enter the
existing river-water pass (`traffic == 23`), including time-driven directional
ripples, normal response, reflection, turbidity, and day/night lighting already
implemented in `shaders/basic.hlsl`. The roadless DX12 inspection is stored in
`build/terrain-v4-waterways-depth-acceptance/`; the normal product workload is
in `build/terrain-v4-waterways-product-final/`. The latter records five zoom
screenshots and 14 measured segments with renderer correctness pass, resource
plateau pass, terrain holes 0, invalid pages 0, NaNs 0, and terrain-cache work
at most 6.342 ms. The separate fixed performance gate still fails on the
District zoom transition (173.80 ms p99, 189.089 ms maximum). Required
`web-ui-release` all-target build and shader packaging pass, as do all 45 CTest
cases.

## V4F construction terrain contract and interactive seed preview

No V4-only road or rail implementation was added. The existing production road
preview already calls `evaluate_road_construction` through
`engine/transport/road_preview.cpp`; it samples the active
`TerrainHeightfield`, reports mean/maximum grade and cut/fill, classifies
surface earthwork, bridge, tunnel, and intervention candidates, and rejects
grades above the configured limit. `RailNetwork::validate_track` likewise uses
the same heightfield and `WaterGeographySnapshot` for real endpoint elevation,
maximum grade, terrain clearance, water crossing, and automatic bridge mode.
Because V4 is an ordinary versioned `TerrainHeightfield`, both construction
paths use its river terraces without a duplicate procedural terrain model.

`build_terrain_world_preview` now provides one compact deterministic map for
all New World presets. V4 samples the canonical `TerrainBlueprint` directly;
legacy presets use their existing overview-height function. The default 96 by
54 map encodes eight semantic cover classes and eight elevation shades in one
URL-safe character per cell. The thin physical river is widened only as a
cartographic symbol so it cannot disappear between preview samples; generated
terrain, water membership, saves, and construction tests are unchanged. The
validated Blueprint start site is overlaid separately. The native UI snapshot
also sends the seed as decimal text, avoiding JavaScript precision loss for
64-bit seeds, plus buildable, challenging, steep, water, and relief metrics.

The preview is cached by fixture, generator version, seed, and legacy water
level, so the Blueprint is rebuilt only when the player changes generation
inputs. Reroll and preset arrows therefore update the map without starting a
world or creating a save. Unit tests pin repeatability, seed variation,
alphabet/size validity, ratios, legacy compatibility, and rejected dimensions.
The product WebView capture is
`build/terrain-v4-new-world-preview-final.png`; it shows the complete two-column
setup at 1920 by 1080 without hiding the creation controls. Required
`web-ui-release` build, all 45 CTest cases, the 69-test Web UI suite, JavaScript
syntax/type checks, and packaged Web UI verification pass.

## Mountain Basin semantic preset

`MountainBasin` is the second playable V4 preset. It deliberately reuses the
same authored river, tributaries, floodplain, terraces, start-site validation,
water authority, materials, vegetation, construction grading, and save path as
River Terrace. Only the enclosing mountain masses, ridges, basin envelope, and
ruggedness parameters differ; there is no duplicate heightfield or procedural
renderer.

The 3-by-3 authored atlas places the principal mountain centres 5.6–6.45 km
normal to the valley, raises their summits to 650–1,050 m, and adds 330–550 m
ridges outside the playable basin floor. This preserves the river-side opening
and the verified terrace start instead of turning the whole map into amplified
noise. New World now cycles through six choices and previews the exact seed for
both V4 presets. `TerrainConfig::blueprint_preset` is persisted in terrain
section version 3; older section versions default to River Terrace.

The full 49,152 m, 16-seed diagnostic batch passed its hard gate. Buildable dry
land ranged from 60.72% to 64.87%, while relief ranged from 903.53 m to
1,057.62 m. The product DX12 run captured all five zoom bands with 14 measured
segments, zero terrain holes, zero invalid pages, zero NaNs, renderer
correctness passing, and resource plateau passing. Its fixed V3 performance
gate remained red because a terrain-cache transition reached 65.662 ms and one
frame reached 66.545 ms; this is recorded as a remaining performance issue, not
a geometry-correctness failure.

Evidence is stored in `build/terrain-v4-mountain-basin-atlas/`,
`build/terrain-v4-mountain-basin-new-world-final.png`, and
`build/terrain-v4-mountain-basin-product/`.

## Lakeside Basin semantic preset

`LakesideBasin` is the third playable V4 preset and the seventh New World
terrain choice. It reuses Mountain Basin's watershed, river, tributaries,
terraces, start validation, land cover, construction contract, renderer, and
compact save path. Its one `TerrainLake` belongs to the main river and records
a deterministic centre, oriented major axis, 2.65–3.20 km major radius,
1.05–1.35 km minor radius, 9–16 m maximum depth, 140–230 m shoreline band, and
one water surface elevation. The river profile is level while crossing the lake
and resumes its downstream grade after the outlet.

Lake membership is explicit `TerrainWaterKind::Lake` and
`TerrainLandform::Lake`; it reaches resident height pages,
`WaterGeographySnapshot`, water materials, vegetation exclusion, construction,
the seed preview, and save/load through the same semantic API as the river.
City and Metropolitan use a 64/48-triangle oriented lake disc and suppress the
coarse 97-by-97 rectangular water classification beneath it, so the shore stays
curved instead of becoming kilometre-scale blocks. Detailed zoom still uses the
ordinary resident water path. Saves retain only preset/seed/version and edited
terrain pages; lake geometry is regenerated and its preset tag round-trips in
terrain section version 3.

The full 49,152 m, 16-seed audit passed every hard gate. Buildable dry land
ranged from 59.06% to 62.90%, water from 1.81% to 2.22%, and relief from
907.85 m to 1,059.93 m; every start site had a roadable escape. The final
product run in `build/terrain-v4-lakeside-basin-product-final4/` captured all
five zoom bands and 14 segments with terrain holes 0, invalid pages 0, NaNs 0,
renderer correctness passing, resource plateau passing, and the performance
gate passing. Maximum observed frame time was 25.88 ms; the District transition
fell to 8.79 ms after Far rail LOD stopped building sleepers, fences, stations,
and metre-scale terrain profiles for an 8 km view. Terrain-cache work stayed at
or below 13.57 ms. The seed atlas is in
`build/terrain-v4-lakeside-basin-atlas-final/`, and the New World UI evidence is
`build/terrain-v4-lakeside-basin-new-world.png`. The dedicated shoreline and
map-LOD inspection is in `build/terrain-v4-lakeside-basin-showcase-final3/`;
this visual check caught and fixed an upward-face winding error that metric-only
triangle counts could not detect.

## Scenery targets

River Terrace, Mountain Basin, and Lakeside Basin are now playable, but they are
not the full visual range. The requested coastal/snow references require
additional semantic presets:

1. `CoastalDelta` and `IslandEstuary` for bays, islands, deltas, multiple river
   mouths, ports, and bridges; and
2. `SnowyMountainBasin`, paired with a separate season/snow material and
   atmosphere stage.

The intended scale split is 100–300 m playable terraces and hills plus a
600–1,500 m outer mountain barrier/backdrop. Terrain V4D must provide the
shoreline and mountain LOD needed for those forms to remain readable close up.

## Deferred stages

- V4B3 streams authored macro rings beyond the current 3-by-3 atlas.
- V4C local drainage remains a follow-up; authored main and tributary standing-
  water authority is complete, while rainfall flow and edit-driven reconnection
  still use D8.
- V4D3 adds engineered banks, levees, revetments, and richer shoreline geometry;
  tributary overview ribbons and existing detailed water animation are connected.
- V4F is complete for the current presets: road and rail construction share the
  versioned terrain/water authority, and New World previews seed geography
  before creation. Future construction work belongs to richer engineered
  structures and earthwork simulation rather than a second V4 grading path.

## Close-range road earthworks

Fixed and grade-separated roads now expose the construction relationship that
was already authoritative in `RoadElevationProfile`,
`InfrastructureAlignment`, and the terrain brush. Near and Medium road page
meshes compare the finished formation against untouched terrain just outside
the 6 m transition margin. Surface spans with a meaningful height difference
receive a textured cut/fill face; larger differences receive jointed concrete
retaining walls, and Near cut faces receive a narrow roadside drainage strip.
Bridge and tunnel spans are excluded because their deck, pier, portal, and
lining geometry already owns that relationship.

This is render state derived from road and terrain authority, not another saved
earthwork model. It shares road page invalidation, disappears entirely in Far
LOD, is bounded to 320 cross sections in Near and 160 in Medium, and does not
mutate the terrain while rendering. The dedicated product scene
`--visual-scene=road-earthwork` creates one cut side and one fill side using the
ordinary terrain brush. Evidence is stored in
`build/road-earthwork-visual-final4/`: all five screenshots are valid, terrain
holes/invalid pages/NaNs are zero, and diagnostics observed one cut slope, one
fill slope, two retaining-wall sections, and one drainage section. Its stopped
and transition p99 values remained below 2.2 ms, while the legacy absolute
transition-max gate remained red because two un-attributed scheduler gaps were
about 40.6 ms; terrain-cache work in those frames was at most 0.50 ms.
The mandatory `web-ui-release` all-target build and shader packaging passed,
as did all 45 CTest cases, 69 Web UI tests, TypeScript/JavaScript checks, and
the packaged 73-icon Web UI verification.

This closes the first near-field grading gap. Parcel pads still use buried
foundations rather than parcel-scale retaining walls, road cuts do not yet
place rockfall mesh, vegetation succession, culverts, or guardrail terminals,
and rail earthwork presentation still stops at its existing ballast/support
geometry. Those are follow-up visual layers on the same alignment authority.
