# Terrain Blueprint V4

Terrain Generator V4 is split into independent stages. V4A is the semantic
blueprint prototype and V4B1 exposes that surface through an explicit heightfield
version. The first playable integration now makes the river-terrace preset the
recommended selection in New World, gives its authored river authority over
standing water, and starts the camera and simulation on its validated terrace.
The default `TerrainConfig` remains V3 so old fixtures, tests, command-line
captures, and saved terrain do not silently change generator.

## V4A river-terrace prototype

The blueprint is deterministic derived data built from `seed`, `preset`, and
`blueprint_version`. It is not serialized. Edited terrain pages remain the only
per-save terrain payload, so introducing the blueprint does not increase save
size.

The river-terrace prototype generates the following semantic features before a
preview surface is evaluated:

1. a macro-region and inlet/outlet boundary contracts;
2. mountain masses;
3. paired ridges with explicit saddles;
4. a main valley and four tributary valleys;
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
sample dry. Save/load continues to serialize the seed, generator version, and
edited pages; the Blueprint and acceleration indices are regenerated.

Acceptance evidence from `web-ui-release` is stored in local build artifacts:

- `build/terrain-v4-new-world-ui.png` — shipped New World WebView showing the
  V4 preset and automatic river profile;
- `build/terrain-v4-new-world-capture-final/` — five production DX12 zoom-band
  captures and benchmark JSON; geometry correctness passed with zero terrain
  holes, invalid pages, or NaN detections. The fixed performance gate returned
  exit 4 because its frame budget is calibrated to V3, not because correctness
  failed.

The final `web-ui-release` build passed all 45 CTest cases, including terrain
Blueprint/render staging, complete world-save V4 round-trip, Web UI startup,
DX12 smoke, and live save restore. The Web UI TypeScript/JavaScript suite passed
69/69 tests and packaged-Web-UI verification passed all 73 semantic icons.

The playable integration is still limited to the primary 16,384 m designed
macro region. Remaining work is deliberately kept in separate stages:

- V4B2: keyed neighboring-region inlet/outlet, valley, ridge, and saddle
  contracts plus meaningful terrain beyond the primary macro region;
- V4D: a spline/ribbon river representation for City and Metropolitan LOD. The
  current 97x97 overview grid can under-sample the physical 40–80 m river; it
  is not widened into kilometre-scale blocky map cells as a workaround;
- V4E: Blueprint-driven land-cover materials and biome vegetation; and
- V4F: road/rail grading plus an interactive seed preview before creation.

## V4B2 boundary addressing and render sampling preparation

The first V4B2 preparation step defines stable integer `TerrainMacroCoord` and
canonical `TerrainMacroBoundaryKey` types. Macro `(0,0)` is centered on the
existing world origin and occupies the canonical Blueprint square. A vertical
or horizontal boundary is addressed by its grid line and segment, so the east
key of `(x,z)` is exactly the west key of `(x+1,z)`, including negative world
coordinates. Region seeds are derived from `(world seed, macro coordinate)`;
boundary seeds are derived from `(world seed, canonical boundary key)` rather
than from either owning region. Unit tests pin both adjacency identities. This
is the contract required before generating a 3-by-3 neighbor set; neighboring
feature geometry is not yet generated and the playable authored extent remains
one 16,384 m macro.

V4 page generation also now uses an immutable 32 m height lattice for smooth
cells in the primary macro. Cells containing more than 0.5 m of local relief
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

## Scenery targets

The river-terrace preset is the first playable-landform target, not the full
visual range. The requested broad mountain/lake/coastal references require
additional semantic presets after it is stable:

1. `MountainBasin` and `LakesideBasin` for a buildable urban basin enclosed by
   600–1,500 m background mountain masses;
2. `CoastalDelta` and `IslandEstuary` for bays, islands, deltas, multiple river
   mouths, ports, and bridges; and
3. `SnowyMountainBasin`, paired with a separate season/snow material and
   atmosphere stage.

The intended scale split is 100–300 m playable terraces and hills plus a
600–1,500 m outer mountain barrier/backdrop. Terrain V4D must provide the
shoreline and mountain LOD needed for those forms to remain readable close up.

## Deferred stages

- V4B2 adds keyed neighboring macro regions and exact portal/seam contracts.
- V4C local drainage remains a follow-up; authored standing-water authority is
  complete, while tributary flow and edit-driven reconnection still use D8.
- V4D addresses terrain rendering and overview LOD independently.
- V4E consumes moisture, slope, elevation, and river distance for materials and
  vegetation.
- V4F integrates road/rail grading and a visual new-game seed preview. Preset
  selection and world creation are already connected.
