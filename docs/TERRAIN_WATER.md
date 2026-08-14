# Terrain and Water Foundation

The terrain heightfield is authoritative CPU state. It is stored as signed page coordinates with duplicated edge samples generated from one global integer sample coordinate. This makes the logical representation deterministic and keeps it independent from the render mesh.

`TerrainConfig` supports `Flat`, `Rolling`, `Ridge` (mountainous), `Coastal`, and `RiverValley` fixtures, plus seed, amplitude, frequency, spacing, and water level. The application accepts `--terrain=coastal`, `--terrain=river-valley`, `--terrain=mountainous`, `--seed=<uint64>`, and `--terrain-debug=slope|rock|water|lod|material`.

`procedural_height` is the single height function for both resident pages and the 256 km overview: a metropolitan-scale regional surface, continuous seeded value-noise, and local detail. Close zoom and District backdrop therefore share the same hills and shoreline. Coastal uses a readable west-ocean shelf, RiverValley has a broad playable valley floor, and Ridge has stronger relief for mountain construction. Standing water (height ≤ `water_level`) is only classified on Coastal / RiverValley; Rolling / Ridge treat hydrology streams and `WaterGeographySnapshot` as the water source so dry basins are not painted as shore.

Hydrology is derived from resident pages. `classify_water_sample` is the single water predicate: standing water only on Coastal / RiverValley (`height ≤ water_level`), streams when accumulation reaches the hydrology stream threshold, ocean west of `global_x < 0` on Coastal. `WaterGeographySnapshot` applies that function to resident hydrology cells, assigns connected-component body IDs, and is the authority for detailed shoreline packing, water quads, and near-field overview type. Outside snapshot coverage the same function classifies live height/accumulation (streaming pages, 256 km overview D8). Newly resident pages are queued for a local hydrology pass so rivers are not omitted from the outer residency ring; the full geography snapshot is rebuilt after load and terrain edits. It is not a second authoritative save source. Queries distinguish water, dry, nonresident, and invalid coordinates.

Terrain render pages contain position + vertex normal plus a compact visual byte (water type, proximity, curvature). Water surfaces are generated from the logical water snapshot, tagged ocean / lake / river, and drawn with lit `basic.hlsl` classes 20 / 22 / 23 (fresnel, procedural ripple, type-specific specular; no loop textures yet). Overview on-water cells use the same ocean / lake / river albedos. There is no world-wide fake water plane. Terrain, water, roads/buildings, and screen-space UI are rendered in that order, with resident-page bounds used for culling. District overview is clipped under detailed pages. Terrain visual dirty tracking hashes hydrology / water snapshot identity plus tile id. Water-only snapshot changes refill the visual byte stream without rebuilding positions or indices. Water page meshes skip upsert when the page height version and water snapshot hash are unchanged.

The version 13 Terrain save section stores only generator configuration and edited pages. GPU meshes, residency, hydrology, water components, and render caches are excluded. The terrain benchmark emits water-cell/body/area and buildability/slope diagnostics alongside query, page, streaming, road-elevation, and quantization metrics.

```text
metroplex_benchmark terrain 1000000 --fixture coastal --json
metroplex_benchmark terrain 1000000 --fixture river-valley --json
metroplex.exe --terrain=coastal --seed=1234
```
