# Terrain and Water Foundation

The terrain heightfield is authoritative CPU state. It is stored as signed page coordinates with duplicated edge samples generated from one global integer sample coordinate. This makes the logical representation deterministic and keeps it independent from the render mesh.

`TerrainConfig` supports `Flat`, `Rolling`, `Ridge` (mountainous), `Coastal`, and `RiverValley` fixtures, plus seed, amplitude, frequency, spacing, and water level. The application accepts `--terrain=coastal`, `--terrain=river-valley`, `--terrain=mountainous`, `--seed=<uint64>`, and `--terrain-debug=slope|rock|water|lod|material`.

`procedural_height` is the single height function for both resident pages and the multi-scale overview. Generator version 2 combines domain-warped continental, regional, hill, and detail noise. Rolling attenuates local relief in broad plains and guarantees a buildable start region; Ridge keeps stronger relief. Coastal uses a readable west-ocean shelf and RiverValley has a broad playable valley floor. Generator version 1 retains the former sine-based Rolling surface for format-14 saves so existing construction does not move after loading. Standing water (height ≤ `water_level`) is only classified on Coastal / RiverValley; Rolling / Ridge use hydrology streams.

Hydrology is derived from resident pages. `classify_water_sample` is the single water predicate: standing water only on Coastal / RiverValley (`height ≤ water_level`) and ocean west of `global_x < 0` on Coastal. RiverValley displays river class (32 contributing cells). Ordinary detailed terrain requires four times the major-river threshold (512), and the overview requires eight times it (1024), avoiding a blue line for every drainage path. Streaming water pages are accepted only with a complete 3 x 3 terrain halo and neighboring pages are requeued when that halo changes, so a river does not change merely because the camera crossed a page boundary. The full geography snapshot is rebuilt after load and terrain edits; it is not a second authoritative save source.

Terrain render pages contain position + vertex normal plus a compact visual byte (water type, proximity, curvature). Water surfaces are generated from the logical water snapshot and tagged ocean / lake / river. River surfaces sit 0.30 m above their source height and shoreline edges use a separate depth offset to avoid dotted z-fighting. There is no world-wide fake water plane. The overview remains a continuous background at every zoom and is lowered 0.75 m beneath detailed terrain; it grows from an 8 km close-view mesh to a 256 km metropolitan mesh and follows the camera on snapped cells, so movement cannot leave the backdrop. Water-only snapshot changes refill the visual byte stream without rebuilding positions or indices.

Save format 15 Terrain section version 2 stores the generator version with configuration and edited pages. The reader remains compatible with format 14 / Terrain section 1 and selects legacy generator version 1 for those files. GPU meshes, residency, hydrology, water components, worker queues, and render caches are excluded. The terrain benchmark emits water-cell/body/area and buildability/slope diagnostics alongside query, page, streaming, road-elevation, and quantization metrics.

```text
metroplex_benchmark terrain 1000000 --fixture coastal --json
metroplex_benchmark terrain 1000000 --fixture river-valley --json
metroplex.exe --terrain=coastal --seed=1234
```
