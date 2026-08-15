# VisualGoldenScene

The Golden Scene is the deterministic visual validation fixture used by the
DX12 screenshot gate. It is seeded from the normal application fixture and
contains mostly flat terrain with small elevation variation, a water body or
coastline, a Local Street pair, one Collector, residential/commercial/
industrial parcels, utility and civic facilities, and optional rail/station
geometry. The visual projection is reconstructed from authoritative state, so
the same seed produces the same scene and hashes.

## Camera presets

- **Near**: building facade and roof readability.
- **Medium**: road, parcel and district composition (the default New Game view).
- **Far**: city silhouette, terrain/water separation and LOD continuity.

All presets use perspective projection, a 35–45 degree downward angle and a
moderate center-focused distance. The application camera is adjusted with `E`
(near) and `Q` (far), with sanitized altitude, pitch and distance limits.

## Screenshot gate

The fixed renderer benchmark writes the actual DX12 backbuffer after UI for all
five zoom bands:

- `out/runN/render_benchmark_CLOSE_stopped.bmp`
- `out/runN/render_benchmark_BLOCK_stopped.bmp`
- `out/runN/render_benchmark_DISTRICT_stopped.bmp`
- `out/runN/render_benchmark_CITY_stopped.bmp`
- `out/runN/render_benchmark_METROPOLITAN_stopped.bmp`

Each capture records full-frame and pre-UI pixel hashes plus the exact frame
serial. JSON metadata carries the same band, target, 3D eye position, target
height, distance, world-height span, visible width, pre-UI scene draw calls, and
scene triangle count shown by the in-frame HUD. Keeping UI geometry out of
these two workload values avoids a circular count. The gate rejects a stale capture, a missing
ground representation, or duplicate non-UI pixels across bands.

The earlier manual Release capture set is retained for comparison:

- `out/visual-golden-near.png`
- `out/visual-golden-medium.png`
- `out/visual-golden-far.png`

The final product capture names are retained separately for the completion
report: `visual-final-empty-map.png`, `visual-final-neighborhood.png`,
`visual-final-mixed-district.png` and `visual-final-medium-city.png`.

## Terrain / road acceptance scenes

`scripts/run_visual_regression.ps1` drives the same fixed executable with
explicit terrain, road-density, and visual-scene arguments. It writes:

- `visual_coastal.png`
- `visual_river_valley.png`
- `visual_mountainous.png`
- `visual_road_close.png`
- `visual_road_far.png`
- `visual_junction.png`
- `visual_building_slope.png`

Every source run must contain all five valid DX12 captures, zero terrain holes,
zero invalid pages, zero NaNs, a matching HUD, a valid ground footprint, and
complete Overview coverage. The manifest records executable SHA-256,
non-UI pixel hash, PNG SHA-256, fixture, band, seed, and eye position.

`scripts/run_world_visual_matrix.ps1` separately covers Coastal, River Valley,
and Mountainous with empty, small, and dense road sets at Close, Block,
District, and Metropolitan. Its 36 CSV/JSON rows record FPS, CPU/GPU frame
time, draws, triangles, visible pages, upload bytes, p99, maximum frame, and
performance/resource flags. Both scripts use Release, 1920 x 1080, Medium,
VSync off, and the deterministic benchmark seed.

## Diagnostic gate

The renderer and asset runtime expose material/texture IDs, array slices,
fallback usage, asset/building IDs and frame metrics. Release fallback textures
are neutral and bounded; the magenta checker is development-only. The visual
gate requires zero visible error materials and no invalid/NaN mesh data.
