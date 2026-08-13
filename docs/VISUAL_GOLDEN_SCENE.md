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

The current Release capture set is:

- `out/visual-golden-near.png`
- `out/visual-golden-medium.png`
- `out/visual-golden-far.png`

The final product capture names are retained separately for the completion
report: `visual-final-empty-map.png`, `visual-final-neighborhood.png`,
`visual-final-mixed-district.png` and `visual-final-medium-city.png`.

## Diagnostic gate

The renderer and asset runtime expose material/texture IDs, array slices,
fallback usage, asset/building IDs and frame metrics. Release fallback textures
are neutral and bounded; the magenta checker is development-only. The visual
gate requires zero visible error materials and no invalid/NaN mesh data.

