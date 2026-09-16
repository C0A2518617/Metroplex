# Metroplex World Scale

The visual slice uses a single, deterministic world-unit convention. Values are
chosen for readable low-poly silhouettes and stable camera composition rather
than photorealistic surveying.

| Reference | World units |
|---|---:|
| 1 world unit | 1 m visual reference |
| Local Street lane width | 3.0 |
| Local Street two-lane carriageway | 6.0 |
| Collector carriageway | 9.0 |
| Arterial carriageway | 12.0 |
| Sidewalk / verge | 1.5–2.0 |
| Rail gauge | 1.435 |
| Rail corridor | 4.0–6.0 |
| Building floor height | 3.2 |
| Door height | 2.1 |
| Small house footprint | 8×10 |
| Mid-rise footprint | 18×24 |
| Industrial footprint | 30×45 |
| Station platform width | 4.0 |
| Utility facility footprint | 12×16 |

Building geometry is generated from footprint, floor count, roof profile and
facade modules. Roads, rail and utility overlays use the same coordinates, so
ground contact and camera zoom remain consistent across LODs.

Visible width is `world_height × aspect`. Close play is tens of metres; the
metropolitan camera can show at least 128 km of width without changing the
1 m unit. See `docs/METROPOLITAN_VIEW.md`.

