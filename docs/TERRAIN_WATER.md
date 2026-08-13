# Terrain and Water Foundation

The terrain heightfield is authoritative CPU state. It is stored as signed page coordinates with duplicated edge samples generated from one global integer sample coordinate. This makes the logical representation deterministic and keeps it independent from the render mesh.

`TerrainConfig` supports `Flat`, `Rolling`, `Ridge` (mountainous), `Coastal`, and `RiverValley` fixtures, plus seed, amplitude, frequency, spacing, and water level. The application accepts `--terrain=coastal`, `--terrain=river-valley`, `--terrain=mountainous`, `--seed=<uint64>`, and `--terrain-debug=slope|rock|water|lod|material`.

`procedural_height` is the single height function for both resident pages and the 256 km overview: a metropolitan-scale regional surface plus local detail. Close zoom and District backdrop therefore share the same hills and shoreline. Standing water (height ≤ `water_level`) is only classified on Coastal / RiverValley; Rolling / Ridge treat hydrology streams and `WaterGeographySnapshot` as the water source so dry basins are not painted as shore.

Hydrology is derived from resident pages. `WaterGeographySnapshot` classifies low cells and stream cells into ocean, lake, or river, assigns stable connected-component body IDs, and reports area. It is rebuilt after load, residency changes, and terrain edits; it is not a second authoritative save source. Queries distinguish water, dry, nonresident, and invalid coordinates.

Terrain render pages contain position + vertex normal plus a compact visual byte (water type, proximity, curvature). Water surfaces are generated from the logical water snapshot, tagged ocean / lake / river, and drawn with lit `basic.hlsl` classes 20 / 22 / 23. There is no world-wide fake water plane. Terrain, water, roads/buildings, and screen-space UI are rendered in that order, with resident-page bounds used for culling. Terrain visual dirty tracking hashes only the local hydrology / water halo, not the global snapshot.

The version 13 Terrain save section stores only generator configuration and edited pages. GPU meshes, residency, hydrology, water components, and render caches are excluded. The terrain benchmark emits water-cell/body/area and buildability/slope diagnostics alongside query, page, streaming, road-elevation, and quantization metrics.

```text
metroplex_benchmark terrain 1000000 --fixture coastal --json
metroplex_benchmark terrain 1000000 --fixture river-valley --json
metroplex.exe --terrain=coastal --seed=1234
```
