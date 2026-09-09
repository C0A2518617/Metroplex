# Terrain Blueprint V4

Terrain Generator V4 is split into independent stages. V4A is the semantic
blueprint prototype. V4B1 now exposes that surface through an explicit,
experimental heightfield version. New games still use generator V3, so this work
does not silently change existing worlds or terrain stored by existing saves.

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
height generation. Existing D8 hydrology remains unchanged during V4A. V4C will
later connect local drainage and terrain edits to the authored river network.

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

V4B1 is deliberately limited to the primary 16,384 m river-terrace macro
region. The current boundary records describe its inlet and outlet, but do not
yet produce a keyed neighboring macro region with byte-identical shared portal
contracts. Therefore the following remain hard blockers for selecting V4 in the
new-game screen:

- exact neighboring-region inlet/outlet, valley, ridge, and saddle contracts;
- meaningful synthesis outside the primary macro region;
- V4C authored-water integration (the legacy scalar `water_level` is not the
  river surface); and
- an in-game overview and close render review.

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
- V4C makes authored rivers authoritative for standing water while retaining
  D8 drainage for local flow and edits.
- V4D addresses terrain rendering and overview LOD independently.
- V4E consumes moisture, slope, elevation, and river distance for materials and
  vegetation.
- V4F integrates road/rail grading and the new-game terrain preview.
