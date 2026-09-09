# Terrain Blueprint V4

Terrain Generator V4 is split into independent stages. V4A is an offline,
diagnostic-only prototype: it does not change the terrain used by new games and
does not change generator versions stored by existing saves.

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

The atlas is intentionally an offline design view. Its preview sampler currently
checks all nearby semantic splines directly and averaged about 231 ms per
256-by-256 raster in this run. V4B must add immutable macro-region feature
indexing before the sampler can be considered for frame-time use. The current
boundary records also describe the prototype's inlet and outlet only; exact
neighbor-region portal equality and seam tests remain a V4B hard gate.

## Deferred stages

- V4B connects blueprint height synthesis to `TerrainHeightfield` behind a new
  generator version and adds page/macro-boundary and performance contracts.
- V4C makes authored rivers authoritative for standing water while retaining
  D8 drainage for local flow and edits.
- V4D addresses terrain rendering and overview LOD independently.
- V4E consumes moisture, slope, elevation, and river distance for materials and
  vegetation.
- V4F integrates road/rail grading and the new-game terrain preview.
